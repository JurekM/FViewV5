#include "PrintJob.h"
#include "PageAttributes.h"
#include "Helpers.h"
#include "messages.h"
#include "OutputDiagnostic.h"
#include "FormatterOptionsImpl.h"
#include <ChunkWindowWalk.h>  // common
#include <PrintHeaderText.h>  // common
#include <ProgressThrottle.h>  // common

#include <algorithm>
#include <chrono>
#include <objbase.h>    // STDMETHOD — PRINTDLGEXW block in commdlg.h is guarded by #ifdef STDMETHOD
#include <commdlg.h>
#include <cmath>
#include <spdlog/spdlog.h>
#include <wil/resource.h>

using namespace fview;
using namespace std::chrono;

// ============================================================================
// Constructor / Destructor
// ============================================================================

PrintJob::PrintJob(HDC hdc, const PrintConfiguration& config)
  : _print{hdc, config}
{}

PrintJob::~PrintJob()
{
  abort();
  joinThread();
}

// ============================================================================
// Public interface
// ============================================================================

std::unique_ptr<PrintJob>
PrintJob::showDialogAndStart(HWND hOwner, fview::WorkerNotifier* notifier,
                              const PrintConfiguration& config, HGLOBAL hDevMode)
{
  PRINTPAGERANGE pageRange{.nFromPage = 1, .nToPage = 9999};

  PRINTDLGEXW pdex{};
  pdex.lStructSize    = sizeof(pdex);
  pdex.hwndOwner      = hOwner;
  // Seeded with the session's page attributes, so a page size or orientation chosen in
  // Page Setup is what this dialog opens on. Handing it nullptr is what made Landscape a
  // setting that displayed but never printed. The handle is ours to free either way --
  // the dialog may reallocate it, which is why the frees below use pdex.hDevMode rather
  // than the parameter.
  pdex.hDevMode       = hDevMode;
  // The DEVNAMES has to travel with it or the DEVMODE is dropped -- see PageAttributes.h.
  // Built here rather than passed in because it names the printer, not the page: there is
  // nothing session-specific in it to preserve.
  pdex.hDevNames      = createSeededDevNames();
  pdex.Flags          = PD_RETURNDC | PD_USEDEVMODECOPIESANDCOLLATE;
  pdex.nStartPage     = START_PAGE_GENERAL;
  pdex.nPageRanges    = 1;
  pdex.nMaxPageRanges = 1;
  pdex.lpPageRanges   = &pageRange;
  pdex.nMinPage       = 1;
  pdex.nMaxPage       = 0xFFFF;
  pdex.nCopies        = 1;

  const HRESULT hr{PrintDlgExW(&pdex)};
  if (FAILED(hr) || pdex.dwResultAction != PD_RESULT_PRINT || !pdex.hDC)
  {
    SPDLOG_DEBUG("PrintJob: PrintDlgExW returned hr=0x{:08X} action={}",
                 static_cast<unsigned>(hr), pdex.dwResultAction);
    if (pdex.hDC)
    {
      DeleteDC(pdex.hDC);
    }
    GlobalFree(pdex.hDevMode);
    GlobalFree(pdex.hDevNames);
    return nullptr;
  }

  auto job{std::make_unique<PrintJob>(pdex.hDC, config)};

  job->_notifier = notifier;
  job->_copies     = static_cast<WORD>(pdex.nCopies);

  // What the dialog returned, before any of it is interpreted: a page range that prints
  // the whole file has to be told apart from a range the dialog never reported.
  SPDLOG_INFO("Print dialog: flags=0x{:08X} (pagenums={}, selection={}, currentpage={}) "
              "ranges={} first={}-{} copies={}",
              pdex.Flags, (pdex.Flags & PD_PAGENUMS) != 0, (pdex.Flags & PD_SELECTION) != 0,
              (pdex.Flags & PD_CURRENTPAGE) != 0, pdex.nPageRanges,
              0 < pdex.nPageRanges ? pdex.lpPageRanges[0].nFromPage : 0,
              0 < pdex.nPageRanges ? pdex.lpPageRanges[0].nToPage : 0, pdex.nCopies);

  // A single page ("1", "2") comes back as PD_CURRENTPAGE, not PD_PAGENUMS, with the range
  // filled in ("1" gives currentpage=true first=1-1, on Windows 11). Reading only
  // PD_PAGENUMS would print the whole file for any one-page range.
  // NOLINTNEXTLINE(hicpp-signed-bitwise): the API declares its flags as signed constants
  if ((pdex.Flags & (PD_PAGENUMS | PD_CURRENTPAGE)) != 0 && 0 < pdex.nPageRanges)
  {
    job->_fromPage = pdex.lpPageRanges[0].nFromPage;
    job->_toPage   = pdex.lpPageRanges[0].nToPage;
  }
  else
  {
    job->_fromPage = 0;
    job->_toPage   = 0;
  }

  GlobalFree(pdex.hDevMode);
  GlobalFree(pdex.hDevNames);

  job->start();

  return job;
}

void PrintJob::abort()
{
  requestStop();
}

size_t PrintJob::getPagesRendered() const
{
  return _pagesRendered;
}

void PrintJob::start()
{
  startThread([this]{ workerThread(); });
}

// ============================================================================
// Worker thread
// ============================================================================

void PrintJob::workerThread()
{
  SPDLOG_DEBUG("PrintJob: workerThread start");
  auto done{[this](bool success) { postDone(_notifier, NotifyEvent::PrintDone, success); }};

  if (!_print.hdc)
  {
    _error = "No printer DC — call showPrintDialog() before start()";
    SPDLOG_ERROR("PrintJob: {}", _error);
    done(false);
    return;
  }

  // The same refusal Linux makes. Without it, linesPerPage 0 ended a page after every
  // line, and charsPerLine 0 became a one-character wrap width below: either way an
  // effectively unbounded print from a font or driver reporting a zero metric.
  if (!_print.layout.hasRoomForText())
  {
    _error = "No room for any text on the page";
    SPDLOG_ERROR("PrintJob: {} (lines={} chars={})", _error,
                 _print.layout.linesPerPage, _print.layout.charsPerLine);
    done(false);
    return;
  }

  // Build options: inject wrap width from page geometry
  FormatterOptions options{_print.config.formatterOptions};

  // We add AUTOWIDTH to options regardless of AUTOWRAP setting.
  // The formatter will ignore it if AUTOWRAP is false.
  options[fview::optionNames::AUTOWIDTH] = std::to_string(_print.layout.charsPerLine);

  // Step 2: optional pass 1 — total page count (only for small files)
  int totalPages{0};
  // The job part's percentage is bytes, so it is known whether or not pages are counted. A
  // page range ends the walk early, below 100%, and the part simply empties.
  uint64_t bytesToDo{0};
  uint64_t bytesDone{0};
  {
    const std::string& path{_print.config.inputPath};
    const std::string resolvedType{(_print.config.inputType != "auto")
      ? _print.config.inputType
      : (path.rfind("http://", 0) == 0 || path.rfind("https://", 0) == 0) ? "http" : "file"};
    const auto fileInfo{Manager::getFileInfo(path, resolvedType)};
    const uint64_t bytesRemaining{fileInfo.exists && _print.config.startOffset < fileInfo.fileSize
                                  ? fileInfo.fileSize - _print.config.startOffset : 0};
    bytesToDo = bytesRemaining;
    constexpr uint64_t SMALL_FILE_THRESHOLD{50ULL * 1024 * 1024};  // 50 MB
    SPDLOG_DEBUG("PrintJob: file size={}, start offset={}, bytes remaining={}, small file threshold={}",
                 fileInfo.fileSize, _print.config.startOffset, bytesRemaining, SMALL_FILE_THRESHOLD);

    // Only a page that shows {pages} needs the count, and counting walks the whole file
    // before the first page prints: printing page 3 read 373 chunks to count, 2 to print.
    const bool countNeeded{fview::needsPageCount(_print.config.page.header,
                                                 _print.config.page.footer)};
    if (!countNeeded)
    {
      SPDLOG_DEBUG("PrintJob: no page shows {pages}; not counting");
    }
    if (countNeeded && fileInfo.exists && bytesRemaining < SMALL_FILE_THRESHOLD)
    {
      // Walk one chunk-window at a time rather than draining with prefetch on: that
      // shape re-emits the trailing incomplete line at every chunk boundary (the
      // duplicate LineCache normally removes, but there is no LineCache here, so the
      // raw count gains one line per boundary crossed) and, with prefetch, holds the
      // whole file's blocks in memory at once just to count and discard them.
      Manager countManager;
      const auto info{countManager.start(_print.config.inputPath, _print.config.inputType,
                                         _print.config.formatterName, options,
                                         _print.config.startOffset, 0, 0)};
      if (info.exists)
      {
        size_t lineCount{0};
        const WalkEnd ended{walkChunkWindows(
          countManager, _print.config.startOffset,
          std::function<bool()>{[this] { return _cancelRequested.load(); }},
          [&lineCount](const FormattedLine&) { ++lineCount; })};

        // Cancelled mid-count: unknown, {pages} prints "?" rather than an undercount. A
        // read error does not stop the count: its error line is printed, so it is counted.
        if (ended == WalkEnd::Completed)
        {
          const int lpp{_print.layout.linesPerPage};
          if (0 < lpp)
          {
            totalPages = static_cast<int>((lineCount + lpp - 1) / lpp);
          }
        }
      }
    }

    if (0 < _print.config.pagesToPrint &&
        static_cast<int>(_print.config.pagesToPrint) < totalPages)
    {
      totalPages = static_cast<int>(_print.config.pagesToPrint);
    }
  }

  // Step 3: render pass -- the same chunk-window walk as the count, so the two agree line
  // for line, memory stays one chunk, and a read error is printed and walked past rather
  // than ending the job.
  _manager.enablePrefetch(false);
  const auto fileInfo{_manager.start(_print.config.inputPath, _print.config.inputType,
                                     _print.config.formatterName, options,
                                     _print.config.startOffset, 0, 0)};

  if (!fileInfo.exists)
  {
    _error = fileInfo.errorMessage;
    SPDLOG_ERROR("PrintJob: failed to open input {}: {}", _print.config.inputPath, _error);
    done(false);
    return;
  }

  // Set up GDI document
  DOCINFOW docInfo{};
  docInfo.cbSize      = sizeof(docInfo);
  const std::wstring wPath{fview::m2w(_print.config.inputPath)};
  docInfo.lpszDocName = wPath.c_str();

  if (StartDocW(_print.hdc.get(), &docInfo) <= 0)
  {
    _error = "StartDoc failed";
    SPDLOG_ERROR("PrintJob: {}", _error);
    done(false);
    return;
  }

  fview::ProgressThrottle progressThrottle{_print.config.progressIntervalMs};
  OutputDiagnostic diag;
  int  pageNum{0};
  int  lineOnPage{0};
  bool pageOpen{false};
  bool aborted{false};

  const int lpp{_print.layout.linesPerPage};

  auto inRange{[&]() -> bool
    {
      return _fromPage == 0 ||
             (_fromPage <= static_cast<DWORD>(pageNum) &&
              static_cast<DWORD>(pageNum) <= _toPage);
    }};

  auto beginPage{[&]()
    {
      pageNum++;

      if (!inRange())
      {
        return;
      }

      StartPage(_print.hdc.get());

      // StartPage() resets DC attributes to their defaults, including the viewport origin,
      // so this is reapplied every page rather than once at construction. It puts (0,0) at
      // the print area's top-left, which is the space fview::PageLayout is expressed in —
      // the GDI counterpart of the Qt engine's translate(paintRect.topLeft()).
      // See PrintElements::originXPx.
      SetViewportOrgEx(_print.hdc.get(), _print.originXPx, _print.originYPx, nullptr);

      // Clip to the body band so long lines don't bleed into the margins or the footer.
      IntersectClipRect(_print.hdc.get(), 0, 0,
                        _print.metrics.printWidthPx,
                        _print.layout.bodyBottomPx);

      _print.paintHeader(_print.hdc.get(), pageNum, totalPages);
      _print.paintTitles(_print.hdc.get());
      pageOpen = true;
    }};

  auto endPage{[&]()
    {
      if (pageOpen)
      {
        _print.paintFooter(_print.hdc.get(), pageNum, totalPages);
        // Last, so a body line that reaches the margin cannot paint over it.
        _print.paintPrintAreaBox(_print.hdc.get());
        EndPage(_print.hdc.get());
        ++_pagesRendered;

        if (_notifier && progressThrottle.shouldFire(steady_clock::now()))
        {
          _notifier->notify(NotifyEvent::PrintProgress, (std::min)(bytesDone, bytesToDo), bytesToDo);
        }

        pageOpen = false;
      }
      lineOnPage = 0;
    }};

  bool finished{false};
  (void)walkChunkWindows(
    _manager, _print.config.startOffset,
    std::function<bool()>{[this, &finished] { return _cancelRequested.load() || finished; }},
    [&](const FormattedLine& line)
    {
      bytesDone = line.information.nextOffset() - _print.config.startOffset;
      if (!diag.checkLine(line.information, "print"))
      {
        return;
      }

      if (lineOnPage == 0)
      {
        beginPage();
      }

      if (pageOpen)
      {
        const std::wstring text{fview::m2w(line.text)};
        const FormattedLineWide wide{.information = line.information, .text = text};
        _print.paintBodyLine(_print.hdc.get(), wide, lineOnPage,
                             _print.config.bookmarks.isBookmarked(
                               line.information.fileOffset, line.information.nextOffset()));
        // Printed like any other line, in the error style, and the walk carries on. Only
        // errors on pages that were asked for count.
        if (line.information.isErrorMessage)
        {
          _readErrors.add(line.information.range());
        }
      }

      if (lpp <= ++lineOnPage)
      {
        endPage();
        if (0 < _print.config.pagesToPrint && _print.config.pagesToPrint <= _pagesRendered)
        {
          finished = true;
        }
        // Page range is exhausted: nothing after this page will ever be painted, so stop
        // walking the file rather than formatting it to the end only to discard every
        // remaining line. Linux's QtPrintJob does the same.
        if (0 != _fromPage && _toPage <= static_cast<DWORD>(pageNum))
        {
          finished = true;
        }
      }
    });

  // Close any partial last page
  if (0 < lineOnPage)
  {
    endPage();
  }

  diag.summarize("print");

  if (_cancelRequested)
  {
    AbortDoc(_print.hdc.get());
    aborted = true;
    SPDLOG_INFO("PrintJob: aborted after {} pages", _pagesRendered);
  }
  else
  {
    SPDLOG_DEBUG("PrintJob: finishing {} pages", _pagesRendered);
    if (_notifier)
    {
      _notifier->notify(NotifyEvent::PrintFinalizing, _pagesRendered);
    }
    EndDoc(_print.hdc.get());
    if (_readErrors.any())
    {
      SPDLOG_WARN("PrintJob: completed {} pages with {} read errors ({} bytes), first at [{}, {})",
                  _pagesRendered, _readErrors.count, _readErrors.bytes, _readErrors.first.start,
                  _readErrors.first.next);
    }
    else
    {
      SPDLOG_INFO("PrintJob: completed {} pages", _pagesRendered);
    }
  }

  done(!aborted);
}
