#include "ContentView.h"

#include <algorithm>
#include <cmath>
#include <memory>

#include <QApplication>
#include <QClipboard>
#include <QFont>
#include <QGuiApplication>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QScrollBar>
#include <QWheelEvent>

#include <AppPaths.h>
#include <StatusBarText.h>
#include <StyleComposer.h>
#include <spdlog/spdlog.h>

using fview::MAX_FILE_OFFSET;
using fview::TEXT_MARGIN_DIP;

namespace
{
// Scale large file sizes into the int scrollbar range (same masking idea as
// the Windows VirtualScrollView)
constexpr uint64_t SCROLL_RANGE_MASK{0x7FFFFFFF};
}  // namespace

ContentView::ContentView(QWidget* parent)
  : QWidget{parent}
  , _model{_lineCache}
  , _dataProvider{[](const fview::FormattedBlockPtr& block) { return block; }}
{
  // Qt's focus model delivers key events here directly — no forward-from-parent
  // workaround needed (unlike the Win32 ContentWindow)
  setFocusPolicy(Qt::StrongFocus);

  _vScrollBar = new QScrollBar{Qt::Vertical, this};
  _hScrollBar = new QScrollBar{Qt::Horizontal, this};

  // Vertical thumb rule (SB_THUMBTRACK carries over to Qt): line/page steps via
  // actionTriggered, jumps only on sliderReleased; sliderMoved is ignored.
  connect(_vScrollBar, &QScrollBar::actionTriggered, this, &ContentView::onVScrollAction);
  connect(_vScrollBar, &QScrollBar::sliderReleased, this, &ContentView::onVScrollReleased);

  // Horizontal data is always in memory, so live tracking is cheap (mirrors
  // the Windows SB_THUMBTRACK fall-through for the horizontal bar)
  connect(_hScrollBar, &QScrollBar::actionTriggered, this, &ContentView::onHScrollAction);
  connect(_hScrollBar, &QScrollBar::sliderMoved, this, &ContentView::onHScrollMoved);

  _dataProvider.setNotifier(&_notifier);
  connect(&_notifier, &QtNotifier::notified, this, &ContentView::onNotified,
          Qt::QueuedConnection);

  _lineCache.setMaxBytes(fview::DISPLAY_CACHE_BYTES);

  _wheelScrollLines = QApplication::wheelScrollLines();
  _bookmarksFilePath = fview::getAppPaths().bookmarksFile;
}

ContentView::~ContentView()
{
  _dataProvider.shutdown();
}

void ContentView::applySettings(const fview::Settings& settings)
{
  _style.applySettings(settings.appearance, settings.appearance.display.body.lineSpacing);
  _model.setLayout(fview::LayoutConfig::fromSettings(settings.layout.display));
  _showHScrollBar = settings.layout.display.showHorizontalScrollBar;

  // One set of titles, two renderings, two flags: layout.showTitles pins them here,
  // printSettings.showTitles repeats them on every printed page. The two wishes are
  // genuinely independent.
  setTitles(settings.titles, settings.layout.display.showTitles);
  layoutScrollBars();
  update();
}

void ContentView::setTitles(const std::vector<fview::Title>& titles, bool show)
{
  // The one place fview::Title is flattened to text for the view. It was briefly done here
  // and again in MainWindow; two copies of one mapping is how the two disagree later.
  _titles.clear();
  _titles.reserve(titles.size());
  for (const fview::Title& title : titles)
  {
    _titles.push_back(title.text);
  }
  _showTitles = show;
  update();
}

float ContentView::titleBandHeight(float lineHeight) const
{
  return ::titleBandHeight(_titles, _showTitles, lineHeight);
}

void ContentView::paintTitleBand(QPainter& painter, float lineHeight, float textLeft,
                                 float viewportWidth, float topMargin) const
{
  renderTitleBand(painter, _titles, _showTitles, _style, lineHeight, textLeft, viewportWidth,
                  topMargin);
}

void ContentView::setShowGutter(bool show)
{
  auto layout{_model.getLayout()};
  layout.showGutter = show;
  _model.setLayout(layout);
  update();
}

void ContentView::openFile(const std::string& filePath, size_t initialLines)
{
  // A search in flight against the previously-open file must not deliver a
  // stale result once we've switched to a different file (stale-search rule)
  searchCancel();

  _currentFilePath = filePath;
  _fileOpenPending = true;
  _bookmarkStore.setFile(filePath, _bookmarksFilePath);
  _lineCache.openBatch();
  fview::DataProviderT<char>::DataRequest request{};
  request.position = 0;
  request.lines = initialLines;
  _dataProvider.openFile(filePath, request);
}

void ContentView::closeFile()
{
  // Same stale-search rule as openFile()
  searchCancel();

  _currentFilePath.clear();
  _fileOpenPending = false;
  clearPendingJumps();
  _bookmarkStore.setFile({}, {});
  _lineCache.clear();
  _selection.clear();
  _currentLineOffset.reset();
  (void)_model.restart(0, 0);  // no file — nothing to request
  update();
  _dataProvider.openFile({}, fview::DataProviderT<char>::DataRequest{});
}

void ContentView::setFormatter(const std::string& name, const fview::FormatterOptions& options)
{
  if (!name.empty())
  {
    _currentFormatterName = name;
  }
  _currentFormatterOptions = options;
  _dataProvider.setFormatter(name, options);
}

void ContentView::gotoOffset(uint64_t offset)
{
  verticalScroll(fview::VScrollAction::Position, 0, offset);
}

void ContentView::refreshData(uint64_t position, size_t lines, size_t bytes)
{
  clearPendingJumps();
  _lineCache.clear();
  _lineCache.openBatch();
  if (!_currentFilePath.empty())
  {
    fview::DataProviderT<char>::DataRequest request{};
    request.position = position;
    request.lines = lines;
    request.bytes = bytes;
    _dataProvider.requestData(request);
  }
}

fview::DataProviderT<char>::FileMetadata ContentView::getFileMetadata() const
{
  return _dataProvider.getFileMetadata();
}

std::string ContentView::getLastError() const
{
  return _dataProvider.getLastError();
}

const fview::RenderInfo& ContentView::getRenderInfo() const
{
  return _model.getRenderInfo();
}

size_t ContentView::getBookmarkCount() const
{
  return _bookmarkStore.count();
}

void ContentView::bookmarkToggle()
{
  const auto& info{_model.getRenderInfo()};
  const uint64_t lineEnd{0 < info.topNextOffset ? info.topNextOffset : info.topOffset + 1};
  _bookmarkStore.toggle(info.topOffset, lineEnd);
  update();
}

void ContentView::bookmarkNext()
{
  const auto& info{_model.getRenderInfo()};
  const auto [offset, wrapped]{_bookmarkStore.next(_currentLineOffset.value_or(info.topOffset))};
  if (offset != MAX_FILE_OFFSET)
  {
    SPDLOG_INFO("Bookmark next: offset {}{}", offset, wrapped ? " (wrapped)" : "");
    _currentLineOffset = offset;
    if (info.topOffset <= offset && offset <= info.bottomOffset)
    {
      update();
    }
    else
    {
      gotoOffset(offset);
    }
    // Every move says whether it wrapped: an empty message clears the last "wrapped".
    emit transientStatus(wrapped ? QString::fromStdString(fview::bookmarkSearchWrappedMessage()) : QString{});
  }
}

void ContentView::bookmarkPrev()
{
  const auto& info{_model.getRenderInfo()};
  const auto [offset, wrapped]{_bookmarkStore.prev(_currentLineOffset.value_or(info.topOffset))};
  if (offset != MAX_FILE_OFFSET)
  {
    SPDLOG_INFO("Bookmark previous: offset {}{}", offset, wrapped ? " (wrapped)" : "");
    _currentLineOffset = offset;
    if (info.topOffset <= offset && offset <= info.bottomOffset)
    {
      update();
    }
    else
    {
      gotoOffset(offset);
    }
    // Every move says whether it wrapped: an empty message clears the last "wrapped".
    emit transientStatus(wrapped ? QString::fromStdString(fview::bookmarkSearchWrappedMessage()) : QString{});
  }
}

void ContentView::errorNext()
{
  errorNavigate(true);
}

void ContentView::errorPrev()
{
  errorNavigate(false);
}

void ContentView::errorNavigate(bool forward)
{
  // An error is navigable only while its line is cached, and moving to one must not read:
  // a read would ask for the failed range again. So the new top is one whose whole screen
  // is cached (cachedTopFor()), which the Position scroll serves from the cache.
  const auto& info{_model.getRenderInfo()};
  const auto stop{_lineCache.nextErrorLine(_currentLineOffset.value_or(info.topOffset), forward)};
  if (!stop)
  {
    return;
  }
  SPDLOG_INFO("Error {}: offset {}{}", forward ? "next" : "previous", stop->offset,
              stop->wrapped ? " (wrapped)" : "");
  _currentLineOffset = stop->offset;
  if (info.topOffset <= stop->offset && stop->offset <= info.bottomOffset)
  {
    update();
  }
  else
  {
    verticalScroll(fview::VScrollAction::Position, 0,
                   fview::cachedTopFor(_lineCache, stop->offset, info.linesVisible));
  }
  // Every move says whether it wrapped: an empty message clears the last "wrapped".
  emit transientStatus(stop->wrapped ? QString::fromStdString(fview::errorSearchWrappedMessage()) : QString{});
}

void ContentView::bookmarkClear()
{
  _bookmarkStore.clear();
  update();
}

// Persistence is off by default (BookmarkStore's documented default), so this is
// how a user opts in. Turning it off erases the current file's entry from the
// bookmarks file — the store's own behaviour, and the reason the menu item is a
// checkmark rather than a "Save now" command: it selects a mode, not an action.
void ContentView::bookmarkToggleSave()
{
  _bookmarkStore.setPersistence(!_bookmarkStore.isPersistenceEnabled());
}

bool ContentView::isBookmarkPersistenceEnabled() const
{
  return _bookmarkStore.isPersistenceEnabled();
}

bool ContentView::zoomIn()
{
  const bool changed{_style.increaseFontSize()};
  if (changed)
  {
    update();
  }
  return changed;
}

bool ContentView::zoomOut()
{
  const bool changed{_style.decreaseFontSize()};
  if (changed)
  {
    update();
  }
  return changed;
}

bool ContentView::zoomReset()
{
  const bool changed{_style.resetFontSize()};
  if (changed)
  {
    update();
  }
  return changed;
}

std::string ContentView::selectionText() const
{
  // Unix-convention line breaks; the Windows GUI keeps CRLF (the two-argument
  // getSelectionText overload) — this is the documented platform divergence.
  static constexpr std::string_view LF{"\n"};
  return fview::getSelectionText(_lineCache, _selection.state(), LF);
}

void ContentView::copyToClipboard()
{
  const std::string text{selectionText()};
  if (text.empty())
  {
    return;
  }

  const QString copied{QString::fromUtf8(text.data(), static_cast<qsizetype>(text.size()))};
  QClipboard* clipboard{QGuiApplication::clipboard()};
  clipboard->setText(copied, QClipboard::Clipboard);

  // X11's primary selection is a second, independent buffer: middle-click pastes
  // from it, not from CLIPBOARD, so a selection copied only to CLIPBOARD cannot be
  // middle-clicked into a terminal — the one clipboard behaviour a Linux user
  // expects that has no Windows counterpart. Guarded because Wayland and Windows
  // have no primary selection and the call would be a silent no-op there.
  if (clipboard->supportsSelection())
  {
    clipboard->setText(copied, QClipboard::Selection);
  }
}

void ContentView::selectAll()
{
  applySelectionEffects(_selection.selectAll(_lineCache));
}

std::pair<uint64_t, uint64_t> ContentView::getSelectionByteRange() const
{
  return _selection.byteRange(_lineCache);
}

void ContentView::applySelectionEffects(const fview::SelectionControllerT<char>::Effects& effects)
{
  if (effects.clickedLine.has_value())
  {
    _currentLineOffset = *effects.clickedLine;
    // The user deliberately repositioned — a pending search wrap is dismissed;
    // the active match highlight intentionally stays visible
    _search.dismissWrap();
  }
  if (effects.repaint)
  {
    update();
  }
}

fview::SelectionPoint ContentView::hitTestEvent(const QMouseEvent* event,
                                                fview::BelowText belowText) const
{
  float lineHeight{_style.lineHeight()};
  lineHeight = 0 < lineHeight ? lineHeight : 10.0F;
  float charWidth{_style.charWidth()};
  charWidth = 0 < charWidth ? charWidth : 8.0F;

  // The pinned band comes off mouseY first. ScrollModelT::hitTest() measures from
  // RenderInfo::topMargin, but paintEvent() draws the body from topMargin PLUS the band —
  // so without this a click lands one line lower per title shown. Windows does the same
  // subtraction in VirtualScrollView::hitTest().
  //
  // Deliberately not clamped at zero: a click inside the band itself yields a negative y,
  // which hitTest() resolves to the top line. That is what Windows does too.
  const float mouseY{static_cast<float>(event->position().y()) - titleBandHeight(lineHeight)};

  return _model.hitTest(static_cast<float>(event->position().x()), mouseY,
                        lineHeight, charWidth, belowText);
}

void ContentView::mousePressEvent(QMouseEvent* event)
{
  SPDLOG_TRACE("ContentView: mousePress button={} x={:.0f} y={:.0f}", static_cast<int>(event->button()),
               event->position().x(), event->position().y());
  if (event->button() != Qt::LeftButton)
  {
    QWidget::mousePressEvent(event);
    return;
  }

  const fview::SelectionPoint pt{hitTestEvent(event)};
  if (pt.lineOffset == MAX_FILE_OFFSET)
  {
    return;
  }

  // Ctrl+click toggles a bookmark on the clicked line — checked before the
  // selection dispatch, exactly as ContentWindow::onLButtonDown does
  if (0 != (event->modifiers() & Qt::ControlModifier))
  {
    if (auto iter{_lineCache.find(pt.lineOffset)}; iter.valid())
    {
      const uint64_t lineEnd{pt.lineOffset + (*iter).information.fileBytes};
      _bookmarkStore.toggle(pt.lineOffset, lineEnd);
      update();
    }
    return;
  }

  fview::SelectionControllerT<char>::ClickEnvironment env{};
  env.tickNow = static_cast<unsigned long>(event->timestamp());
  env.doubleClickMs = static_cast<unsigned long>(QApplication::doubleClickInterval());
  env.cxDoubleClick = QApplication::startDragDistance();
  env.cyDoubleClick = QApplication::startDragDistance();

  const bool shift{0 != (event->modifiers() & Qt::ShiftModifier)};
  const int x{static_cast<int>(event->position().x())};
  const int y{static_cast<int>(event->position().y())};
  applySelectionEffects(_selection.buttonDown(pt, shift, x, y, env, _lineCache));
}

void ContentView::mouseMoveEvent(QMouseEvent* event)
{
  // A drag below the last line selects to its end
  const fview::SelectionPoint pt{hitTestEvent(event, fview::BelowText::LastLineEnd)};
  applySelectionEffects(_selection.mouseMove(pt));
}

void ContentView::mouseReleaseEvent(QMouseEvent* event)
{
  if (event->button() != Qt::LeftButton)
  {
    QWidget::mouseReleaseEvent(event);
    return;
  }
  applySelectionEffects(_selection.buttonUp(_lineCache));
}

void ContentView::mouseDoubleClickEvent(QMouseEvent* event)
{
  if (event->button() != Qt::LeftButton)
  {
    QWidget::mouseDoubleClickEvent(event);
    return;
  }
  const fview::SelectionPoint pt{hitTestEvent(event)};
  applySelectionEffects(_selection.doubleClick(pt,
                                               static_cast<int>(event->position().x()),
                                               static_cast<int>(event->position().y()),
                                               static_cast<unsigned long>(event->timestamp()),
                                               _lineCache));
}

void ContentView::onNotified(int event, quint64 a, quint64 b, void* payload)
{
  switch (static_cast<fview::NotifyEvent>(event))
  {
  case fview::NotifyEvent::FileOpened:
    onFileOpened();
    break;

  case fview::NotifyEvent::DataReady:
    onDataReady();
    break;

  case fview::NotifyEvent::Error:
    emit errorOccurred();
    break;

  case fview::NotifyEvent::FindResult:
    onFindResult(static_cast<fview::FindOutcome*>(payload));
    break;

  case fview::NotifyEvent::FindNotFound:
    _search.onNotFound(static_cast<fview::FindOutcome*>(payload));  // next find wraps from the opposite edge
    QApplication::beep();
    emit searchStatusChanged();
    break;

  case fview::NotifyEvent::FindAllResult:
    onFindAllResult(static_cast<fview::FindAllOutcome*>(payload));
    break;

  case fview::NotifyEvent::FindProgress:
    _search.onFindProgress(a, b);
    emit searchProgressChanged();
    break;

  case fview::NotifyEvent::StartResolved:
    onStartResolved(static_cast<fview::StartOutcome*>(payload));
    break;

  default:
    // Export/print events go to MainWindow's notifier, never this one.
    SPDLOG_WARN("ContentView: unhandled notify event={} payload={}", event,
                payload != nullptr);
    break;
  }
}

void ContentView::onFindResult(fview::FindOutcome* heapOutcome)
{
  if (auto match{_search.onFindResult(heapOutcome)}; match)
  {
    _currentLineOffset = match->lineOffset;
    const auto& info{_model.getRenderInfo()};
    const bool lineVisible{info.topOffset <= match->lineOffset &&
                           match->lineOffset <= info.bottomOffset};
    if (!lineVisible)
    {
      gotoOffset(match->lineOffset);
    }
    scrollMatchIntoView(*match);
    update();
  }
  emit searchStatusChanged();
  emit statusChanged();
}

void ContentView::onStartResolved(fview::StartOutcome* heapOutcome)
{
  if (auto outcome{_search.onStartResolved(heapOutcome)}; outcome)
  {
    gotoOffset(outcome->start);
    if (outcome->match)
    {
      _currentLineOffset = outcome->match->lineOffset;
      scrollMatchIntoView(*outcome->match);
    }
    else if (outcome->findAsked || !outcome->pastEnd.empty())
    {
      QApplication::beep();  // as a Find that finds nothing
    }
    update();
    emit statusChanged();
  }
  emit searchStatusChanged();
}

void ContentView::onFindAllResult(fview::FindAllOutcome* heapOutcome)
{
  // The controller takes ownership and adds the bookmarks: Mark All only adds.
  (void)_search.onFindAllResult(heapOutcome, _bookmarkStore);
  update();
  emit searchStatusChanged();
  emit statusChanged();
}

void ContentView::scrollMatchIntoView(const fview::SearchMatch& match)
{
  const auto& info{_model.getRenderInfo()};
  if (0 == info.visibleColumns)
  {
    return;
  }

  constexpr size_t CONTEXT{4};
  const size_t wStart{match.wcharStart};
  const size_t wEnd{wStart + match.wcharLength};
  const size_t hOff{info.horizontalOffset};
  const size_t visible{info.visibleColumns};

  if (hOff <= wStart && wEnd <= hOff + visible)
  {
    return;  // already fully visible
  }

  size_t newOff{};
  if (wStart < hOff || visible <= match.wcharLength)
  {
    // Off-left or wider than viewport: show start with left context
    newOff = CONTEXT <= wStart ? wStart - CONTEXT : 0;
  }
  else
  {
    // Off-right: scroll so match end sits CONTEXT chars from the right edge
    const size_t ideal{wEnd + CONTEXT};
    newOff = visible < ideal ? ideal - visible : 0;
  }

  horizontalScroll(fview::HScrollAction::ThumbPosition, static_cast<int>(newOff));
}

void ContentView::searchFindNext(const QString& query, bool caseSensitive)
{
  const QByteArray utf8{query.toUtf8()};
  _search.findNext(_notifier, _currentFilePath, _currentFormatterName,
                   _currentFormatterOptions, utf8.toStdString(), caseSensitive,
                   _currentLineOffset, _model.getRenderInfo().topOffset);
}

void ContentView::searchFindPrev(const QString& query, bool caseSensitive)
{
  const QByteArray utf8{query.toUtf8()};
  _search.findPrev(_notifier, _currentFilePath, _currentFormatterName,
                   _currentFormatterOptions, utf8.toStdString(), caseSensitive,
                   _currentLineOffset, _model.getRenderInfo().topOffset);
}

void ContentView::searchBookmarkAll(const QString& query, bool caseSensitive)
{
  const QByteArray utf8{query.toUtf8()};
  _search.bookmarkAll(_notifier, _currentFilePath, _currentFormatterName,
                      _currentFormatterOptions, utf8.toStdString(), caseSensitive);
}

void ContentView::searchCancel()
{
  _search.cancel();
  update();
  emit searchStatusChanged();
}

void ContentView::searchStop()
{
  _search.stop();
}

bool ContentView::isSearchRunning() const
{
  return _search.isRunning();
}

QString ContentView::getSearchProgress() const
{
  return QString::fromStdString(_search.progressText());
}

QString ContentView::getSearchStatus() const
{
  return _search.getStatus();
}

void ContentView::onFileOpened()
{
  auto metadata{_dataProvider.getFileMetadata()};
  if (!metadata.isValid)
  {
    // Open failed (or this is the close path): no DataReady will follow, so
    // release the request suppression here
    _fileOpenPending = false;
  }
  if (!metadata.isValid && !metadata.filePath.empty())
  {
    // The open failed. openFile() named the file before knowing; left named, the next paint
    // asked for data from a file that never opened. Back to the no-file state closeFile()
    // leaves.
    _currentFilePath.clear();
    clearPendingJumps();
    _bookmarkStore.setFile({}, {});
    _lineCache.clear();
    _selection.clear();
    _currentLineOffset.reset();
    (void)_model.restart(0, 0);
    update();
  }
  if (metadata.isValid)
  {
    _currentFilePath = metadata.filePath;
    clearPendingJumps();
    _lineCache.clear();
    _selection.clear();
    // "You are here" belongs to the previous file: kept, it would start the first
    // Find past this file's end, or part-way in
    _currentLineOffset.reset();
    // The DataProvider already has the initial data request in flight from
    // openFile(); do not issue a second one here.
    (void)_model.restart(metadata.fileSize, 0);
    // The command line's start, resolved in the background: it may walk the file, and the
    // view shows the top meanwhile. StartResolved jumps there.
    if (_pendingStart)
    {
      _search.resolveStart(_notifier, _currentFilePath, _currentFormatterName, _currentFormatterOptions,
                           *_pendingStart);
    }
  }
  _pendingStart.reset();
  // else: close path — state was already cleared synchronously by closeFile();
  // stale DataReady notifications are dropped by onDataReady().

  emit fileOpened();
}

void ContentView::onDataReady()
{
  if (_currentFilePath.empty())
  {
    return;
  }

  // The open's initial data has arrived — paints may issue their own
  // requests from here on. (Kept armed through FileOpened because a paint
  // between FileOpened and this point would duplicate the initial region
  // with a request the identity-based coalescing cannot recognize.)
  _fileOpenPending = false;

  unsigned count{0};
  for (auto result{_dataProvider.getData()}; !result.blocks.empty();
       result = _dataProvider.getData())
  {
    // One read per call: addBlocks() orders a backward read's blocks so none of them
    // reads as a jump. Each result is a separate request, so they are not merged.
    _lineCache.addBlocks(result.blocks);
    count += static_cast<unsigned>(result.blocks.size());
  }
  _lineCache.closeBatch(_model.getRenderInfo().visibleRange());
  if (const std::string changes{_lineCache.takeChangeSummary()}; !changes.empty())
  {
    SPDLOG_INFO("LineCache: {}", changes);
  }

  SPDLOG_DEBUG("ContentView::onDataReady blocks={}", count);
  _model.setFileSize(_dataProvider.getFileMetadata().fileSize);

  // A deferred jump (see verticalScroll) waits here for its target region.
  // Applying it is now a cache hit → immediate repaint of the new position, with
  // no blank frame in between. If this DataReady is for an older request that
  // doesn't cover the target, keep showing the old view — the jump's own data is
  // still on its way.
  //
  // applyScroll(), never verticalScroll(): re-entering the latter would re-run the
  // arm predicate, and a cache holding the target but fewer than linesVisible lines
  // after it would re-arm and re-request the identical region — a spin, not a retry.
  // One deferral means one fetch, and if the viewport lands short, paintEvent's
  // incompleteRender path tops it up, which is the mechanism that exists for exactly
  // that. This is why the release below may use a predicate weaker than its arm.
  if (_pendingJumpOffset.has_value())
  {
    if (_lineCache.hasLines(*_pendingJumpOffset, 1, false))
    {
      const uint64_t target{*_pendingJumpOffset};
      _pendingJumpOffset.reset();
      applyScroll(fview::VScrollAction::Position, 0, target);
    }
    return;
  }

  // Ctrl+End waiting on the tail, same shape: re-issue Bottom once the lines are
  // here, and it takes the cache-hit path with nothing blank in between. An
  // earlier request's data that does not reach the end leaves the old view up.
  if (_pendingBottom)
  {
    // The strict predicate stays, but no longer because the two conditions must
    // agree — applyScroll() cannot re-arm, so the trade-the-frame-back-and-forth
    // failure is structurally gone. It stays because
    // applying Bottom before the tail is cached paints the blank frame this
    // deferral exists to prevent: the model slams topOffset to totalSize - 1 and
    // the render walks forward from the last byte with nothing to draw.
    if (const auto& info{_model.getRenderInfo()};
        0 < info.totalSize
        && _lineCache.hasLines(info.totalSize - 1, info.linesVisible, true))
    {
      _pendingBottom = false;
      applyScroll(fview::VScrollAction::Bottom, 0, 0);
    }
    return;
  }

  // If this data was needed to complete a backward LineUp/PageUp walk that ran
  // out of cache, continue that walk now against the larger cache rather than
  // repainting with a topOffset that's still short of where it should be.
  if (auto more{_model.continuePendingScroll()}; more.lines != 0 || more.bytes != 0)
  {
    requestData(more);
  }
  else
  {
    update();
  }
  emit statusChanged();
}

void ContentView::clearPendingJumps()
{
  _pendingJumpOffset.reset();
  _pendingBottom = false;
}

/// This is the deferral policy. The move itself is applyScroll(); keeping them apart is
/// what stops a released jump from re-entering the policy that armed it, so every path
/// here either defers exactly once or applies immediately.
void ContentView::verticalScroll(fview::VScrollAction action, int count, uint64_t offset)
{
  // Any explicit scroll supersedes a jump still waiting for its data.
  clearPendingJumps();

  // Deferred jump: a Position target outside the cache would blank the view
  // until its fetch lands (the "search blink" — the render walks forward from
  // the new topOffset and finds nothing). Instead, leave the model where it
  // is, fetch the target region (the same request the model's Position action
  // would build), and let onDataReady() apply the jump once the data is here.
  // In-cache targets, jumps past EOF (the model clamps those), and the
  // pre-first-render state (linesVisible == 0) take the normal path.
  if (const auto& info{_model.getRenderInfo()};
      action == fview::VScrollAction::Position && !_currentFilePath.empty()
      && 0 < info.linesVisible && offset < info.totalSize
      && !_lineCache.hasLines(offset, info.linesVisible, false))
  {
    _pendingJumpOffset = offset;
    _lineCache.openBatch();
    fview::MoreDataRequest more{};
    more.position = offset;
    more.lines = info.linesVisible;
    more.direction = fview::ReadDirection::BackThenForward;
    requestData(more);
    return;
  }

  // The same deferral for Ctrl+End. The model's Bottom action slams
  // topOffset to totalSize - 1 and asks for a single line backward, so every
  // paint between the keypress and that fetch walks forward from the last byte
  // and finds nothing to draw — a blink. A flag rather than an offset: the last page's top
  // is not knowable until its lines are cached. Ask for a viewport's worth in
  // one go, so applying Bottom afterwards is a hit for the whole page rather
  // than the start of another round trip.
  if (const auto& info{_model.getRenderInfo()};
      action == fview::VScrollAction::Bottom && !_currentFilePath.empty()
      && 0 < info.linesVisible && 0 < info.totalSize
      && !_lineCache.hasLines(info.totalSize - 1, info.linesVisible, true))
  {
    _pendingBottom = true;
    _lineCache.openBatch();
    fview::MoreDataRequest more{};
    more.position = info.totalSize;
    more.lines = info.linesVisible;
    more.direction = fview::ReadDirection::Backward;
    requestData(more);
    return;
  }

  applyScroll(action, count, offset);
}

void ContentView::applyScroll(fview::VScrollAction action, int count, uint64_t offset)
{
  _lineCache.openBatch();
  auto more{_model.verticalScroll(action, count, offset)};
  requestData(more);
  emit statusChanged();
}

void ContentView::horizontalScroll(fview::HScrollAction action, int count)
{
  _model.horizontalScroll(action, count);
  update();
}

void ContentView::requestData(const fview::MoreDataRequest& more, bool repaintOnCacheHit)
{
  if (_fileOpenPending)
  {
    // The open's initial request already covers the viewport; a paint that
    // races it against the empty cache must not request the same data again.
    return;
  }

  if (more.lines == 0 && more.bytes == 0)
  {
    update();
    return;
  }

  const bool backward{more.direction == fview::ReadDirection::Backward};
  const bool backThenForward{more.direction == fview::ReadDirection::BackThenForward};

  // A positional jump (BackThenForward) whose viewport is fully cached — e.g. a
  // search match a few lines away during F3 walking — needs no fetch: fetching
  // anyway repaints against a cache that no longer matches topOffset, one blank
  // flicker frame per match. The backward-context half of the jump is covered
  // too: a hit means the cached range extends above the target, and scrolling
  // past it issues a normal Backward fetch. guiwin32/ContentWindow.cpp does the same.
  const bool cacheHit{_lineCache.hasLines(more.position, more.lines, backward)};

  if (!_currentFilePath.empty() && !cacheHit)
  {
    fview::DataProviderT<char>::DataRequest request{};
    request.position = more.position;
    request.lines = more.lines;
    request.bytes = more.bytes;
    request.direction = more.direction;

    // Advance the request position to the true gap boundary, skipping bytes the
    // cache already holds. When the boundary line is incomplete (cut at a chunk
    // boundary) we must back up to that line's start so the cache's overlap
    // handling can replace it with the fully-formed line from the new block.
    // Note: BackThenForward is a positional jump; skip this optimization.
    if (!backThenForward)
    {
      auto cached{_lineCache.cacheRange()};
      if (!backward && cached.start <= request.position && request.position < cached.next)
      {
        auto last{_lineCache.lastLine()};
        request.position = (!last.empty() && last.information.isIncomplete)
                             ? last.information.fileOffset
                             : cached.next;
      }
      else if (backward && cached.start < request.position && request.position <= cached.next)
      {
        auto first{_lineCache.firstLine()};
        request.position = (!first.empty() && first.information.isIncomplete)
                             ? first.information.nextOffset()
                             : cached.start;
      }
    }

    SPDLOG_DEBUG("ContentView::requestData offset={} lines={} bytes={} direction={}",
                request.position, request.lines, request.bytes,
                static_cast<int>(request.direction));
    _dataProvider.requestData(request);
  }
  else if (!_currentFilePath.empty() && repaintOnCacheHit)
  {
    // Cache hit — repaint immediately without waiting for async data.
    // (Callers inside paintEvent pass repaintOnCacheHit=false: see paintEvent.)
    update();
  }
  // No file open: nothing to display, do not schedule a repaint
}

int ContentView::viewportWidth() const
{
  return width() - _vScrollBar->sizeHint().width();
}

// Hiding the horizontal bar must also reclaim its band: leave it out of this
// height and the viewport keeps a dead strip the text never reaches, and the
// vertical bar stops one bar-height short of the bottom.
int ContentView::viewportHeight() const
{
  return height() - horizontalBarHeight();
}

int ContentView::horizontalBarHeight() const
{
  return _showHScrollBar ? _hScrollBar->sizeHint().height() : 0;
}

void ContentView::layoutScrollBars()
{
  const int sbWidth{_vScrollBar->sizeHint().width()};
  const int sbHeight{horizontalBarHeight()};
  _hScrollBar->setVisible(_showHScrollBar);
  _vScrollBar->setGeometry(width() - sbWidth, 0, sbWidth, height() - sbHeight);
  _hScrollBar->setGeometry(0, height() - sbHeight, width() - sbWidth, sbHeight);
}

void ContentView::resizeEvent(QResizeEvent* event)
{
  SPDLOG_TRACE("ContentView: resize {}x{}", event->size().width(), event->size().height());
  QWidget::resizeEvent(event);
  layoutScrollBars();
}

void ContentView::paintEvent(QPaintEvent* /*event*/)
{
  QPainter painter{this};
  painter.setFont(_style.font());

  auto& info{_model.info()};
  const auto& layout{_model.getLayout()};

  float lineHeight{_style.lineHeight()};
  lineHeight = 0 < lineHeight ? lineHeight : 10.0F;
  float charWidth{_style.charWidth()};
  charWidth = 0 < charWidth ? charWidth : 8.0F;
  const float vpWidth{static_cast<float>(viewportWidth())};
  const float vpHeight{static_cast<float>(std::max(viewportHeight(), 0))};

  // linesVisible must match EXACTLY what renderLines can fit: the walk starts at
  // topMargin (plus the band) and runs while yPos < vpHeight. The arithmetic and the
  // reasoning now live in fview::visibleLineBudget() (common/ScrollModel.h), shared with
  // the Win32 renderer — which had its own copy without the topMargin term and spun the
  // very repaint loop the comment here was written about.
  //
  // The pinned title band is subtracted here and added to geom.topMargin below. One
  // quantity, both sides of the same equation: that is what makes it impossible for the
  // budget and the walk to drift apart as the band grows or shrinks.
  const float bandHeight{titleBandHeight(lineHeight)};
  info.linesVisible =
    fview::visibleLineBudget(vpHeight, lineHeight, info.topMargin, bandHeight);

  info.offsetGutterWidth = gutterWidth(layout.showGutter, charWidth);

  {
    const float textAreaWidth{vpWidth - info.offsetGutterWidth - TEXT_MARGIN_DIP};
    info.visibleColumns =
      0 < textAreaWidth ? static_cast<size_t>(textAreaWidth / charWidth) : 80;
  }

  painter.fillRect(rect(), _style.backgroundColor());
  paintGutterColumn(painter, _style, info.offsetGutterWidth, vpHeight);

  info.bottomOffset = 0;
  info.linesRendered = 0;

  ViewportGeometry geom{};
  geom.lineHeight = lineHeight;
  geom.charWidth = charWidth;
  geom.yMax = vpHeight;
  geom.textClipLeft = layout.showGutter ? info.offsetGutterWidth + 1.0F : 0.0F;
  geom.viewportWidth = vpWidth;
  geom.topMargin = info.topMargin + bandHeight;
  geom.textLeft = info.offsetGutterWidth + TEXT_MARGIN_DIP -
                  static_cast<float>(info.horizontalOffset) * charWidth;

  _model.setCurrentLine(_currentLineOffset.value_or(MAX_FILE_OFFSET));

  const auto highlights{_search.makeHighlights(_lineCache)};

  // Before the body, so a long title cannot paint over the first body line; the band's own
  // fill covers the strip the body no longer occupies.
  paintTitleBand(painter, lineHeight, geom.textLeft, vpWidth, info.topMargin);

  const fview::LineInformation lastLine{
    renderLines(painter, geom, _model, _style, _bookmarkStore, highlights, &_selection.state())};
  _model.setEndOfFileInWindow(lastLine.isEndOfFile);

  if (info.nextOffset == 0 && info.totalSize != 0)
  {
    // Worded as guiwin32's VirtualScrollView::render(), so the two logs compare line for line.
    const auto crange{_lineCache.cacheRange()};
    SPDLOG_DEBUG("LOADING: RenderInfo total={} top={} tnext={} bottom={} next={} visible={} rendered={} cache-({},{})",
                 info.totalSize, info.topOffset, info.topNextOffset, info.bottomOffset,
                 info.nextOffset, info.linesVisible, info.linesRendered, crange.start, crange.next);

    painter.setPen(_style.textColor());
    painter.drawText(QPointF{info.offsetGutterWidth + TEXT_MARGIN_DIP,
                             info.topMargin + _style.ascent()},
                     QStringLiteral("Loading..."));
  }

  updateVerticalScrollBar();
  updateHorizontalScrollBar();

  SPDLOG_TRACE("RENDERINFO: {}", info.toString());

  // Determine if we need more data. requestData only queues the request and
  // wakes the worker, so it is safe inside paintEvent — but a cache HIT here
  // must NOT schedule a repaint: we just painted everything the cache offers,
  // so another paint of the same cache is a pure no-op, and update()-on-hit
  // from inside a paint is the seed of a silent infinite repaint loop
  // whenever linesVisible and the walk disagree by even one line.
  if (auto more{_model.createDataRequest(lastLine)};
      more.incompleteRender && (more.lines != 0 || more.bytes != 0))
  {
    requestData(more, false);
  }

  // The paint pass corrects render info (topOffset snapping, bottomOffset);
  // let the status bar pick that up. MainWindow only touches labels whose
  // text actually changed, so this cannot re-invalidate this widget.
  emit statusChanged();
}

void ContentView::updateVerticalScrollBar()
{
  const auto& info{_model.getRenderInfo()};

  uint64_t scaledMax{info.totalSize};
  uint64_t scaleFactor{1};
  while (SCROLL_RANGE_MASK < scaledMax)
  {
    scaledMax = (scaledMax + 1) / 2;
    scaleFactor *= 2;
  }
  _vScrollScale = scaleFactor;

  uint64_t page{(info.nextOffset - info.topOffset) / scaleFactor};
  page = 0 < page ? page : 1;

  int maximum{static_cast<int>(page < scaledMax ? scaledMax - page : 0)};
  int position{static_cast<int>(info.topOffset / scaleFactor)};

  // Single line or less: nothing to scroll
  if (info.topOffset == 0 && info.totalSize == info.nextOffset && info.linesRendered <= 1)
  {
    maximum = 0;
    position = 0;
    page = 1;
  }

  // While the user is dragging the thumb, leave it alone: setValue() also
  // resets sliderPosition, so a repaint mid-drag snaps the thumb back under
  // the mouse and makes dragging impossible.
  // sliderReleased commits the drag through onVScrollReleased.
  if (_vScrollBar->isSliderDown())
  {
    return;
  }

  // Programmatic updates must not re-enter the scroll handlers
  const QSignalBlocker blocker{_vScrollBar};
  _vScrollBar->setRange(0, maximum);
  _vScrollBar->setPageStep(static_cast<int>(page));
  _vScrollBar->setSingleStep(1);
  _vScrollBar->setValue(position);
}

void ContentView::updateHorizontalScrollBar()
{
  const auto& info{_model.getRenderInfo()};

  // Maximum scroll position matches keyboard behavior: maxSeenLineLength - 1
  const size_t maxScroll{0 < info.maxSeenLineLength ? info.maxSeenLineLength - 1 : 0};

  // Same held-thumb rule as updateVerticalScrollBar()
  if (_hScrollBar->isSliderDown())
  {
    return;
  }

  const QSignalBlocker blocker{_hScrollBar};
  _hScrollBar->setRange(0, static_cast<int>(maxScroll));
  _hScrollBar->setPageStep(static_cast<int>(info.visibleColumns));
  _hScrollBar->setSingleStep(1);
  _hScrollBar->setValue(static_cast<int>(info.horizontalOffset));
}

void ContentView::onVScrollAction(int action)
{
  SPDLOG_TRACE("ContentView: vertical scroll-bar action={}", action);
  switch (action)
  {
  case QAbstractSlider::SliderSingleStepAdd:
    verticalScroll(fview::VScrollAction::LineDown, 1, 0);
    break;

  case QAbstractSlider::SliderSingleStepSub:
    verticalScroll(fview::VScrollAction::LineUp, 1, 0);
    break;

  case QAbstractSlider::SliderPageStepAdd:
    verticalScroll(fview::VScrollAction::PageDown, 0, 0);
    break;

  case QAbstractSlider::SliderPageStepSub:
    verticalScroll(fview::VScrollAction::PageUp, 0, 0);
    break;

  case QAbstractSlider::SliderToMinimum:
    verticalScroll(fview::VScrollAction::Top, 0, 0);
    break;

  case QAbstractSlider::SliderToMaximum:
    verticalScroll(fview::VScrollAction::Bottom, 0, 0);
    break;

  case QAbstractSlider::SliderMove:
    // Intentionally ignored (the SB_THUMBTRACK rule): act only on
    // sliderReleased. Acting here causes visual jump-back.
    break;

  default:
    break;
  }
}

void ContentView::onVScrollReleased()
{
  const uint64_t offset{static_cast<uint64_t>(_vScrollBar->sliderPosition()) * _vScrollScale};
  SPDLOG_INFO("Jump: scroll bar to offset {}", offset);
  verticalScroll(fview::VScrollAction::Position, 0, offset);
}

void ContentView::onHScrollAction(int action)
{
  SPDLOG_TRACE("ContentView: horizontal scroll-bar action={}", action);
  switch (action)
  {
  case QAbstractSlider::SliderSingleStepAdd:
    horizontalScroll(fview::HScrollAction::Right, 1);
    break;

  case QAbstractSlider::SliderSingleStepSub:
    horizontalScroll(fview::HScrollAction::Left, 1);
    break;

  case QAbstractSlider::SliderPageStepAdd:
    horizontalScroll(fview::HScrollAction::PageRight, 0);
    break;

  case QAbstractSlider::SliderPageStepSub:
    horizontalScroll(fview::HScrollAction::PageLeft, 0);
    break;

  case QAbstractSlider::SliderToMinimum:
    horizontalScroll(fview::HScrollAction::Home, 0);
    break;

  case QAbstractSlider::SliderToMaximum:
    horizontalScroll(fview::HScrollAction::End, 0);
    break;

  default:
    break;
  }
}

void ContentView::onHScrollMoved(int position)
{
  horizontalScroll(fview::HScrollAction::ThumbPosition, position);
}

void ContentView::keyPressEvent(QKeyEvent* event)
{
  SPDLOG_TRACE("ContentView: keyPress key=0x{:X} modifiers=0x{:X} repeat={}", event->key(),
               event->modifiers().toInt(), event->isAutoRepeat());
  const bool ctrl{0 != (event->modifiers() & Qt::ControlModifier)};

  switch (event->key())
  {
  case Qt::Key_Up:
    verticalScroll(fview::VScrollAction::LineUp, 1, 0);
    return;

  case Qt::Key_Down:
    verticalScroll(fview::VScrollAction::LineDown, 1, 0);
    return;

  case Qt::Key_PageUp:
    verticalScroll(fview::VScrollAction::PageUp, 0, 0);
    return;

  case Qt::Key_PageDown:
    verticalScroll(fview::VScrollAction::PageDown, 0, 0);
    return;

  case Qt::Key_Home:
    if (ctrl)
    {
      verticalScroll(fview::VScrollAction::Top, 0, 0);
    }
    else
    {
      horizontalScroll(fview::HScrollAction::Home, 0);
    }
    return;

  case Qt::Key_End:
    if (ctrl)
    {
      verticalScroll(fview::VScrollAction::Bottom, 0, 0);
    }
    else
    {
      horizontalScroll(fview::HScrollAction::End, 0);
    }
    return;

  case Qt::Key_Left:
    horizontalScroll(fview::HScrollAction::Left, 1);
    return;

  case Qt::Key_Right:
    horizontalScroll(fview::HScrollAction::Right, 1);
    return;

  case Qt::Key_Escape:
    // Esc peels UI state one layer at a time: first clears a selection; with
    // nothing selected it bubbles up so MainWindow can dismiss the FindBar.
    if (_selection.clearIfAny())
    {
      update();
    }
    else
    {
      emit escapePressed();
    }
    return;

  case Qt::Key_Return:
  case Qt::Key_Enter:
    // Repeat the find from here. An explicit find action hands focus back to
    // this view so navigation keys reach it, which is what leaves the find
    // edit's own Return unable to fire a second time — so Return has to work
    // on this side of the handover too. Shift+Return walks backwards, matching
    // F3 / Shift+F3. The parent ignores both unless the find bar is open.
    emit findAgainRequested(0 != (event->modifiers() & Qt::ShiftModifier));
    return;

  default:
    break;
  }

  QWidget::keyPressEvent(event);
}

void ContentView::wheelEvent(QWheelEvent* event)
{
  SPDLOG_TRACE("ContentView: wheel angleDelta={} modifiers=0x{:X}", event->angleDelta().y(),
               event->modifiers().toInt());
  // Check the modifier BEFORE treating the wheel as scroll (Ctrl+wheel = zoom)
  if (0 != (event->modifiers() & Qt::ControlModifier))
  {
    if (const int steps{event->angleDelta().y() / 120}; steps != 0)
    {
      emit zoomRequested(steps);
    }
    event->accept();
    return;
  }

  const int lines{event->angleDelta().y() / 120 * _wheelScrollLines};
  if (lines != 0)
  {
    verticalScroll(fview::VScrollAction::LineDown, -lines, 0);
  }

  // Horizontal wheel / touchpad swipe (mirrors the Win32 WM_MOUSEHWHEEL path)
  const int chars{event->angleDelta().x() / 120};
  if (chars != 0)
  {
    horizontalScroll(fview::HScrollAction::Right, -chars);
  }

  event->accept();
}
