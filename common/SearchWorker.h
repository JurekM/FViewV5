#pragma once
#include <atomic>
#include <future>
#include <memory>
#include <optional>
#include <string>
#include <vector>
#include "ExportRange.h"
#include "SearchEngine.h"
#include "Formatter.h"   // for fview::FormatterOptions
#include "WorkerNotifier.h"

namespace fview
{

/// @brief What a Find reports, as the payload of NotifyEvent::FindResult (match set) and
/// FindNotFound (no match): the match, and the read errors skipped on the way to it.
struct FindOutcome
{
  std::optional<SearchMatch> match{};
  ReadErrorTally readErrors{};
};

/// @brief What Mark All reports, as the payload of NotifyEvent::FindAllResult.
struct FindAllOutcome
{
  std::vector<SearchMatch> matches{};
  ReadErrorTally readErrors{};
};

/// @brief Where the command line's start landed, as the payload of NotifyEvent::StartResolved
///: the viewer opens there.
struct StartOutcome
{
  uint64_t start{0};                 ///< the line to put at the top
  std::optional<SearchMatch> match{};  ///< with --find: the match, in the display's own lines
  bool findAsked{false};
  std::string pastEnd{};             ///< "line 1235 is past the end (533 lines)", or empty
  ReadErrorTally readErrors{};
};

class SearchWorker
{
public:
  SearchWorker() = default;
  // cancel() waits only on a valid() future, the one case in which wait() cannot throw.
  ~SearchWorker() { cancel(); }  // NOLINT(bugprone-exception-escape)

  SearchWorker(const SearchWorker&)            = delete;
  SearchWorker& operator=(const SearchWorker&) = delete;

  /// The notifier must outlive the in-flight search (cancel() joins the thread).
  void findNext(WorkerNotifier& notify,
                const std::string& filePath,
                const std::string& formatterName,
                const fview::FormatterOptions& options,
                uint64_t fromFileOffset,
                const std::string& query,
                bool caseSensitive);

  void findPrev(WorkerNotifier& notify,
                const std::string& filePath,
                const std::string& formatterName,
                const fview::FormatterOptions& options,
                uint64_t beforeFileOffset,
                const std::string& query,
                bool caseSensitive);

  /// Scan the entire file and post NotifyEvent::FindAllResult with all matched lines.
  void findAll(WorkerNotifier& notify,
               const std::string& filePath,
               const std::string& formatterName,
               const fview::FormatterOptions& options,
               const std::string& query,
               bool caseSensitive);

  /// Resolve the command line's start -- --line or --position, then --find, then --before --
  /// as fviewcli does, and post NotifyEvent::StartResolved. Lines are counted as the saved
  /// formatter options make them, without the window's autowrap, so `fview f --line 1234` and
  /// `fviewcli f --line 1234` land on the same line; the match is then found again with
  /// @p options, the display's, so its offsets are the display's lines.
  void resolveStart(WorkerNotifier& notify,
                    const std::string& filePath,
                    const std::string& formatterName,
                    const fview::FormatterOptions& options,
                    const ExportRange& range);

  /// Cancel any in-flight search and wait for the thread to finish.
  void cancel();

private:
  /// The worker's FindProgress notices: first after 1 s, then each 1 s.
  static SearchEngine::ProgressReport throttledProgress(WorkerNotifier* notify);

  void run(bool isForward,
           WorkerNotifier* notify,
           const std::string& filePath,
           const std::string& formatterName,
           const fview::FormatterOptions& options,
           uint64_t offset,
           std::string query,
           bool caseSensitive);

  void runAll(WorkerNotifier* notify,
              const std::string& filePath,
              const std::string& formatterName,
              const fview::FormatterOptions& options,
              std::string query,
              bool caseSensitive);

  void runStart(WorkerNotifier* notify,
                const std::string& filePath,
                const std::string& formatterName,
                const fview::FormatterOptions& options,
                const std::shared_ptr<const ExportRange>& range);

  std::future<void> _future{};
  std::atomic<bool> _cancelRequested{false};
};

}  // namespace fview
