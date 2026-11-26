// QtPrintJob.h
// Background print worker — the Qt counterpart of guiwin32/jobs/PrintJob.
// Owns its own Manager and QPrinter. showDialogAndStart() must run on the GUI thread.

#pragma once

#include <memory>
#include <string>
#include <vector>

#include <QPageLayout>
#include <QPrinter>

#include <BackgroundJob.h>
#include <Bookmarks.h>
#include <Formatter.h>
#include <Manager.h>
#include <ReadErrorTally.h>
#include <Settings.h>
#include <WorkerNotifier.h>

#include "QtPrintEngine.h"

class QWidget;

/// Everything the worker needs, so it never touches GUI-thread state.
struct QtPrintConfig
{
  /// How the sheet is arranged, and how it is inked. Two members, two questions -- see
  /// common/Settings.h.
  fview::SheetLayout page{};
  fview::style::Appearance::Page appearance{};
  std::vector<fview::Title> titles{};
  std::string inputPath{};
  std::string inputType{"auto"};
  std::string formatterName{"text"};
  fview::FormatterOptions formatterOptions{};
  uint64_t startOffset{0};
  int progressIntervalMs{500};
  fview::Bookmarks bookmarks{};
  fview::WorkerNotifier* notifier{nullptr};
  /// Whether the view has autowrap on. Only the flag travels through config —
  /// the *autowidth column count depends on the printer's charsPerLine, which
  /// isn't known until showDialogAndStart() has built the engine from the
  /// dialog-accepted printer, so that translation happens there, not in the
  /// caller that builds this struct.
  bool autowrap{false};
};

class QtPrintJob : public fview::BackgroundJob
{
public:
  ~QtPrintJob() override;

  QtPrintJob(const QtPrintJob&) = delete;
  QtPrintJob& operator=(const QtPrintJob&) = delete;

  /// @brief Show QPrintDialog and start printing if the user accepts. GUI thread only.
  /// @param sessionLayout in/out — seeded from and updated with the user's page choices
  /// @param sessionPaperSource in/out — seeded from and updated with the user's paper
  ///        source choice, same lifetime rule as sessionLayout
  /// @returns the running job, or nullptr if the user cancelled
  [[nodiscard]] static std::unique_ptr<QtPrintJob>
  showDialogAndStart(QWidget* parent, QPageLayout& sessionLayout,
                     QPrinter::PaperSource& sessionPaperSource,
                     const QtPrintConfig& config);

  void abort();

  [[nodiscard]] size_t getPagesRendered() const { return _pagesRendered; }

  /// @brief The read errors on the pages printed. Valid after the PrintDone notification;
  /// a job that met any still completes, with an error line on the page for each.
  [[nodiscard]] const fview::ReadErrorTally& readErrors() const { return _readErrors; }

private:
  QtPrintJob(std::unique_ptr<QPrinter> printer, const QtPrintConfig& config);

  void start();
  void workerThread();
  [[nodiscard]] int countTotalPages(int linesPerPage) const;

  std::unique_ptr<QPrinter> _printer{};
  std::unique_ptr<QtPrintEngine> _engine{};
  QtPrintConfig _config{};
  fview::Manager _manager{};
  int _fromPage{0};   ///< 1-based; 0 = all pages
  int _toPage{0};
  size_t _pagesRendered{0};
  fview::ReadErrorTally _readErrors{};
};
