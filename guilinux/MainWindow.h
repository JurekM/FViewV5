// MainWindow.h
// Thin QMainWindow shell: menus, status bar, and a central ContentView.
// The Qt counterpart of guiwin32/MainWindow.

#pragma once

#include <array>

#include <StatusBarText.h>  // common: the status bar's parts and what they say
#include <ExportRange.h>    // common: the command line's start

#include <array>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include <QMainWindow>
#include <QPageLayout>
#include <QPrinter>

#include <ExportJob.h>    // fview::ExportJob — common/ since B6
#include <RecentFiles.h>  // fview::MAX_SAVED_RECENT_FILES
#include <Settings.h>

#include "QtNotifier.h"
#include "QtPrintJob.h"

class ContentView;
class FindBar;
class QAction;
class QLabel;
class QTimer;

class MainWindow : public QMainWindow
{
  Q_OBJECT

public:
  explicit MainWindow(fview::Settings settings, QWidget* parent = nullptr);

  /// Open a file, optionally forcing a formatter (command-line -f flag).
  void openFile(const QString& filePath, const std::string& formatterName = {});

  /// Open the next file at the command line's start. With
  /// --find the Find bar shows the query, so F3 carries on from the match.
  void setStartRequest(const fview::ExportRange& range);

  /// The message part's text; it stays until the next message replaces it.
  void setStatusMessage(const QString& message);

  /// A note shown in the status line once the next open succeeds -- what the command line
  /// got wrong, which the open would otherwise replace at once. Windows' _openNote.
  void setOpenNote(const QString& note)
  {
    _openNote = note;
  }

protected:
  void resizeEvent(QResizeEvent* event) override;
  bool event(QEvent* event) override;
  /// Exit with a job running asks first.
  void closeEvent(QCloseEvent* event) override;

private slots:
  void onFileOpen();
  void onFileClose();
  void onFileExport();
  void onFilePrint();
  void onFileStop();
  void onFilePageSetup();
  /// GUI-thread dispatch for background-job events (queued; see QtNotifier)
  void onJobNotified(int event, quint64 first, quint64 second, void* payload);
  void onGoto();
  void onAutowrapToggled(bool enabled);
  void onZoomSteps(int steps);
  void onFindOpen();
  void onFindClose();
  void onFindNext();
  void onFindPrev();
  void onFindMarkAll();
  void onFindStop();
  void onFindEscape();
  void onSearchStarted();
  void onContentFileOpened();
  void onContentError();
  void onContentStatusChanged();
  void onRefresh();
  void onHelpOpenLog();
  void onHelpAbout();
  void onToolsSettings();

private:
  void createMenus();
  void createStatusBar();
  void updateStatusBar();

  /// Promote a path in Settings::recentFiles, persist, and relabel the menu
  void rememberRecentFile(const QString& filePath);
  /// Open the Nth recent file, dropping the entry if the path has gone
  void onRecentFile(size_t index);
  void updateRecentFilesMenu();
  void persistSettings();

  /// Build the session page layout on first use. Deferred out of the constructor:
  /// constructing a QPrinter initialises the print subsystem, which can block for
  /// seconds against an unreachable CUPS queue, and a run that never prints must
  /// not pay that.
  void ensureSessionPageLayout();

  /// @brief Adopt the current selection as the titles, one per selected line.
  /// @details Capturing rather than authoring: the text a user wants as a title is almost
  ///          always already in the file being read, which is why there is no editor.
  void onViewCaptureTitles();
  void onViewClearTitles();
  /// Push the current titles into the view and enable or disable Clear Titles.
  void applyTitles();

  /// Apply formatter + persisted options + ephemeral autowrap keys to the
  /// content view (port of guiwin32/MainWindow applyFormatterOptions).
  void applyFormatterOptions(const std::string& formatterName, bool doRefresh);
  void switchFormatter(const std::string& formatterName);
  void applyAutowrapState();
  void refreshFormattedData();

  /// setText only when changed — safe to call from a paint-driven signal
  static void setLabelText(QLabel* label, const QString& text);

  fview::Settings _settings{};
  ContentView* _contentView{nullptr};
  FindBar* _findBar{nullptr};
  std::string _currentFormatterName{};
  bool _autowrapEnabled{false};
  // The *autowidth the formatter was last given. A resize reformats only when the
  // width in columns changes -- a height-only drag, or one inside a column, reformatted
  // and refetched the whole view for nothing.
  /// Opens what openFile() deferred, if anything is waiting.
  void openPending();
  /// Opens now, at whatever width the window has.
  void openNow(const QString& filePath);

  size_t _appliedAutowidth{0};
  /// A file whose open waits for the window to be measured; see openFile().
  std::optional<QString> _pendingOpen{};
  QTimer* _resizeDebounce{nullptr};
  QAction* _autowrapAction{nullptr};
  QAction* _gutterAction{nullptr};
  QAction* _clearTitlesAction{nullptr};
  QAction* _showTitlesAction{nullptr};

  /// Nine, matching Win32's ID_MRU_BASE..ID_MRU_LIMIT span and its Alt+1-9
  /// accelerators. The stored list is longer — fview::MAX_SAVED_RECENT_FILES.
  static constexpr size_t MRU_MENU_ENTRIES{9};
  std::array<QAction*, MRU_MENU_ENTRIES> _recentFileActions{};
  QAction* _noRecentFilesAction{nullptr};

  /// Declared before _exportJob so it outlives it: members destruct in reverse,
  /// and ~ExportJob cancels and joins a worker thread that may still notify.
  QtNotifier _jobNotifier{};
  std::unique_ptr<fview::ExportJob> _exportJob{};

  /// Page choices for this process: seeded (in the constructor body, from a real
  /// QPrinter's pageLayout() — see the .cpp — so it carries the device's actual
  /// default page size and, critically, real minimumMargins for setMargins() to
  /// clamp against) from PrintSettings.margins, updated by Page Setup and the print
  /// dialog. Size/orientation persist in the settings; paper source is remembered
  /// alongside it below, same lifetime rule.
  QPageLayout _sessionPageLayout{};
  bool _pageLayoutSeeded{false};
  QPrinter::PaperSource _sessionPaperSource{QPrinter::Auto};
  std::unique_ptr<QtPrintJob> _printJob{};

  /// One label per fview::StatusPart, in its order: what each says is shared with Windows.
  std::array<QLabel*, fview::STATUS_PART_COUNT> _statusParts{};
  QString _openNote{};

  // The one background job: a print or an export, never
  // both. The job objects outlive their run (see onJobNotified()), so these say what runs.
  [[nodiscard]] bool isJobRunning() const;
  void startedJob(fview::JobKind kind, const std::string& path);
  void finishedJob();
  void updateJobActions();
  std::optional<fview::JobKind> _jobKind{};
  std::string _jobPath{};
  std::string _jobProgress{};  ///< the status bar's job part: "Print: 42%"
  QAction* _printAction{nullptr};
  QAction* _exportAction{nullptr};
  QAction* _stopAction{nullptr};
};
