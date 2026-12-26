#include "MainWindow.h"

#include <QAction>
#include <QActionGroup>
#include <QApplication>
#include <QCloseEvent>
#include <QDesktopServices>
#include <QDoubleSpinBox>
#include <QFileDialog>
#include <QFileInfo>
#include <QFontMetrics>
#include <QLabel>
#include <QMenuBar>
#include <QMessageBox>
#include <QPageSetupDialog>
#include <QPageSize>
#include <QPrinter>
#include <QResizeEvent>
#include <QStatusBar>
#include <QTimer>
#include <QUrl>

#include <array>

#include <AppPaths.h>
#include <FormatterOptionsImpl.h>
#ifndef NDEBUG
#include <FaultInjectingChunkReader.h>
#endif
#include <ColorSchemes.h>
#include <SettingsManager.h>
#include <Utilities.h>
#include <spdlog/spdlog.h>

#include <string>

#include <QVBoxLayout>

#include "AboutDialog.h"
#include "ContentView.h"
#include "ExportDialog.h"
#include "FindBar.h"
#include "GotoDialog.h"
#include <SessionLog.h>
#include "QtTestPage.h"
#include "SettingsDialog.h"

namespace
{
constexpr const char* APP_TITLE{"FView"};
constexpr int RESIZE_DEBOUNCE_MS{250};
// How long an open waits for the window to be measured before it goes ahead regardless.
constexpr int OPEN_WAIT_MS{1000};

/// @brief Menu text for one recent file: "&N  path", elided from the left.
/// @details Mirrors MenuController::buildMruDisplayName — a long path is cut to
///          its last two components so the filename, the part that identifies it,
///          survives. The separator search uses '/' only: this menu shows Linux
///          paths, unlike the Win32 version which accepts either separator.
QString recentFileLabel(size_t index, const std::string& utf8Path)
{
  constexpr int MAX_DISPLAY_LENGTH{60};

  QString path{QString::fromStdString(utf8Path)};
  if (MAX_DISPLAY_LENGTH < path.size())
  {
    if (const qsizetype lastSep{path.lastIndexOf(QLatin1Char('/'))}; 0 < lastSep)
    {
      if (const qsizetype prevSep{path.lastIndexOf(QLatin1Char('/'), lastSep - 1)};
          0 <= prevSep)
      {
        path = QStringLiteral("…") + path.mid(prevSep);
      }
    }
  }

  // '&' marks a mnemonic in Qt menu text, so a path containing one would lose the
  // character and underline whatever follows it. Win32 has the same hazard and
  // does not guard it; no reason to copy that.
  path.replace(QLatin1Char('&'), QLatin1String("&&"));

  return QStringLiteral("&%1  %2").arg(index + 1).arg(path);
}
}  // namespace

MainWindow::MainWindow(fview::Settings settings, QWidget* parent)
  : QMainWindow{parent}
  , _settings{std::move(settings)}
{
  setWindowTitle(APP_TITLE);
  resize(1000, 700);

  // Central area: content view with the find bar docked underneath (hidden
  // until Ctrl+F, same as the Windows FindBar)
  auto* central{new QWidget{this}};
  auto* centralLayout{new QVBoxLayout{central}};
  centralLayout->setContentsMargins(0, 0, 0, 0);
  centralLayout->setSpacing(0);
  _contentView = new ContentView{central};
  centralLayout->addWidget(_contentView, 1);
  _findBar = new FindBar{central};
  _findBar->hide();
  centralLayout->addWidget(_findBar);
  setCentralWidget(central);

  _contentView->applySettings(_settings);
  _contentView->setFocus();

  connect(_findBar, &FindBar::findNextRequested, this, &MainWindow::onFindNext);
  connect(_findBar, &FindBar::findPrevRequested, this, &MainWindow::onFindPrev);
  connect(_findBar, &FindBar::markAllRequested, this, &MainWindow::onFindMarkAll);
  connect(_findBar, &FindBar::closeRequested, this, &MainWindow::onFindClose);
  connect(_findBar, &FindBar::stopRequested, this, &MainWindow::onFindStop);
  connect(_findBar, &FindBar::escapePressed, this, &MainWindow::onFindEscape);

  connect(_contentView, &ContentView::fileOpened, this, &MainWindow::onContentFileOpened);
  connect(_contentView, &ContentView::errorOccurred, this, &MainWindow::onContentError);
  connect(_contentView, &ContentView::statusChanged, this, &MainWindow::onContentStatusChanged);
  // A file waiting for the window to be measured (openFile()) opens after the first paint
  // that measures it; every paint ends by emitting statusChanged().
  connect(_contentView, &ContentView::statusChanged, this, [this]
  {
    if (_pendingOpen && 0 < _contentView->getRenderInfo().visibleColumns)
    {
      openPending();
    }
  });
  connect(_contentView, &ContentView::zoomRequested, this, &MainWindow::onZoomSteps);
  connect(_contentView, &ContentView::transientStatus, this,
          [this](const QString& message) { setStatusMessage(message); });
  connect(_contentView, &ContentView::searchStatusChanged, this,
          [this]
          {
            _findBar->setRunning(_contentView->isSearchRunning());
            // What a Find or Mark All came to goes to the status bar, like every other
            // outcome -- not to a label in the Find bar. A
            // cancel has nothing to say, and leaves whatever message is there.
            if (const QString status{_contentView->getSearchStatus()}; !status.isEmpty())
            {
              setStatusMessage(status);
            }
          });
  connect(_contentView, &ContentView::searchProgressChanged, this,
          [this] { _findBar->setProgress(_contentView->getSearchProgress()); });
  connect(_contentView, &ContentView::escapePressed, this, [this]
  {
    if (_findBar->isVisible())
    {
      onFindEscape();
    }
  });
  connect(_contentView, &ContentView::findAgainRequested, this, [this](bool backwards)
  {
    if (_findBar->isVisible())
    {
      backwards ? onFindPrev() : onFindNext();
    }
  });

  _autowrapEnabled = _settings.autowrap;

  _resizeDebounce = new QTimer{this};
  _resizeDebounce->setSingleShot(true);
  _resizeDebounce->setInterval(RESIZE_DEBOUNCE_MS);
  connect(_resizeDebounce, &QTimer::timeout, this, [this]
  {
    if (_autowrapEnabled &&
        _contentView->getRenderInfo().visibleColumns != _appliedAutowidth)
    {
      applyAutowrapState();
    }
  });

  // Queued so the job's worker thread hands off to the GUI thread — the same
  // PostMessage semantics WinMessageNotifier gives the Win32 side.
  connect(&_jobNotifier, &QtNotifier::notified, this, &MainWindow::onJobNotified,
          Qt::QueuedConnection);

  createMenus();
  createStatusBar();

  applyFormatterOptions(_settings.defaultFormatter, false);
  updateStatusBar();  // the parts' no-file state, as Windows shows it before an open
}

void MainWindow::createMenus()
{
  // Mirrors guiwin32/resource.rc IDR_MAINMENU, the canonical tree. F1 Help is
  // omitted: it is grayed on Windows too.
  QMenu* fileMenu{menuBar()->addMenu(tr("&File"))};
  fileMenu->addAction(tr("&Open..."), QKeySequence::Open, this, &MainWindow::onFileOpen);
  fileMenu->addAction(tr("&Close"), QKeySequence{Qt::CTRL | Qt::Key_F4}, this,
                      &MainWindow::onFileClose);
  fileMenu->addSeparator();
  // Print / Page Setup / Export group, in resource.rc's order.
  _printAction = fileMenu->addAction(tr("&Print..."), QKeySequence::Print, this,
                                     &MainWindow::onFilePrint);
  fileMenu->addAction(tr("Page Set&up..."), this, &MainWindow::onFilePageSetup);
  _exportAction = fileMenu->addAction(tr("E&xport..."), QKeySequence{Qt::CTRL | Qt::Key_E}, this,
                                      &MainWindow::onFileExport);
  // Always present, enabled only while a job runs, and named for it: "Stop Print".
  _stopAction = fileMenu->addAction(QString::fromStdString(fview::idleStopMenuText()), this,
                                    &MainWindow::onFileStop);
  _stopAction->setEnabled(false);
  fileMenu->addSeparator();

  // The recent files sit inline between two separators, as they do in
  // resource.rc — not in a "Recent Files" submenu.
  // Every action is created once and hidden when unused, so the menu never has
  // to be rebuilt and the Alt+N shortcuts stay registered.
  for (size_t index{0}; index < MRU_MENU_ENTRIES; ++index)
  {
    auto* action{fileMenu->addAction(QString{})};
    action->setShortcut(QKeySequence{Qt::ALT | static_cast<Qt::Key>(Qt::Key_1 + index)});
    action->setVisible(false);
    connect(action, &QAction::triggered, this, [this, index] { onRecentFile(index); });
    _recentFileActions[index] = action;
  }
  _noRecentFilesAction = fileMenu->addAction(tr("(No recent files)"));
  _noRecentFilesAction->setEnabled(false);

  fileMenu->addSeparator();
  fileMenu->addAction(tr("E&xit"), QKeySequence::Quit, qApp, &QApplication::quit);
  updateRecentFilesMenu();

  QMenu* editMenu{menuBar()->addMenu(tr("&Edit"))};
  // Copy/Select All must not steal Ctrl+C / Ctrl+A from the FindBar's line
  // edit: scope their shortcuts to the content view subtree.
  QAction* copyAction{editMenu->addAction(tr("C&opy"), _contentView,
                                          &ContentView::copyToClipboard)};
  copyAction->setShortcut(QKeySequence::Copy);
  copyAction->setShortcutContext(Qt::WidgetWithChildrenShortcut);
  _contentView->addAction(copyAction);
  QAction* selectAllAction{editMenu->addAction(tr("Select &All"), _contentView,
                                               &ContentView::selectAll)};
  selectAllAction->setShortcut(QKeySequence::SelectAll);
  selectAllAction->setShortcutContext(Qt::WidgetWithChildrenShortcut);
  _contentView->addAction(selectAllAction);
  editMenu->addSeparator();
  editMenu->addAction(tr("&Find..."), QKeySequence::Find, this, &MainWindow::onFindOpen);
  editMenu->addAction(tr("Find &Next"), QKeySequence{Qt::Key_F3}, this,
                      &MainWindow::onFindNext);
  editMenu->addAction(tr("Find &Previous"), QKeySequence{Qt::SHIFT | Qt::Key_F3}, this,
                      &MainWindow::onFindPrev);
  editMenu->addSeparator();
  QAction* errorNextAction{editMenu->addAction(tr("Next &Error"), _contentView, &ContentView::errorNext)};
  QAction* errorPrevAction{editMenu->addAction(tr("Previous E&rror"), _contentView, &ContentView::errorPrev)};
  // Read when the menu opens, as Windows does from PopupState: an error is navigable only
  // while its line is cached, so the answer changes with every scroll.
  connect(editMenu, &QMenu::aboutToShow, this, [this, errorNextAction, errorPrevAction]
  {
    const bool haveErrors{_contentView->hasFile() && _contentView->hasErrorLines()};
    errorNextAction->setEnabled(haveErrors);
    errorPrevAction->setEnabled(haveErrors);
  });

  QMenu* viewMenu{menuBar()->addMenu(tr("&View"))};
  // Three bindings for Zoom In, matching resource.rc's three accelerators
  // (VK_OEM_PLUS with and without Shift, and VK_ADD on the numpad). Ctrl+= is the
  // one that matters and the one Qt's standard sequence misses: on a laptop there is
  // no numpad and Ctrl++ needs Shift, so the unshifted key is the only comfortable
  // way to zoom. Ctrl+= was held back in case it should mean "normal size"; Ctrl+0
  // already does that, so it is free.
  //
  // Add only what the platform standard does not already cover. Listing Ctrl++
  // explicitly on top of QKeySequence::ZoomIn — which already *is* Ctrl++ on X11 —
  // made the action claim one sequence twice, and Qt then dispatches neither:
  // "QAction::Event: Ambiguous shortcut overload: Ctrl++".
  // Deduplicating rather than hard-coding a list keeps this correct wherever the
  // standard binding differs.
  QAction* zoomInAction{viewMenu->addAction(tr("Zoom &In"), QKeySequence::ZoomIn, this,
                                            [this] { onZoomSteps(1); })};
  QList<QKeySequence> zoomInShortcuts{QKeySequence::keyBindings(QKeySequence::ZoomIn)};
  for (const QKeySequence& extra : {QKeySequence{Qt::CTRL | Qt::Key_Equal},
                                    QKeySequence{Qt::CTRL | Qt::Key_Plus}})
  {
    if (!zoomInShortcuts.contains(extra))
    {
      zoomInShortcuts.append(extra);
    }
  }
  zoomInAction->setShortcuts(zoomInShortcuts);
  viewMenu->addAction(tr("Zoom &Out"), QKeySequence::ZoomOut, this,
                      [this] { onZoomSteps(-1); });
  viewMenu->addAction(tr("&Reset Zoom"), QKeySequence{Qt::CTRL | Qt::Key_0}, this,
                      [this] { onZoomSteps(0); });
  viewMenu->addSeparator();
  _autowrapAction = viewMenu->addAction(tr("&Wrap"));
  _autowrapAction->setShortcut(QKeySequence{Qt::CTRL | Qt::Key_W});
  _autowrapAction->setCheckable(true);
  _autowrapAction->setChecked(_autowrapEnabled);
  connect(_autowrapAction, &QAction::toggled, this, &MainWindow::onAutowrapToggled);
  viewMenu->addAction(tr("Re&fresh"), QKeySequence{Qt::Key_F5}, this,
                      &MainWindow::onRefresh);
  viewMenu->addAction(tr("Go to &Offset..."), QKeySequence{Qt::CTRL | Qt::Key_G}, this,
                      &MainWindow::onGoto);
  viewMenu->addSeparator();
  auto* formatterGroup{new QActionGroup{this}};
  formatterGroup->setExclusive(true);
  struct FormatterItem
  {
    const char* id{nullptr};
    const char* label{nullptr};
    QKeySequence shortcut{};
  };
  const std::array<FormatterItem, 3> formatters{{
    {.id = "text", .label = "&Text", .shortcut = QKeySequence{Qt::CTRL | Qt::SHIFT | Qt::Key_T}},
    {.id = "hex", .label = "&Hex Dump", .shortcut = QKeySequence{Qt::CTRL | Qt::SHIFT | Qt::Key_H}},
    {.id = "strings", .label = "&Strings", .shortcut = QKeySequence{Qt::CTRL | Qt::SHIFT | Qt::Key_S}},
  }};
  for (const auto& formatter : formatters)
  {
    QAction* action{viewMenu->addAction(tr(formatter.label))};
    action->setShortcut(formatter.shortcut);
    action->setCheckable(true);
    action->setChecked(_settings.defaultFormatter == formatter.id);
    formatterGroup->addAction(action);
    const std::string id{formatter.id};
    connect(action, &QAction::triggered, this, [this, id] { switchFormatter(id); });
  }

  // Titles, captured from what is on screen rather than typed into an editor. This is the
  // command guiwin32/dialogs/SettingsDialog.rc has been advertising to Windows users for
  // years ("Title lines are set via View -> Save Selection as Title Lines") without it ever
  // existing on either platform; it exists here now. Capturing beats authoring because the
  // text a user wants as a title is almost always already in the file they are reading.
  //
  // All three stay in View: the concept splits across two menus otherwise, and capture acts
  // on the selection in the view and shows its result there. The toggle saves on the spot,
  // the same shape and reasoning as Show Gutter; the Print tab's "Show titles" is the
  // other half of the pair, governing paper where this one governs the screen.
  viewMenu->addSeparator();
  // Show Gutter: in View beside Show Titles. Like Show Titles it has a Display-tab
  // checkbox and saves on the spot -- a menu toggle made permanent only by accepting an
  // unrelated dialog is undiscoverable.
  //
  // It writes _settings, not just the view: ContentView::applySettings() rebuilds the
  // renderer's LayoutConfig wholesale from _settings on every Settings-dialog OK, so a
  // toggle that reached only the renderer silently reverted then.
  _gutterAction = viewMenu->addAction(tr("Show &Gutter"));
  _gutterAction->setCheckable(true);
  _gutterAction->setChecked(_settings.layout.display.showGutter);
  connect(_gutterAction, &QAction::toggled, this,
          [this](bool checked)
          {
            _settings.layout.display.showGutter = checked;
            _contentView->setShowGutter(checked);
            persistSettings();
          });
  _showTitlesAction = viewMenu->addAction(tr("Show &Titles"));
  _showTitlesAction->setCheckable(true);
  _showTitlesAction->setChecked(_settings.layout.display.showTitles);
  connect(_showTitlesAction, &QAction::toggled, this,
          [this](bool checked)
          {
            _settings.layout.display.showTitles = checked;
            persistSettings();
            applyTitles();
          });
  viewMenu->addAction(tr("&Save Selection as Titles"), this,
                      &MainWindow::onViewCaptureTitles);
  _clearTitlesAction = viewMenu->addAction(tr("&Clear Titles"), this,
                                           &MainWindow::onViewClearTitles);
  _clearTitlesAction->setEnabled(!_settings.titles.empty());

  QMenu* toolsMenu{menuBar()->addMenu(tr("&Tools"))};
  toolsMenu->addAction(tr("&Settings..."), QKeySequence{Qt::CTRL | Qt::Key_Comma}, this,
                       &MainWindow::onToolsSettings);

  QMenu* bookmarksMenu{menuBar()->addMenu(tr("&Bookmarks"))};
  bookmarksMenu->addAction(tr("&Toggle Bookmark"), QKeySequence{Qt::CTRL | Qt::Key_F2},
                           _contentView, &ContentView::bookmarkToggle);
  bookmarksMenu->addAction(tr("&Next Bookmark"), QKeySequence{Qt::Key_F2},
                           _contentView, &ContentView::bookmarkNext);
  bookmarksMenu->addAction(tr("P&revious Bookmark"), QKeySequence{Qt::SHIFT | Qt::Key_F2},
                           _contentView, &ContentView::bookmarkPrev);
  bookmarksMenu->addSeparator();
  bookmarksMenu->addAction(tr("&Clear All"), QKeySequence{Qt::CTRL | Qt::SHIFT | Qt::Key_F2},
                           _contentView, &ContentView::bookmarkClear);

  // Checkable, matching resource.rc's ID_BOOKMARK_SAVE: it selects auto-save as a
  // mode rather than saving once. Its state is read from the store rather than
  // tracked here, so the checkmark cannot drift from what the store is doing.
  QAction* saveBookmarksAction{bookmarksMenu->addAction(tr("&Save Bookmarks"))};
  saveBookmarksAction->setCheckable(true);
  saveBookmarksAction->setChecked(_contentView->isBookmarkPersistenceEnabled());
  connect(saveBookmarksAction, &QAction::triggered, this, [this, saveBookmarksAction]
  {
    _contentView->bookmarkToggleSave();
    saveBookmarksAction->setChecked(_contentView->isBookmarkPersistenceEnabled());
  });
  // Read again every time the menu opens, as Windows does from PopupState. Persistence is
  // PER FILE: opening a file whose bookmarks were saved turns it back on. Set only at
  // startup and on click, the mark would show a reopened file as unsaved, and clicking it to
  // "turn saving on" would turn it off -- which erases the file's saved bookmarks.
  connect(bookmarksMenu, &QMenu::aboutToShow, this, [this, saveBookmarksAction]
  {
    saveBookmarksAction->setChecked(_contentView->isBookmarkPersistenceEnabled());
  });

  QMenu* helpMenu{menuBar()->addMenu(tr("&Help"))};
  // resource.rc order: About, F1 Help (grayed), separator, Detailed Logging, Open Log
  // Folder. F1 Help stays omitted — it is grayed on Windows too, so there is no behaviour
  // to mirror, only a disabled placeholder.
  helpMenu->addAction(tr("&About FView"), this, &MainWindow::onHelpAbout);
  helpMenu->addSeparator();
  // Session only: a diagnostic switch, not a preference, so it is
  // never saved and every start begins at the --log-level the process was given.
  QAction* detailedLogAction{helpMenu->addAction(tr("&Detailed Logging"))};
  detailedLogAction->setCheckable(true);
  detailedLogAction->setChecked(fview::isDetailedLogging());
  connect(detailedLogAction, &QAction::toggled, this, [](bool checked) { fview::setDetailedLogging(checked); });
  helpMenu->addAction(tr("Open &Log Folder"), this, &MainWindow::onHelpOpenLog);
#ifndef NDEBUG
  // Debug only: every --fault-at fault off (checked) or back on. Nothing already cached
  // changes -- F5 is what reads the failed range again, which is what this is for.
  QAction* healFaultsAction{helpMenu->addAction(tr("&Heal Read Faults"))};
  healFaultsAction->setCheckable(true);
  healFaultsAction->setChecked(fview::FaultInjectingChunkReader::isHealed());
  connect(healFaultsAction, &QAction::toggled, this, [](bool healed)
  {
    fview::FaultInjectingChunkReader::setHealed(healed);
    SPDLOG_WARN("Read faults {}", healed ? "healed: reads succeed until unhealed" : "back on");
  });
#endif
}

// The parts are fview::StatusPart's, in its order, with Windows' look: each a label in a
// sunken frame. The message is a label too, not QStatusBar::showMessage(), which paints over
// the normal widgets and hides them -- its frame would vanish whenever a message showed -- and
// whose timeouts and status tips are not used. The fixed parts are measured once from the
// widest text each can show: Qt sizes in logical pixels, so a change of screen scale keeps
// them right without measuring again.
void MainWindow::createStatusBar()
{
  for (size_t i{0}; i < fview::STATUS_PART_COUNT; ++i)
  {
    auto* label{new QLabel{this}};
    label->setFrameStyle(QFrame::Panel | QFrame::Sunken);
    _statusParts[i] = label;
    if (static_cast<fview::StatusPart>(i) == fview::StatusPart::Message)
    {
      // Ignored: a long message must not widen the window; it is fitted to the part instead.
      label->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
      statusBar()->addWidget(label, 1);
    }
    else
    {
      const QFontMetrics metrics{label->font()};
      const fview::TextWidth measure{[&metrics](const std::string& text)
                                     { return metrics.horizontalAdvance(QString::fromStdString(text)); }};
      // Only what Qt itself draws around the text: the frame on both sides, and the indent
      // a framed label gives its text -- half an "x" (QLabel::indent()). A flat 12 px on top
      // made every part about 20% too wide.
      const int indent{metrics.horizontalAdvance(QLatin1Char('x')) / 2};
      label->setFixedWidth(fview::statusPartTextWidth(static_cast<fview::StatusPart>(i), measure)
                           + 2 * label->frameWidth() + indent);
      statusBar()->addPermanentWidget(label);
    }
  }
  setStatusMessage(QString::fromStdString(fview::readyMessage()));
}

void MainWindow::setStatusMessage(const QString& message)
{
  _statusParts[static_cast<size_t>(fview::StatusPart::Message)]->setText(message);
}

void MainWindow::setLabelText(QLabel* label, const QString& text)
{
  if (label->text() != text)
  {
    label->setText(text);
  }
}

void MainWindow::applyFormatterOptions(const std::string& formatterName, bool doRefresh)
{
  using namespace fview::optionNames;

  std::string targetFormatter{formatterName.empty() ? _currentFormatterName : formatterName};
  if (targetFormatter.empty())
  {
    targetFormatter = "text";  // Safe fallback
  }

  fview::FormatterOptions options{};
  if (auto iter{_settings.formatting.find(targetFormatter)}; iter != _settings.formatting.end())
  {
    options = iter->second.options;
  }

  // Add ephemeral autowrap options (never persisted)
  const auto& renderInfo{_contentView->getRenderInfo()};
  options[AUTOWRAP] = _autowrapEnabled ? "true" : "false";
  options[AUTOWIDTH] = std::to_string(renderInfo.visibleColumns);
  _appliedAutowidth = renderInfo.visibleColumns;

  _contentView->setFormatter(formatterName, options);

  if (!formatterName.empty())
  {
    _currentFormatterName = targetFormatter;
  }

  if (doRefresh)
  {
    refreshFormattedData();
  }
}

void MainWindow::switchFormatter(const std::string& formatterName)
{
  if (formatterName == _currentFormatterName)
  {
    SPDLOG_DEBUG("Already using formatter: {}", formatterName);
    return;
  }

  SPDLOG_INFO("Switching formatter: {} -> {}", _currentFormatterName, formatterName);

  const auto renderInfo{_contentView->getRenderInfo()};

  // Apply new formatter without triggering a data refresh yet.
  applyFormatterOptions(formatterName, false);

  // Refresh with a lead-back start offset so that topOffset falls inside a
  // fully-formed line in the new formatter (needed when switching from a
  // fixed-width formatter like hex where topOffset may not coincide with any
  // text line boundary). renderLines snaps topOffset to the containing line.
  static constexpr size_t LEAD_BYTES{4096};
  const uint64_t startOffset{LEAD_BYTES < renderInfo.topOffset
                               ? renderInfo.topOffset - LEAD_BYTES : 0};
  const size_t totalBytes{startOffset < renderInfo.nextOffset
                            ? static_cast<size_t>(renderInfo.nextOffset - startOffset)
                            : LEAD_BYTES * 2};
  _contentView->refreshData(startOffset, 0, totalBytes);

  _settings.defaultFormatter = formatterName;
  updateStatusBar();
}

void MainWindow::applyAutowrapState()
{
  using namespace fview::optionNames;

  const auto& renderInfo{_contentView->getRenderInfo()};

  SPDLOG_DEBUG("AUTOWRAP {} columns={}", _autowrapEnabled ? "enabled" : "disabled",
              renderInfo.visibleColumns);

  _contentView->setFormatter("",
                             {
                               {AUTOWRAP, _autowrapEnabled ? "true" : "false"},
                               {AUTOWIDTH, std::to_string(renderInfo.visibleColumns)},
                             });
  _appliedAutowidth = renderInfo.visibleColumns;

  refreshFormattedData();
  // Do not repaint here; wait for the data to arrive
}

void MainWindow::refreshFormattedData()
{
  const auto& renderInfo{_contentView->getRenderInfo()};
  _contentView->refreshData(renderInfo.topOffset, renderInfo.linesVisible);
}

void MainWindow::onAutowrapToggled(bool enabled)
{
  // A user action that changes every line on screen, so it gets an info line; the width
  // changes a resize brings are debug (applyAutowrapState()). Qt fires toggled only on a
  // real change, so a Settings OK that leaves autowrap alone logs nothing here.
  SPDLOG_INFO("Wrap: {}", enabled ? "on" : "off");
  _autowrapEnabled = enabled;
  applyAutowrapState();
  updateStatusBar();
}

void MainWindow::setStartRequest(const fview::ExportRange& range)
{
  _contentView->setStartRequest(range);
  if (!range.find.empty())
  {
    _findBar->setSearch(QString::fromStdString(range.find), range.matchCase);
    _findBar->show();
  }
}

void MainWindow::onFindOpen()
{
  _findBar->show();
  _findBar->focusEdit();
}

void MainWindow::onFindClose()
{
  _findBar->hide();
  _contentView->searchCancel();
  _findBar->setRunning(false);
  _contentView->setFocus();
}

// Escape in two steps: a running search is stopped and the bar
// stays, to edit the query; otherwise the bar closes. From the bar or from the view.
void MainWindow::onFindEscape()
{
  if (_contentView->isSearchRunning())
  {
    onFindStop();
  }
  else
  {
    onFindClose();
  }
}

// The bar's Stop, and the first Escape while a search runs: the search ends, the query and
// the bar stay, and the message part says so.
void MainWindow::onFindStop()
{
  if (!_contentView->isSearchRunning())
  {
    return;
  }
  SPDLOG_INFO("Find: stopped");
  _contentView->searchStop();
  _findBar->setRunning(false);
  setStatusMessage(_contentView->getSearchStatus());
  _findBar->focusEdit();
}

// While a search runs the bar has only Stop enabled; F3, Enter and the menu reach the find
// handlers anyway, so they check too. Windows parity: an explicit find action returns
// focus to the content view, so F3 and Escape work at once; Ctrl+F re-focuses the bar.
void MainWindow::onSearchStarted()
{
  _findBar->setRunning(_contentView->isSearchRunning());
  setStatusMessage(QString::fromStdString(fview::searchingMessage()));
  _contentView->setFocus();
}

void MainWindow::onFindNext()
{
  if (!_contentView->isSearchRunning() && !_findBar->query().isEmpty())
  {
    _contentView->searchFindNext(_findBar->query(), _findBar->caseSensitive());
    onSearchStarted();
  }
}

void MainWindow::onFindPrev()
{
  if (!_contentView->isSearchRunning() && !_findBar->query().isEmpty())
  {
    _contentView->searchFindPrev(_findBar->query(), _findBar->caseSensitive());
    onSearchStarted();
  }
}

void MainWindow::onFindMarkAll()
{
  if (!_contentView->isSearchRunning() && !_findBar->query().isEmpty())
  {
    _contentView->searchBookmarkAll(_findBar->query(), _findBar->caseSensitive());
    onSearchStarted();
  }
}

void MainWindow::onZoomSteps(int steps)
{
  bool changed{false};
  if (steps == 0)
  {
    changed = _contentView->zoomReset();
  }
  for (int i{0}; i < steps; ++i)
  {
    changed = _contentView->zoomIn() || changed;
  }
  for (int i{0}; steps < i; --i)
  {
    changed = _contentView->zoomOut() || changed;
  }
  if (changed)
  {
    SPDLOG_INFO("Zoom: {}, now {:.1f}pt", steps == 0 ? "reset" : 0 < steps ? "in" : "out",
                _contentView->fontPointSize());
  }

  // Char width changed, so the autowrap column count is stale — re-inject it
  if (changed && _autowrapEnabled)
  {
    applyAutowrapState();
  }
}

void MainWindow::resizeEvent(QResizeEvent* event)
{
  QMainWindow::resizeEvent(event);
  if (_autowrapEnabled)
  {
    _resizeDebounce->start();  // single-shot; restarting extends the debounce
  }
}

void MainWindow::openFile(const QString& filePath, const std::string& formatterName)
{
  SPDLOG_INFO("Open: {}", filePath.toStdString());

  if (!formatterName.empty())
  {
    applyFormatterOptions(formatterName, false);
  }

  // Wrap needs the window's width in columns, and only a paint measures it. A file named on
  // the command line is opened before the first paint, so its read started at width 0 and
  // the resize debounce re-read the whole first chunk at the real width. Paint now, synchronously -- which does nothing while the window is not on
  // screen yet, the usual case on Linux straight after show() -- and if that still leaves
  // no width, open after the first paint that measures one (see the constructor), or after
  // a second at most, so a window that never paints cannot keep the file from opening.
  if (_autowrapEnabled)
  {
    _contentView->repaint();
    if (0 == _contentView->getRenderInfo().visibleColumns)
    {
      SPDLOG_DEBUG("Open of {} waits for the window to be measured", filePath.toStdString());
      _pendingOpen = filePath;
      QTimer::singleShot(OPEN_WAIT_MS, this, [this] { openPending(); });
      return;
    }
  }
  openNow(filePath);
}

void MainWindow::openPending()
{
  if (_pendingOpen)
  {
    const QString filePath{*_pendingOpen};
    _pendingOpen.reset();
    openNow(filePath);
  }
}

void MainWindow::openNow(const QString& filePath)
{
  // Options only: there is nothing to refresh yet.
  if (const size_t columns{_contentView->getRenderInfo().visibleColumns};
      _autowrapEnabled && 0 < columns && columns != _appliedAutowidth)
  {
    using namespace fview::optionNames;
    _contentView->setFormatter("", {{AUTOWRAP, "true"}, {AUTOWIDTH, std::to_string(columns)}});
    _appliedAutowidth = columns;
  }

  // Initial viewport requirement: twice the visible lines (100-line fallback
  // before the first paint has computed linesVisible)
  const auto& renderInfo{_contentView->getRenderInfo()};
  const size_t visibleLines{0 < renderInfo.linesVisible ? renderInfo.linesVisible : 100};

  _contentView->openFile(filePath.toStdString(), visibleLines * 2);

  // Listed before the open is known to have succeeded, as Windows does: the
  // open is asynchronous, and a path that turns out to be unopenable is dropped
  // when the user next picks it from the menu.
  rememberRecentFile(filePath);
}

void MainWindow::rememberRecentFile(const QString& filePath)
{
  // Store an absolute path. A file opened from the command line arrives relative
  // to the shell's directory, and a relative entry in a list that outlives the
  // process resolves against wherever the app is launched next — pointing at a
  // different file, or nothing. The dialog already yields absolute paths, so this
  // only bites the command-line route, which is exactly the one shell
  // integration uses.
  const QString absolute{QFileInfo{filePath}.absoluteFilePath()};
  fview::addRecentFile(_settings.recentFiles,
                       (absolute.isEmpty() ? filePath : absolute).toStdString());
  persistSettings();
  updateRecentFilesMenu();
}

// The recent list is persisted as it changes rather than on Settings-OK. That is
// not a hole in the save-on-explicit-action rule: opening a file *is* the explicit
// action, and Windows does the same — a list that only survived a trip through the
// Settings dialog would lose every entry on a normal exit.
void MainWindow::persistSettings()
{
  // SettingsManager logs a failure, with its cause.
  static_cast<void>(fview::SettingsManager::save(_settings, fview::getAppPaths().settingsFile));
}

void MainWindow::updateRecentFilesMenu()
{
  const auto& recent{_settings.recentFiles};
  const size_t shown{std::min(recent.size(), MRU_MENU_ENTRIES)};

  for (size_t index{0}; index < MRU_MENU_ENTRIES; ++index)
  {
    const bool used{index < shown};
    _recentFileActions[index]->setVisible(used);
    if (used)
    {
      _recentFileActions[index]->setText(recentFileLabel(index, recent[index]));
    }
  }
  _noRecentFilesAction->setVisible(shown == 0);
}

void MainWindow::onRecentFile(size_t index)
{
  if (_settings.recentFiles.size() <= index)
  {
    return;
  }

  const std::string path{_settings.recentFiles[index]};
  if (std::error_code error; !std::filesystem::exists(path, error))
  {
    // Drop it and tell the user, rather than opening an error view: the entry is
    // stale, and leaving it in the menu invites the same dead click again. The
    // surplus stored beyond the menu's nine then scrolls up to fill the gap.
    const QString name{QString::fromStdString(std::filesystem::path{path}.filename().string())};
    SPDLOG_WARN("Recent file not opened, it no longer exists: {}", path);
    setStatusMessage(tr("File not opened: %1").arg(name));
    QApplication::beep();
    _settings.recentFiles.erase(_settings.recentFiles.begin() +
                                static_cast<std::ptrdiff_t>(index));
    persistSettings();
    updateRecentFilesMenu();
    return;
  }

  openFile(QString::fromStdString(path));
}

void MainWindow::onFileOpen()
{
  // DontUseNativeDialog: the native chooser goes through xdg-desktop-portal,
  // which can stall without ever showing a window (seen on CentOS Stream 10:
  // the app appears locked until a focus change). The Qt-drawn dialog has no
  // portal dependency.
  const QString filePath{QFileDialog::getOpenFileName(this, tr("Open File"), QString{},
                                                      QString{}, nullptr,
                                                      QFileDialog::DontUseNativeDialog)};
  if (!filePath.isEmpty())
  {
    openFile(filePath);
  }
}

void MainWindow::onGoto()
{
  if (!_contentView->hasFile())
  {
    return;
  }

  const auto metadata{_contentView->getFileMetadata()};
  const auto& info{_contentView->getRenderInfo()};
  if (const auto offset{showGotoDialog(this, metadata.fileSize, info.topOffset)}; offset)
  {
    SPDLOG_INFO("Go To: offset {}", *offset);
    _contentView->gotoOffset(*offset);
    _contentView->setFocus();
  }
}

void MainWindow::onRefresh()
{
  // Windows parity (guiwin32 MainWindow::onRefresh): re-request the current
  // viewport through the formatter; growing files pick up their new size.
  if (_contentView->hasFile())
  {
    // A user action, and the only one that reads a failed range again.
    SPDLOG_INFO("Refresh: from offset {}", _contentView->getRenderInfo().topOffset);
    refreshFormattedData();
  }
}

// The folder, not the file: a complaint about an earlier session needs that session's log,
// and the folder shows every one still kept (fview::SESSION_LOG_RETENTION).
void MainWindow::onHelpOpenLog()
{
  const std::filesystem::path& logPath{fview::sessionLogPath()};
  if (logPath.empty())
  {
    QMessageBox::information(this, tr("Open Log Folder"),
                             tr("No log file is available for this session."));
    return;
  }
  const QString path{QString::fromStdString(logPath.string())};
  const QString folder{QString::fromStdString(logPath.parent_path().string())};
  if (QDesktopServices::openUrl(QUrl::fromLocalFile(folder)))
  {
    return;
  }

  // openUrl fails silently when no file manager is registered — common on WSL and on
  // minimal desktops, where the menu item simply appeared to do nothing. Say so, and
  // offer the obvious fallback: this application is a file viewer.
  QMessageBox box{QMessageBox::Question, tr("Open Log Folder"),
                  tr("No application could open the log folder:\n%1").arg(folder),
                  QMessageBox::Yes | QMessageBox::No, this};
  box.setInformativeText(tr("Open this session's log in FView instead?\n\n%1").arg(path));
  box.setDefaultButton(QMessageBox::Yes);
  if (box.exec() == QMessageBox::Yes)
  {
    openFile(path);
  }
}

void MainWindow::onToolsSettings()
{
  // The dialog shows -- and OK saves -- the wrap the window has now, as Windows does
  // (MainWindow::onSettings()). Without this the checkbox showed the saved default, and OK
  // wrote it back over a View > Wrap the user had just turned on.
  _settings.autowrap = _autowrapEnabled;
  const std::filesystem::path colorsFile{fview::getAppPaths().colorsFile};
  SettingsDialog dialog{_settings, fview::availableSchemes(fview::schemeFolder(colorsFile)), this};
  // The status line and a sound, never a box.
  connect(&dialog, &SettingsDialog::schemeNotLoaded, this, [this](const QString& message)
  {
    QApplication::beep();
    setStatusMessage(message);
  });
  // The colours as they were, so OK writes colors.json only when they changed: a user who
  // never touches a colour never has the file.
  const fview::style::Appearance colorsBefore{_settings.appearance};

  // Page Setup stays MainWindow's: it owns the printer and _sessionPageLayout, and it is
  // the printer-aware dialog, so it is the only place that knows what margins this driver
  // accepts. It writes into _settings and persists immediately; adoptPageSettings copies
  // the result into the dialog's working copy so the OK path below cannot overwrite it.
  connect(&dialog, &SettingsDialog::pageSetupRequested, this, [this, &dialog]
  {
    onFilePageSetup();
    dialog.adoptPageSettings(_settings.layout.page, _settings.printer);
  });

  // The test page prints what the dialog CURRENTLY holds, not what is saved: the whole
  // point is the tune loop — change a margin, print, look, adjust — and a page printed
  // from the saved copy would ignore the edit that prompted it. result() is the working
  // copy, so edits count whether or not OK has been pressed.
  connect(&dialog, &SettingsDialog::testPageRequested, this, [this, &dialog]
  {
    ensureSessionPageLayout();
    printTestPage(&dialog, _sessionPageLayout, _sessionPaperSource,
                  dialog.result().layout.page, dialog.result().appearance.page,
                  _settings.titles);
  });

  if (dialog.exec() != QDialog::Accepted)
  {
    SPDLOG_DEBUG("SettingsDialog: Cancel");
    return;
  }
  SPDLOG_DEBUG("SettingsDialog: OK");

  _settings = dialog.result();
  // Logged in full: what changed is what the user sees next, and an options-only
  // formatter change is otherwise only in debug.
  SPDLOG_INFO("Settings changed: {}", fview::summarizeForLog(_settings));
  if (!fview::SettingsManager::save(_settings, fview::getAppPaths().settingsFile))
  {
    setStatusMessage(tr("Failed to save settings"));
  }
  if (!fview::sameColors(colorsBefore, _settings.appearance)
      && !fview::writeColors(_settings.appearance, colorsFile))
  {
    setStatusMessage(tr("Failed to save colors"));
  }

  // Apply to the running session: appearance/layout, autowrap state, and the
  // current formatter's (possibly changed) options. setChecked() fires
  // onAutowrapToggled only when the state actually changed; the
  // applyFormatterOptions call below re-injects and refreshes regardless.
  _contentView->applySettings(_settings);
  _autowrapEnabled = _settings.autowrap;
  _autowrapAction->setChecked(_autowrapEnabled);
  // Resync the menu with what was just adopted: the Display tab has checkboxes for both
  // (Show titles, Show gutter), so either can have changed
  // behind the menu's back. setChecked() fires toggled only on a real change, and the lambda
  // it would run writes the value already in _settings, so this cannot fight the assignment
  // above.
  _gutterAction->setChecked(_settings.layout.display.showGutter);
  _showTitlesAction->setChecked(_settings.layout.display.showTitles);
  applyFormatterOptions("", true);
}

void MainWindow::onFileClose()
{
  if (_contentView->hasFile())
  {
    SPDLOG_INFO("Closed: {}", _contentView->getFileMetadata().filePath);
  }
  _contentView->closeFile();
  setWindowTitle(APP_TITLE);
  setStatusMessage(QString::fromStdString(fview::readyMessage()));
  updateStatusBar();
}

void MainWindow::onHelpAbout()
{
  showAboutDialog(this);
}

void MainWindow::onFileExport()
{
  if (!_contentView->hasFile() || isJobRunning())
  {
    return;
  }

  const auto metadata{_contentView->getFileMetadata()};
  const auto [selectionStart, selectionBytes]{_contentView->getSelectionByteRange()};
  const QString filePath{QString::fromStdString(metadata.filePath)};

  const auto params{showExportDialog(this, filePath,
                                     _contentView->getRenderInfo().topOffset,
                                     selectionStart, selectionBytes,
                                     _contentView->getBookmarkCount())};
  if (!params || params->outputPath.empty())
  {
    return;
  }

  fview::ExportConfig config{};
  config.inputPath = metadata.filePath;
  config.outputPath = params->outputPath;
  config.inputType = "auto";
  config.formatterName = _currentFormatterName;
  config.notifier = &_jobNotifier;
  config.startOffset = params->startOffset;
  config.bytesToProcess = params->bytesToProcess;
  config.linesToProcess = params->linesToProcess;
  if (params->bookmarkedLines)
  {
    config.bookmarks = _contentView->getBookmarksSnapshot();
  }

  if (auto iter{_settings.formatting.find(_currentFormatterName)};
      iter != _settings.formatting.end())
  {
    config.options = iter->second.options;
  }

  // Export what is on screen, wrapping included. The
  // ephemeral autowrap keys go in alongside the persisted options, so an exported
  // file matches the view it was taken from — the same principle SearchEngine
  // follows in formatting through the *current* options so hits match the display.
  // The cost is that output depends on window width, which is better than an
  // export that silently disagrees with the screen.
  if (_autowrapEnabled)
  {
    config.options[fview::optionNames::AUTOWRAP] = "true";
    config.options[fview::optionNames::AUTOWIDTH] =
      std::to_string(_contentView->getRenderInfo().visibleColumns);
  }

  // The only record of the start: the status line says "Exporting..." and nothing else, and
  // ExportJob logs only how it ended.
  if (config.bookmarks)
  {
    SPDLOG_INFO("Export started: '{}' to '{}', bookmarked lines ({})", config.inputPath,
                config.outputPath, config.bookmarks->count());
  }
  else
  {
    SPDLOG_INFO("Export started: '{}' to '{}', from offset {}, {} bytes, {} lines (0 = no limit)",
                config.inputPath, config.outputPath, config.startOffset, config.bytesToProcess,
                config.linesToProcess);
  }
  const std::string inputPath{config.inputPath};
  _exportJob = std::make_unique<fview::ExportJob>(std::move(config));
  _exportJob->start();
  startedJob(fview::JobKind::Export, inputPath);
}

void MainWindow::onFilePrint()
{
  // Guard on whether a job is actually running, not merely whether _printJob is
  // non-null: the pointer is never reset (see the PrintDone case in
  // onJobNotified() for why not), so a null-pointer guard would permanently
  // disable File > Print after the first job, success or not. isRunning() is
  // false the moment postDone() runs, before the notification that carries
  // PrintDone even reaches this thread, so a finished job is correctly seen as
  // not-running and gets reassigned (and destroyed) below.
  if (!_contentView->hasFile() || isJobRunning())
  {
    return;
  }

  ensureSessionPageLayout();

  const auto metadata{_contentView->getFileMetadata()};

  QtPrintConfig config{};
  config.page       = _settings.layout.page;
  config.appearance = _settings.appearance.page;
  config.inputPath       = metadata.filePath;
  config.formatterName   = _currentFormatterName;
  // config.startOffset stays 0: a print is the whole file, whatever the view shows, and the
  // dialog's page range counts from its top.
  config.notifier        = &_jobNotifier;
  config.bookmarks       = _contentView->getBookmarksSnapshot();
  // The on/off flag only; the *autowidth column count depends on charsPerLine, which
  // isn't known until showDialogAndStart() builds the engine from the dialog-accepted
  // printer — see the comment on QtPrintConfig::autowrap.
  config.autowrap        = _autowrapEnabled;

  if (auto iter{_settings.formatting.find(_currentFormatterName)};
      iter != _settings.formatting.end())
  {
    config.formatterOptions = iter->second.options;
  }

  config.titles = _settings.titles;

  _printJob = QtPrintJob::showDialogAndStart(this, _sessionPageLayout, _sessionPaperSource, config);
  if (_printJob)
  {
    SPDLOG_INFO("Print job started for file: {}", config.inputPath);
    startedJob(fview::JobKind::Print, config.inputPath);
  }
}

// One job at a time, of either kind. The job objects are kept after they finish (destroying
// one from its own notification would join the thread that posted it), so a pointer is not
// enough: isRunning() is false the moment postDone() runs.
bool MainWindow::isJobRunning() const
{
  return (_printJob && _printJob->isRunning()) || (_exportJob && _exportJob->isRunning());
}

void MainWindow::startedJob(fview::JobKind kind, const std::string& path)
{
  _jobKind = kind;
  _jobPath = path;
  _jobProgress = fview::jobProgressText(kind, 0, 1);
  setStatusMessage(QString::fromStdString(fview::jobStartedMessage(kind)));
  updateJobActions();
  updateStatusBar();
}

void MainWindow::finishedJob()
{
  _jobKind.reset();
  _jobPath.clear();
  _jobProgress.clear();
  updateJobActions();
  updateStatusBar();
}

// Print and Export are disabled while a job runs, never hidden; Stop the reverse, and named
// for the job it stops.
void MainWindow::updateJobActions()
{
  _printAction->setEnabled(!_jobKind);
  _exportAction->setEnabled(!_jobKind);
  _stopAction->setEnabled(_jobKind.has_value());
  _stopAction->setText(QString::fromStdString(_jobKind ? fview::stopMenuText(*_jobKind)
                                                       : fview::idleStopMenuText()));
}

void MainWindow::onFileStop()
{
  if (!_jobKind || !isJobRunning())
  {
    return;
  }
  SPDLOG_INFO("Stop: {}", *_jobKind == fview::JobKind::Print ? "print" : "export");
  if (*_jobKind == fview::JobKind::Print)
  {
    _printJob->abort();
  }
  else
  {
    _exportJob->cancel();
  }
  // The job says how it ended, "Print cancelled", when its Done notice arrives.
}

void MainWindow::closeEvent(QCloseEvent* event)
{
  if (_jobKind && isJobRunning())
  {
    const auto answer{QMessageBox::question(
      this, QStringLiteral("FView"),
      QString::fromStdString(fview::jobRunningPrompt(*_jobKind, _jobPath)),
      QMessageBox::Yes | QMessageBox::No, QMessageBox::No)};
    if (answer != QMessageBox::Yes)
    {
      event->ignore();
      return;
    }
    SPDLOG_INFO("Exit while {} runs: stopped", *_jobKind == fview::JobKind::Print ? "a print" : "an export");
    onFileStop();
  }
  QMainWindow::closeEvent(event);
}


void MainWindow::onViewCaptureTitles()
{
  const std::string text{_contentView->selectionText()};
  if (text.empty())
  {
    SPDLOG_INFO("Titles: none captured, nothing is selected");
    setStatusMessage(tr("Select the lines you want as titles first"));
    return;
  }

  std::vector<fview::Title> captured{};
  std::string::size_type start{0};
  while (start <= text.size())
  {
    const std::string::size_type breakAt{text.find('\n', start)};
    const std::string::size_type end{breakAt == std::string::npos ? text.size() : breakAt};
    // Trailing \r is dropped: a selection out of a CRLF file would otherwise print a title
    // line with an invisible control character on the end of it.
    std::string line{text.substr(start, end - start)};
    if (!line.empty() && '\r' == line.back())
    {
      line.pop_back();
    }
    captured.push_back(fview::Title{std::move(line)});
    if (breakAt == std::string::npos)
    {
      break;
    }
    start = breakAt + 1;
  }

  _settings.titles = std::move(captured);

  // Both renderings go on. Titles stored but shown nowhere would make the command look
  // broken; each can be switched off afterwards in its own place -- the screen from this
  // menu, the page from the Print tab.
  _settings.layout.display.showTitles = true;
  _settings.layout.page.showTitles = true;
  persistSettings();
  applyTitles();

  SPDLOG_INFO("Titles: {} captured", _settings.titles.size());
  setStatusMessage(tr("%1 title(s) saved").arg(_settings.titles.size()));
}

void MainWindow::onViewClearTitles()
{
  // The titles go; the two show-flags stay. They are preferences -- "show titles when I have
  // them" -- and clearing data should not silently rewrite a preference, or the next capture
  // would behave differently depending on how the previous one ended.
  _settings.titles.clear();
  persistSettings();
  applyTitles();
  SPDLOG_INFO("Titles: cleared");
  setStatusMessage(tr("Titles cleared"));
}

void MainWindow::applyTitles()
{
  if (_clearTitlesAction)
  {
    _clearTitlesAction->setEnabled(!_settings.titles.empty());
  }

  if (_showTitlesAction)
  {
    _showTitlesAction->setChecked(_settings.layout.display.showTitles);
  }
  _contentView->setTitles(_settings.titles, _settings.layout.display.showTitles);
}

void MainWindow::ensureSessionPageLayout()
{
  if (_pageLayoutSeeded)
  {
    return;
  }
  _pageLayoutSeeded = true;

  // Seed from a real QPrinter's pageLayout(): it carries the platform's actual
  // default page size AND real minimumMargins, so the margins below have something
  // legal to clamp against. A hand-built QPageLayout's minimumMargins() is always
  // (0,0,0,0), which would silently defeat the "clamp, don't clip" margin design —
  // and would print Letter geometry onto A4 paper on any A4-default system.
  //
  // Deferred to first use rather than done in the constructor: building a QPrinter
  // initialises the print subsystem, and under CUPS with an unreachable network
  // queue that can block for seconds. This application's whole premise is opening
  // files instantly, so it must not pay that cost on a run that never prints.
  const QPrinter defaultPrinter{};
  _sessionPageLayout = defaultPrinter.pageLayout();
  _sessionPageLayout.setUnits(QPageLayout::Inch);

  // Reapply the attributes Page Setup last stored, each validated against this printer:
  // a stored value can name a page size or tray the current printer does not have, and
  // settings values are not portable between systems by design. An unusable value falls back to the driver's own default.
  const fview::SheetLayout& print{_settings.layout.page};

  if (!print.size.empty())
  {
    // Qt exposes QPageSize::key(id) but no inverse, so the lookup is a linear scan over the
    // enum. About 120 comparisons, once per session, immediately after a QPrinter was
    // constructed — immeasurable beside that construction. Custom is skipped: it is not a
    // named size, and QPageSize{Custom} has no dimensions to apply.
    const QString wanted{QString::fromStdString(print.size)};
    bool found{false};
    for (int candidate{0}; candidate <= QPageSize::LastPageSize && !found; ++candidate)
    {
      const auto id{static_cast<QPageSize::PageSizeId>(candidate)};
      if (id != QPageSize::Custom && QPageSize::key(id) == wanted)
      {
        _sessionPageLayout.setPageSize(QPageSize{id});
        found = true;
      }
    }

    if (!found)
    {
      // No match means the key names a size this Qt build does not know. Keeping the
      // driver default is the graceful degradation: no failure to report.
      SPDLOG_WARN("Page size '{}' is unknown here; keeping the driver default",
                  print.size);
    }
  }

  if (print.orientation == "landscape")
  {
    _sessionPageLayout.setOrientation(QPageLayout::Landscape);
  }
  else if (print.orientation == "portrait")
  {
    _sessionPageLayout.setOrientation(QPageLayout::Portrait);
  }
  else if (!print.orientation.empty())
  {
    SPDLOG_WARN("Orientation '{}' is neither 'portrait' nor 'landscape'; keeping the "
                "driver default",
                print.orientation);
  }

  if (!_settings.printer.source.empty())
  {
    // A cast, not a translation table: the value is this platform's own enum written in
    // decimal. It is applied unvalidated because Qt offers no supported-list API here —
    // QPrinter::supportedPaperSources() is Windows-only (qprinter.h:141). An unavailable
    // tray is left to CUPS, which resolves it as it would for any other application.
    try
    {
      _sessionPaperSource =
        static_cast<QPrinter::PaperSource>(std::stoi(_settings.printer.source));
    }
    catch (const std::exception&)
    {
      SPDLOG_WARN("Paper source '{}' is not a number; keeping the default",
                  _settings.printer.source);
    }
  }

  // Clamp is passed DELIBERATELY: setMargins()'s policy parameter defaults to
  // Reject, which discards an out-of-range margin entirely instead of narrowing it.
  // With Reject, a saved margin tighter than the device minimum would be dropped,
  // the session would silently keep the printer's own margins, and the next
  // Page Setup > OK would persist those over the user's saved values. Clamp is what
  // "margins clamp to the driver minimum, never clip" means.
  // Read the current settings here, not a value captured earlier: seeding now
  // happens after the user may have edited them.
  const auto& margins{_settings.layout.page.margins};
  if (!_sessionPageLayout.setMargins(QMarginsF{margins.left, margins.top,
                                               margins.right, margins.bottom},
                                     QPageLayout::OutOfBoundsPolicy::Clamp))
  {
    SPDLOG_WARN("Page layout rejected margins L={} T={} R={} B={}; keeping {}",
                margins.left, margins.top, margins.right, margins.bottom,
                _sessionPageLayout.margins(QPageLayout::Inch).left());
  }
}

void MainWindow::onFilePageSetup()
{
  ensureSessionPageLayout();

  QPrinter printer{QPrinter::HighResolution};

  // Applied piece by piece rather than as one QPageLayout, and this is the fix for
  // "Page Setup forgot my paper": setPageLayout() takes no out-of-bounds
  // policy, so a single margin this printer will not accept discards the page SIZE and
  // ORIENTATION along with it, leaving the dialog showing the driver's own default while
  // the Print tab's summary — which reads the settings directly — still says A4.
  //
  // ensureSessionPageLayout() already clamps margins for exactly this reason, and passes
  // OutOfBoundsPolicy::Clamp deliberately. Doing less here was the inconsistency. Note
  // this was also the only one of the three places that apply the session layout to a
  // printer which ignored the result; QtPrintJob.cpp and QtTestPage.cpp both check it.
  //
  // Order matters: size, then orientation, then margins. Margins are legal only against a
  // known sheet, so they go last.
  printer.setPageSize(_sessionPageLayout.pageSize());
  printer.setPageOrientation(_sessionPageLayout.orientation());
  if (!printer.setPageMargins(_sessionPageLayout.margins(QPageLayout::Inch),
                              QPageLayout::Inch))
  {
    SPDLOG_WARN("onFilePageSetup: printer rejected margins L={} T={} R={} B={}; "
                "keeping its own",
                _sessionPageLayout.margins(QPageLayout::Inch).left(),
                _sessionPageLayout.margins(QPageLayout::Inch).top(),
                _sessionPageLayout.margins(QPageLayout::Inch).right(),
                _sessionPageLayout.margins(QPageLayout::Inch).bottom());
  }
  printer.setPaperSource(_sessionPaperSource);

  // What the dialog is about to open on. If this disagrees with the settings the Print tab
  // shows, the fault is no longer ours: it means QPageSetupDialog under this platform's
  // CUPS build is ignoring the printer it was handed.
  SPDLOG_DEBUG("onFilePageSetup: dialog opens on size={} orientation={}",
              printer.pageLayout().pageSize().key().toStdString(),
              printer.pageLayout().orientation() == QPageLayout::Landscape
                ? "landscape" : "portrait");

  QPageSetupDialog dialog{&printer, this};

  // QPageSetupDialog's margin spin boxes step by a flat 1.0 regardless of unit -- 1 mm is
  // fine, but 1 INCH is eleven clicks end to end and useless for the fine adjustments
  // margins need. The dialog exposes no API for this; reached by object name, the same
  // way the page-size combo bug's reproducer does --
  // there is no other way in. Names and units confirmed against Qt 6.9.2 by probing
  // findChildren<QDoubleSpinBox*>() directly: topMargin/leftMargin/rightMargin/
  // bottomMargin, suffix() "in" or "mm". Metric is left alone; only "in" is too coarse.
  for (QDoubleSpinBox* spin : dialog.findChildren<QDoubleSpinBox*>())
  {
    if (spin->objectName().endsWith(QStringLiteral("Margin"))
        && spin->suffix().trimmed() == QStringLiteral("in"))
    {
      spin->setSingleStep(0.1);
    }
  }

  if (dialog.exec() != QDialog::Accepted)
  {
    SPDLOG_DEBUG("Page Setup: cancelled");
    return;
  }

  _sessionPageLayout = printer.pageLayout();
  _sessionPaperSource = printer.paperSource();

  // Margins persist exactly as chosen: the dialog already constrained them to what this
  // driver accepts, so the stored value is the printed value and nothing re-clamps later
  // where the user cannot see it.
  const QMarginsF margins{_sessionPageLayout.margins(QPageLayout::Inch)};
  _settings.layout.page.margins.left   = static_cast<float>(margins.left());
  _settings.layout.page.margins.top    = static_cast<float>(margins.top());
  _settings.layout.page.margins.right  = static_cast<float>(margins.right());
  _settings.layout.page.margins.bottom = static_cast<float>(margins.bottom());

  _settings.layout.page.size =
    _sessionPageLayout.pageSize().key().toStdString();
  _settings.layout.page.orientation =
    _sessionPageLayout.orientation() == QPageLayout::Landscape ? "landscape" : "portrait";
  _settings.printer.source =
    std::to_string(static_cast<int>(_sessionPaperSource));

  SPDLOG_INFO("Page Setup: {}", fview::summarizePageForLog(_settings.layout.page, _settings.printer));
  persistSettings();
}

void MainWindow::onJobNotified(int event, quint64 first, quint64 second, void* /*payload*/)
{
  // The job objects are kept alive rather than reset on Done: this slot runs on the GUI
  // thread via a queued connection, but the notification came from the worker, and
  // destroying the job would join the thread that is still unwinding the call that posted
  // it. The next print or export replaces (and so destroys) it. What each message says is
  // fview's (StatusBarText.h), shared with Windows; the status line only, never a box.
  switch (static_cast<fview::NotifyEvent>(event))
  {
  case fview::NotifyEvent::ExportProgress:
    _jobProgress = fview::jobProgressText(fview::JobKind::Export, first, second);
    updateStatusBar();
    break;

  case fview::NotifyEvent::ExportDone:
    setStatusMessage(QString::fromStdString(fview::exportDoneMessage(
      first != 0, _exportJob ? _exportJob->getLinesWritten() : 0,
      _exportJob ? _exportJob->getError() : std::string{},
      _exportJob ? _exportJob->readErrors() : fview::ReadErrorTally{})));
    finishedJob();
    break;

  case fview::NotifyEvent::PrintProgress:
    _jobProgress = fview::jobProgressText(fview::JobKind::Print, first, second);
    updateStatusBar();
    break;

  case fview::NotifyEvent::PrintFinalizing:
    setStatusMessage(QString::fromStdString(fview::printFinishingMessage()));
    break;

  case fview::NotifyEvent::PrintDone:
    // getPagesRendered() is safe to read here: the worker set it before postDone(), and this
    // slot runs on the GUI thread after that.
    setStatusMessage(QString::fromStdString(fview::printDoneMessage(
      first != 0, _printJob ? _printJob->getPagesRendered() : 0,
      _printJob ? _printJob->getError() : std::string{},
      _printJob ? _printJob->readErrors() : fview::ReadErrorTally{})));
    finishedJob();
    break;

  default:
    // Data/find events belong to other owners; ContentView has its own
    // notifier and this one is only ever handed to jobs MainWindow starts.
    break;
  }
}

void MainWindow::onContentFileOpened()
{
  // Opening a file cancels any search, so the Find bar is idle again.
  _findBar->setRunning(_contentView->isSearchRunning());
  const auto metadata{_contentView->getFileMetadata()};
  if (!metadata.isValid && !metadata.filePath.empty())
  {
    // The status line and a sound, never a box. Linux used to
    // say nothing at all: the window simply stayed empty.
    SPDLOG_WARN("File not opened: {}: {}", metadata.filePath, metadata.message);
    setWindowTitle(APP_TITLE);
    const QString name{QString::fromStdString(std::filesystem::path{metadata.filePath}.filename().string())};
    setStatusMessage(metadata.message.empty()
                               ? tr("File not opened: %1").arg(name)
                               : tr("File not opened: %1 \u2014 %2")
                                   .arg(name, QString::fromStdString(metadata.message)));
    QApplication::beep();
  }
  if (metadata.isValid)
  {
    const QString name{QString::fromStdString(metadata.filePath)};
    setWindowTitle(QStringLiteral("%1 - %2").arg(name, APP_TITLE));
    // "Opened <path>, <size>", the path shortened to fit the message part as it is now. A
    // note about the open -- an unknown -f formatter -- rides along, and the path gives way.
    const QLabel* messagePart{_statusParts[static_cast<size_t>(fview::StatusPart::Message)]};
    const QFontMetrics metrics{messagePart->font()};
    setStatusMessage(QString::fromStdString(fview::openedMessage(
      metadata.filePath, metadata.fileSize, _openNote.toStdString(),
      messagePart->contentsRect().width(),
      [&metrics](const std::string& text)
      { return metrics.horizontalAdvance(QString::fromStdString(text)); })));
  }
  _openNote.clear();
  updateStatusBar();
}

// Qt's menus send a status tip on every hover, an empty one for an item without a tip, and
// QMainWindow shows it -- so merely opening a menu wiped the status line, read errors
// included. No action here sets a tip, and Windows shows no menu prompts, so none are
// shown.
bool MainWindow::event(QEvent* event)
{
  if (event->type() == QEvent::StatusTip)
  {
    return true;
  }
  return QMainWindow::event(event);
}

void MainWindow::onContentError()
{
  // The status line and a sound, never a box.
  const QString message{QString::fromStdString(_contentView->getLastError())};
  SPDLOG_ERROR("Content error: {}", message.toStdString());
  setStatusMessage(tr("Error: %1").arg(message.isEmpty() ? tr("unknown") : message));
  QApplication::beep();
}

void MainWindow::onContentStatusChanged()
{
  updateStatusBar();
}

void MainWindow::updateStatusBar()
{
  // What the parts say is fview::statusTexts()'s, shared with Windows; this only gathers state.
  const auto& info{_contentView->getRenderInfo()};
  fview::StatusData data{};
  data.hasFile = _contentView->hasFile();
  data.topOffset = info.topOffset;
  data.totalSize = info.totalSize;
  data.autowrap = _autowrapEnabled;
  data.bookmarkCount = _contentView->getBookmarkCount();
  data.formatterName = _currentFormatterName;
  data.job = _jobProgress;
  if (auto it{_settings.formatting.find(_currentFormatterName)}; it != _settings.formatting.end())
  {
    data.formatterOptions = it->second.options;
  }

  const fview::StatusTexts texts{fview::statusTexts(data)};
  for (size_t i{0}; i < fview::STATUS_PART_COUNT; ++i)
  {
    if (static_cast<fview::StatusPart>(i) != fview::StatusPart::Message)
    {
      setLabelText(_statusParts[i], QString::fromStdString(texts[i]));
    }
  }
}
