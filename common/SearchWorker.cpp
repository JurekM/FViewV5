// SearchWorker.cpp
// Background thread wrapper for SearchEngine — posts NotifyEvent::FindResult or
// NotifyEvent::FindNotFound through the WorkerNotifier when the search completes.

#include "SearchWorker.h"
#include <chrono>

#include "FormatterOptionsImpl.h"  // removeRuntimeOptions
#include "ProgressThrottle.h"
#include <spdlog/spdlog.h>

namespace fview
{

void SearchWorker::findNext(WorkerNotifier& notify,
                            const std::string& filePath,
                            const std::string& formatterName,
                            const fview::FormatterOptions& options,
                            uint64_t fromFileOffset,
                            const std::string& query,
                            bool caseSensitive)
{
  cancel();
  _cancelRequested = false;
  _future = std::async(std::launch::async,
                       &SearchWorker::run,
                       this,
                       true,
                       &notify,
                       filePath,
                       formatterName,
                       options,
                       fromFileOffset,
                       query,
                       caseSensitive);
}

void SearchWorker::findPrev(WorkerNotifier& notify,
                            const std::string& filePath,
                            const std::string& formatterName,
                            const fview::FormatterOptions& options,
                            uint64_t beforeFileOffset,
                            const std::string& query,
                            bool caseSensitive)
{
  cancel();
  _cancelRequested = false;
  _future = std::async(std::launch::async,
                       &SearchWorker::run,
                       this,
                       false,
                       &notify,
                       filePath,
                       formatterName,
                       options,
                       beforeFileOffset,
                       query,
                       caseSensitive);
}

void SearchWorker::findAll(WorkerNotifier& notify,
                           const std::string& filePath,
                           const std::string& formatterName,
                           const fview::FormatterOptions& options,
                           const std::string& query,
                           bool caseSensitive)
{
  cancel();
  _cancelRequested = false;
  _future = std::async(std::launch::async,
                       &SearchWorker::runAll,
                       this,
                       &notify,
                       filePath,
                       formatterName,
                       options,
                       query,
                       caseSensitive);
}

void SearchWorker::cancel()
{
  _cancelRequested = true;
  if (_future.valid())
  {
    // wait() rather than get() — exceptions from the search thread are silently
    // discarded. A crash in run() will not propagate here. Acceptable because
    // the thread has no side effects beyond the notification; a failure just
    // means no result is posted and the UI stays in its current state.
    _future.wait();
  }
}

// The Find bar's percentage: first after 1 s -- the throttle is started with the search, so a
// search that ends within a second never shows a number -- then each 1 s. The throttle is copied into the report, one per search.
SearchEngine::ProgressReport SearchWorker::throttledProgress(WorkerNotifier* notify)
{
  return [notify, throttle = ProgressThrottle{1000}](uint64_t done, uint64_t total) mutable
  {
    if (throttle.shouldFire(std::chrono::steady_clock::now()))
    {
      notify->notify(NotifyEvent::FindProgress, done, total);
    }
  };
}

void SearchWorker::run(bool isForward,
                       WorkerNotifier* notify,
                       const std::string& filePath,
                       const std::string& formatterName,
                       const fview::FormatterOptions& options,
                       uint64_t offset,
                       std::string query,
                       bool caseSensitive)
{
  if (_cancelRequested)
  {
    SPDLOG_DEBUG("SearchWorker::run cancelled before start");
    return;
  }

  const fview::SearchEngine engine;
  std::optional<fview::SearchMatch> result;
  ReadErrorTally readErrors{};
  const auto scanStart{std::chrono::steady_clock::now()};
  // Polled between chunk-windows: cancel() joins this thread, so a long
  // no-match scan must notice the flag promptly (see runAll).
  const auto shouldCancel{[this] { return _cancelRequested.load(); }};
  const SearchEngine::ProgressReport progress{throttledProgress(notify)};

  if (isForward)
  {
    SPDLOG_DEBUG("SearchWorker::run findNext offset={} query='{}' caseSensitive={}", offset, query, caseSensitive);
    result = engine.findNext(filePath, formatterName, options, offset, query, caseSensitive,
                             shouldCancel, &readErrors, progress);
  }
  else
  {
    SPDLOG_DEBUG("SearchWorker::run findPrev offset={} query='{}' caseSensitive={}", offset, query, caseSensitive);
    result = engine.findPrev(filePath, formatterName, options, offset, query, caseSensitive,
                             shouldCancel, &readErrors, progress);
  }

  const auto scanMs{std::chrono::duration_cast<std::chrono::milliseconds>(
                      std::chrono::steady_clock::now() - scanStart)
                      .count()};
  // At info, as runAll's: a search that Stop, Escape or a file open ended is a user's
  // story too, and the log otherwise said nothing of how it ended.
  if (_cancelRequested)
  {
    SPDLOG_INFO("SearchWorker::run cancelled after {} ms", scanMs);
    return;
  }

  if (readErrors.any())
  {
    SPDLOG_WARN("SearchWorker::run skipped {} read errors ({} bytes), first at [{}, {})",
                readErrors.count, readErrors.bytes, readErrors.first.start, readErrors.first.next);
  }
  // Heap-allocate the outcome so it can be transferred safely to the GUI thread.
  // Ownership passes to the FindResult / FindNotFound handler, which deletes it.
  // If delivery fails (e.g. the window was destroyed during app shutdown after
  // we passed the _cancelRequested check above), the allocation leaks.
  // This is intentionally tolerated: the process is exiting and the OS reclaims it.
  auto* outcome{new FindOutcome{.match = result, .readErrors = readErrors}};
  if (result.has_value())
  {
    SPDLOG_INFO("SearchWorker::run found match lineOffset={} in {} ms", result->lineOffset, scanMs);
    notify->notify(NotifyEvent::FindResult, result->lineOffset, 0, outcome);
  }
  else
  {
    SPDLOG_INFO("SearchWorker::run no match found in {} ms", scanMs);
    notify->notify(NotifyEvent::FindNotFound, 0, 0, outcome);
  }
}

void SearchWorker::runAll(WorkerNotifier* notify,
                          const std::string& filePath,
                          const std::string& formatterName,
                          const fview::FormatterOptions& options,
                          std::string query,
                          bool caseSensitive)
{
  if (_cancelRequested)
  {
    SPDLOG_DEBUG("SearchWorker::runAll cancelled before start");
    return;
  }

  SPDLOG_DEBUG("SearchWorker::runAll query='{}' caseSensitive={}", query, caseSensitive);
  const fview::SearchEngine engine;
  const auto scanStart{std::chrono::steady_clock::now()};
  // Polled between chunk-windows: cancel() joins this thread, so the scan must
  // notice the flag promptly instead of finishing the whole file first.
  ReadErrorTally readErrors{};
  auto matches{engine.findAll(filePath, formatterName, options, query, caseSensitive,
                              [this] { return _cancelRequested.load(); }, &readErrors,
                              throttledProgress(notify))};
  const auto scanMs{std::chrono::duration_cast<std::chrono::milliseconds>(
                      std::chrono::steady_clock::now() - scanStart)
                      .count()};
  // Checked before the result is logged: a cancelled findAll returns no matches, which
  // logged as "found 0 matches" for a Mark All that a file open had cancelled.
  if (_cancelRequested)
  {
    SPDLOG_INFO("SearchWorker::runAll cancelled after {} ms", scanMs);
    return;
  }

  SPDLOG_INFO("SearchWorker::runAll found {} matches in {} ms", matches.size(), scanMs);
  if (readErrors.any())
  {
    SPDLOG_WARN("SearchWorker::runAll skipped {} read errors ({} bytes), first at [{}, {})",
                readErrors.count, readErrors.bytes, readErrors.first.start, readErrors.first.next);
  }

  // Ownership passes to the NotifyEvent::FindAllResult handler, which deletes it.
  auto* outcome{new FindAllOutcome{.matches = std::move(matches), .readErrors = readErrors}};
  notify->notify(NotifyEvent::FindAllResult, 0, 0, outcome);
}

void SearchWorker::resolveStart(WorkerNotifier& notify,
                                const std::string& filePath,
                                const std::string& formatterName,
                                const fview::FormatterOptions& options,
                                const ExportRange& range)
{
  cancel();
  _cancelRequested = false;
  _future = std::async(std::launch::async,
                       &SearchWorker::runStart,
                       this,
                       &notify,
                       filePath,
                       formatterName,
                       options,
                       std::make_shared<const ExportRange>(range));
}

void SearchWorker::runStart(WorkerNotifier* notify,
                            const std::string& filePath,
                            const std::string& formatterName,
                            const fview::FormatterOptions& options,
                            const std::shared_ptr<const ExportRange>& range)
{
  const auto shouldCancel{[this] { return _cancelRequested.load(); }};
  const auto began{std::chrono::steady_clock::now()};

  // Lines as the saved options make them, not the window's autowrap: the same line fviewcli
  // lands on for the same command line.
  fview::FormatterOptions saved{options};
  optionNames::removeRuntimeOptions(saved);
  Manager manager{};
  const FileInfo info{manager.start(filePath, "auto", formatterName, saved, 0, 0, 0)};
  const StartResult start{findStart(manager, *range, shouldCancel)};
  if (_cancelRequested || start.stopped)
  {
    SPDLOG_INFO("Start: cancelled");
    return;
  }

  auto outcome{std::make_unique<StartOutcome>()};
  outcome->start = start.start;
  outcome->findAsked = !range->find.empty();
  outcome->readErrors = start.readErrors;
  if (start.startPastEnd)
  {
    outcome->pastEnd = startPastEndText(*range, start, info.fileSize);
    outcome->start = 0;  // the view stays at the top, and the status line says why
  }
  else if (start.foundAt)
  {
    // Found again from that line in the display's own lines, for the highlight: a wrapped
    // piece's offset and the match's place within it.
    const SearchEngine engine{};
    outcome->match = engine.findNext(filePath, formatterName, options, *start.foundAt, range->find,
                                     range->matchCase, shouldCancel);
  }
  if (_cancelRequested)
  {
    SPDLOG_INFO("Start: cancelled");
    return;
  }

  const auto ms{std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - began)
                  .count()};
  const std::string asked{describeStart(*range)};
  if (!outcome->pastEnd.empty())
  {
    SPDLOG_INFO("Start: {}, {} ms", outcome->pastEnd, ms);
  }
  else if (outcome->findAsked)
  {
    SPDLOG_INFO("Start: {}find \"{}\" {}, offset {}, {} ms", asked.empty() ? "" : asked + ", ", range->find,
                start.foundAt ? "found at " + std::to_string(*start.foundAt) : std::string{"not found"},
                outcome->start, ms);
  }
  else
  {
    SPDLOG_INFO("Start: {}, offset {}, {} ms", asked.empty() ? std::string{"top"} : asked, outcome->start, ms);
  }
  // Ownership passes to the NotifyEvent::StartResolved handler, which deletes it.
  notify->notify(NotifyEvent::StartResolved, 0, 0, outcome.release());
}

}  // namespace fview
