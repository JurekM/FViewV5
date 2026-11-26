#include "QtPrintJob.h"

#include <chrono>
#include <functional>

#include <QDate>
#include <QLocale>
#include <QPainter>
#include <QPrintDialog>

#include <algorithm>
#include <QTime>
#include <QWidget>

#include <ChunkWindowWalk.h>
#include <FormatterOptionsImpl.h>
#include <ProgressThrottle.h>
#include <spdlog/spdlog.h>

#include "QtPrintEngine.h"

using namespace std::chrono;
using fview::walkChunkWindows;

namespace
{
/// Above this, counting pages costs more than the "of N" is worth; Windows uses the
/// same threshold. Below it we count, so {pages} resolves instead of printing "?".
constexpr uint64_t COUNT_PAGES_BELOW_BYTES{50ULL * 1024 * 1024};

}  // namespace

QtPrintJob::QtPrintJob(std::unique_ptr<QPrinter> printer, const QtPrintConfig& config)
  : _printer{std::move(printer)}
  , _config{config}
{}

QtPrintJob::~QtPrintJob()
{
  abort();
  joinThread();
}

void QtPrintJob::abort()
{
  requestStop();
}

std::unique_ptr<QtPrintJob> QtPrintJob::showDialogAndStart(QWidget* parent,
                                                           QPageLayout& sessionLayout,
                                                           QPrinter::PaperSource& sessionPaperSource,
                                                           const QtPrintConfig& config)
{
  auto printer{std::make_unique<QPrinter>(QPrinter::HighResolution)};
  if (!printer->setPageLayout(sessionLayout))
  {
    SPDLOG_WARN("QtPrintJob: printer rejected the session page layout; using its default");
  }
  printer->setPaperSource(sessionPaperSource);

  QPrintDialog dialog{printer.get(), parent};
  dialog.setOption(QAbstractPrintDialog::PrintPageRange, true);
  if (dialog.exec() != QDialog::Accepted)
  {
    SPDLOG_DEBUG("QtPrintJob: print dialog cancelled");
    return nullptr;
  }

  // What the dialog returned, before any of it is interpreted -- as guiwin32's PrintJob
  // logs PrintDlgExW's result: a range that prints the whole file has to be told apart
  // from a range the dialog never reported. The printer and output file say whether this
  // went to paper or to a PDF.
  auto rangeName = [](QAbstractPrintDialog::PrintRange range)
  {
    switch (range)
    {
    case QAbstractPrintDialog::AllPages:    return "all";
    case QAbstractPrintDialog::Selection:   return "selection";
    case QAbstractPrintDialog::PageRange:   return "pages";
    case QAbstractPrintDialog::CurrentPage: return "current";
    }
    return "?";
  };
  SPDLOG_INFO("Print dialog: printer='{}' output='{}' range={} pages={}-{} copies={} "
              "page={} {}",
              printer->printerName().toStdString(), printer->outputFileName().toStdString(),
              rangeName(dialog.printRange()), dialog.fromPage(), dialog.toPage(),
              printer->copyCount(), printer->pageLayout().pageSize().key().toStdString(),
              printer->pageLayout().orientation() == QPageLayout::Landscape ? "landscape"
                                                                            : "portrait");

  // Carry the user's choices back into the session so the next job starts where this
  // one left off.
  sessionLayout = printer->pageLayout();
  sessionPaperSource = printer->paperSource();

  std::unique_ptr<QtPrintJob> job{new QtPrintJob{std::move(printer), config}};
  job->_fromPage = dialog.fromPage();
  job->_toPage   = dialog.toPage();

  // QFont / QFontMetrics construction must happen on the GUI thread (see
  // QtPrintEngine's class doc comment) — build it here, from the printer's FINAL
  // configuration (the dialog can change page size/orientation, which changes every
  // metric), and hand the already-built engine to the worker. The worker only paints
  // with it.
  job->_engine = std::make_unique<QtPrintEngine>(*job->_printer, config.page, config.appearance,
                                                 config.titles);

  // *autowrap / *autowidth are ephemeral (never persisted) and depend on charsPerLine,
  // which only exists once the engine above has resolved the dialog-accepted printer's
  // metrics — that's why this injection happens here and not in MainWindow, which only
  // knows the on/off flag (carried through config.autowrap; see QtPrintJob.h).
  using namespace fview::optionNames;
  job->_config.formatterOptions[AUTOWRAP] = config.autowrap ? "true" : "false";
  job->_config.formatterOptions[AUTOWIDTH] =
    std::to_string(job->_engine->layout().charsPerLine);

  job->start();
  return job;
}

void QtPrintJob::start()
{
  startThread([this] { workerThread(); });
}

int QtPrintJob::countTotalPages(int linesPerPage) const
{
  if (linesPerPage <= 0)
  {
    return 0;
  }

  // Only a page that shows {pages} needs the count, and counting walks the whole file
  // before the first page prints: printing page 3 read 373 chunks to count, 2 to print.
  if (!fview::needsPageCount(_config.page.header, _config.page.footer))
  {
    SPDLOG_DEBUG("QtPrintJob: no page shows {pages}; not counting");
    return 0;
  }

  const auto info{fview::Manager::getFileInfo(_config.inputPath, _config.inputType)};
  SPDLOG_DEBUG("QtPrintJob: file size={}, start offset={}, small file threshold={}",
               info.fileSize, _config.startOffset, COUNT_PAGES_BELOW_BYTES);
  if (!info.exists || info.fileSize <= _config.startOffset)
  {
    return 0;
  }
  if (COUNT_PAGES_BELOW_BYTES <= info.fileSize - _config.startOffset)
  {
    return 0;  // unknown; {pages} prints "?"
  }

  // Walk one chunk-window at a time. Prefetch would make a single getNext() return
  // every block of the file at once, exhausting memory on a large file.
  fview::Manager counter;
  counter.enablePrefetch(false);
  if (!counter.start(_config.inputPath, _config.inputType, _config.formatterName,
                     _config.formatterOptions, _config.startOffset, 0, 0).exists)
  {
    return 0;
  }

  size_t lines{0};
  const fview::WalkEnd ended{walkChunkWindows(
    counter, _config.startOffset,
    [this] { return _cancelRequested.load(); },
    [&lines](const fview::FormattedLine&) { ++lines; })};

  if (ended != fview::WalkEnd::Completed)
  {
    // Cancelled mid-count: unknown, {pages} prints "?" rather than an undercount. A read
    // error does not stop the count: its error line is printed, so it is counted.
    return 0;
  }

  return static_cast<int>((lines + static_cast<size_t>(linesPerPage) - 1)
                          / static_cast<size_t>(linesPerPage));
}

void QtPrintJob::workerThread()
{
  auto finish = [this](bool success)
  {
    postDone(_config.notifier, fview::NotifyEvent::PrintDone, success);
  };

  if (!_engine)
  {
    SPDLOG_ERROR("QtPrintJob: engine not constructed (must be built on the GUI thread)");
    finish(false);
    return;
  }

  const QtPrintEngine& engine{*_engine};
  const int linesPerPage{engine.layout().linesPerPage};
  // Both axes, not only lines: charsPerLine 0 has already been injected as *autowidth,
  // which a formatter floors to one character per line -- an effectively unbounded print.
  if (!engine.layout().hasRoomForText())
  {
    SPDLOG_ERROR("QtPrintJob: no room for any text on the page (lines={} chars={})",
                 linesPerPage, engine.layout().charsPerLine);
    finish(false);
    return;
  }

  const int totalPages{countTotalPages(linesPerPage)};

  const fview::FileInfo started{_manager.start(_config.inputPath, _config.inputType,
                                               _config.formatterName, _config.formatterOptions,
                                               _config.startOffset, 0, 0)};
  // The job part's percentage is bytes, so it is known whether or not pages are counted. A
  // page range ends the walk early, below 100%, and the part simply empties.
  const uint64_t bytesToDo{_config.startOffset < started.fileSize
                             ? started.fileSize - _config.startOffset : 0};
  uint64_t bytesDone{0};
  if (!started.exists)
  {
    SPDLOG_ERROR("QtPrintJob: cannot open {}", _config.inputPath);
    finish(false);
    return;
  }

  QPainter painter;
  if (!painter.begin(_printer.get()))
  {
    SPDLOG_ERROR("QtPrintJob: QPainter::begin failed");
    finish(false);
    return;
  }

  fview::PlaceholderValues values{};
  values.filePath = _config.inputPath;
  if (const size_t slash{_config.inputPath.find_last_of('/')};
      slash != std::string::npos)
  {
    values.fileName  = _config.inputPath.substr(slash + 1);
    values.directory = _config.inputPath.substr(0, slash);
  }
  else
  {
    values.fileName = _config.inputPath;
  }
  values.totalPages = totalPages;

  // Captured once, not per page: every page of one job shows the same timestamp.
  values.date = QLocale::system().toString(QDate::currentDate(), QLocale::ShortFormat).toStdString();
  values.time = QLocale::system().toString(QTime::currentTime(), QLocale::ShortFormat).toStdString();

  fview::ProgressThrottle throttle{_config.progressIntervalMs};
  int pageNum{0};
  int lineOnPage{0};
  bool hasPaintedAPage{false};
  bool pageInRange{false};
  bool stopForPageRange{false};

  auto inRange = [this](int page) { return 0 == _fromPage || (_fromPage <= page && page <= _toPage); };

  auto beginPage = [&]()
  {
    ++pageNum;
    pageInRange = inRange(pageNum);
    if (!pageInRange)
    {
      return;
    }

    // newPage() before every painted page except the first. A skipped page must not
    // emit one either, or the job gains a leading blank.
    if (hasPaintedAPage)
    {
      _printer->newPage();
    }
    hasPaintedAPage = true;

    values.page = pageNum;
    painter.setClipping(false);
    engine.paintHeader(painter, values);
    engine.paintTitles(painter);
    painter.setClipRect(0, engine.layout().bodyTopPx,
                        engine.metrics().printWidthPx,
                        engine.layout().bodyBottomPx - engine.layout().bodyTopPx);
  };

  auto endPage = [&]()
  {
    if (!pageInRange)
    {
      return;
    }
    painter.setClipping(false);
    engine.paintFooter(painter, values);
    engine.paintPrintAreaBox(painter);
    ++_pagesRendered;
    if (_config.notifier && throttle.shouldFire(steady_clock::now()))
    {
      _config.notifier->notify(fview::NotifyEvent::PrintProgress, std::min(bytesDone, bytesToDo),
                               bytesToDo);
    }
  };

  // The first page opens lazily, from inside onLine below, the moment the first body
  // line is about to be drawn — not eagerly here. An empty file (or a start offset at
  // EOF) then never calls beginPage() at all, so it prints nothing: no header, footer
  // or outline sheet for zero lines of body content, matching Windows' equivalent.
  auto onLine = [&](const fview::FormattedLine& line)
  {
    bytesDone = line.information.nextOffset() - _config.startOffset;
    if (0 == pageNum || linesPerPage <= lineOnPage)
    {
      if (0 != pageNum)
      {
        endPage();
      }
      lineOnPage = 0;
      beginPage();

      // Page range is exhausted: nothing after this page will ever be painted, so
      // stop walking the file entirely rather than formatting it to the end just to
      // discard every remaining line (the same waste the chunk-window fix above
      // removes from the common no-range case).
      if (0 != _fromPage && _toPage < pageNum)
      {
        stopForPageRange = true;
        return;
      }
    }

    if (pageInRange)
    {
      const bool isBookmarked{_config.bookmarks.isBookmarked(
        line.information.fileOffset, line.information.nextOffset())};
      engine.paintBodyLine(painter, line, lineOnPage, isBookmarked);
      // Printed like any other line, in the error style, and the walk carries on. Only
      // errors on pages that were asked for count.
      if (line.information.isErrorMessage)
      {
        _readErrors.add(line.information.range());
      }
    }
    ++lineOnPage;
  };

  // Stopped only by cancel or the page range, both of which the code below reads for
  // itself. A read error does not stop it: its error line is on the page and in
  // _readErrors, and the walk carries on to the end of the file.
  (void)walkChunkWindows(
    _manager, _config.startOffset,
    [this, &stopForPageRange] { return _cancelRequested.load() || stopForPageRange; },
    onLine);
  endPage();

  if (_cancelRequested)
  {
    _printer->abort();
    painter.end();
    SPDLOG_INFO("QtPrintJob: aborted after {} pages", _pagesRendered);
    finish(false);
    return;
  }

  // Nothing to print — an empty file, a start offset at EOF, or a page range that
  // selected nothing. Abort so no sheet is committed: QPainter::begin() implicitly
  // opens the first page on the print engine, so ending the painter here would emit
  // one blank page even though beginPage() was never called. This is deliberately
  // NOT the cancellation path above: the job did exactly what was asked and there was
  // simply nothing to put on paper, so it reports success.
  if (0 == _pagesRendered)
  {
    _printer->abort();
    painter.end();
    SPDLOG_INFO("QtPrintJob: nothing to print, no page emitted");
    finish(true);
    return;
  }

  if (_config.notifier)
  {
    _config.notifier->notify(fview::NotifyEvent::PrintFinalizing, _pagesRendered);
  }
  SPDLOG_DEBUG("QtPrintJob: finishing {} pages", _pagesRendered);
  painter.end();
  if (_readErrors.any())
  {
    SPDLOG_WARN("QtPrintJob: completed {} pages with {} read errors ({} bytes), first at [{}, {})",
                _pagesRendered, _readErrors.count, _readErrors.bytes, _readErrors.first.start,
                _readErrors.first.next);
  }
  else
  {
    SPDLOG_INFO("QtPrintJob: completed {} pages", _pagesRendered);
  }
  finish(true);
}
