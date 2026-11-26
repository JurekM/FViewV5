// Portable worker → GUI notification seam.
//
// Background components (DataProvider, SearchWorker, export/print jobs) report
// progress and completion through this interface instead of platform message
// posting. Each platform GUI supplies one adapter: Win32 maps events back to
// the WM_USER_* messages (guiwin32/WinMessageNotifier.h); Qt bridges to a queued
// signal.

#pragma once

#include <cstdint>

namespace fview
{

// One entry per worker-originated notification. Payload ownership: where a
// heap pointer is documented, it transfers to the receiver, which deletes it.
enum class NotifyEvent
{
  FileOpened,       // DataProvider: file open attempt finished (check metadata)
  DataReady,        // DataProvider: formatted blocks available via getData()
  Error,            // DataProvider: error text available via getLastError()
  FindResult,       // SearchWorker: payload = heap FindOutcome* (match set)
  FindNotFound,     // SearchWorker: payload = heap FindOutcome* (no match)
  FindAllResult,    // SearchWorker: payload = heap FindAllOutcome*
  FindProgress,     // SearchWorker: a = bytes done, b = bytes total; first after 1 s, then each 1 s
  StartResolved,    // SearchWorker: payload = heap StartOutcome* (the command line's start)
  ExportProgress,   // ExportJob: a = bytes done, b = bytes to process (the job part's %)
  ExportDone,       // ExportJob: a = 1 success / 0 error-or-cancel
  PrintProgress,    // PrintJob: a = bytes done, b = bytes to process (the job part's %)
  PrintFinalizing,  // PrintJob: a = pagesRendered, all pages rendered
  PrintDone,        // PrintJob: a = 1 success / 0 error-or-abort
};

// Fire-and-forget cross-thread notification with PostMessage semantics:
// thread-safe, non-blocking, no reply channel. If delivery is impossible
// during shutdown, a documented heap payload is tolerated to leak — the same
// contract the Win32 LPARAM heap pointers have always had.
class WorkerNotifier
{
public:
  virtual ~WorkerNotifier() = default;

  virtual void notify(NotifyEvent event, uint64_t first = 0, uint64_t second = 0, void* payload = nullptr) = 0;
};

}  // namespace fview
