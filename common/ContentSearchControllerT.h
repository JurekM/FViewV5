// ContentSearchControllerT.h
// Portable incremental-search policy shared by every GUI: the query, the
// active match, wrap-around arming, the F3/Shift+F3 start-offset policy, and
// Mark-All dispatch. Encoding-templated (5b-0 pattern): the Windows GUI's
// ContentSearchController (guiwin32/ContentSearchController.h) derives from
// ContentSearchControllerT<wchar_t>; the Qt GUI's SearchController
// (guilinux/SearchController.h) derives from ContentSearchControllerT<char>.
// Explicit instantiations live at the bottom of ContentSearchControllerT.cpp.
//
// Note the filename: this cannot be ContentSearchController.h because
// guiwin32/ContentSearchController.h lives at another include-path root and
// the two would be ambiguous — same reason as DataProviderT.h.
//
// makeHighlights() is deliberately NOT part of this class: it must produce
// UTF-16 code-unit positions matching each platform's text-rendering metrics
// (SearchMatch::wcharStart), which needs a genuinely different algorithm per
// platform (native UTF-16 text on Windows vs. QString on Qt). There was never
// a "keep verbatim" requirement on it, unlike the policy below — each
// platform GUI keeps its own makeHighlights() in its derived class.

#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "Bookmarks.h"
#include "Formatter.h"     // fview::FormatterOptions
#include "SearchEngine.h"  // fview::SearchMatch
#include "SearchWorker.h"
#include "WorkerNotifier.h"

namespace fview
{

template <typename CharT>
class ContentSearchControllerT
{
public:
  using StringT = std::basic_string<CharT>;

  /// @brief Start async find-next. currentLine is the "you are here" anchor
  /// (click or previous find); topOffset is the viewport fallback.
  void findNext(WorkerNotifier& notify, const StringT& filePath,
                const std::string& formatterName, const FormatterOptions& options,
                const StringT& query, bool caseSensitive,
                std::optional<uint64_t> currentLine, uint64_t topOffset);

  /// @brief Start async find-prev (mirror of findNext)
  void findPrev(WorkerNotifier& notify, const StringT& filePath,
                const std::string& formatterName, const FormatterOptions& options,
                const StringT& query, bool caseSensitive,
                std::optional<uint64_t> currentLine, uint64_t topOffset);

  /// @brief Bookmark-all (Mark All): scan the whole file asynchronously
  void bookmarkAll(WorkerNotifier& notify, const StringT& filePath,
                   const std::string& formatterName, const FormatterOptions& options,
                   const StringT& query, bool caseSensitive);

  /// @brief Resolve the command line's start asynchronously (SearchWorker::resolveStart()).
  /// With --find it is a search: the query is this controller's, the Find bar shows it
  /// running, and the match it lands on becomes the active one, as Find Next's would.
  void resolveStart(WorkerNotifier& notify, const StringT& filePath,
                    const std::string& formatterName, const FormatterOptions& options,
                    const ExportRange& range);

  /// @brief Adopt a StartResolved payload (takes ownership of the heap outcome).
  /// @return The outcome, for the caller to jump to its start and show its match; nullopt
  ///         when it is stale -- a cancel() or a stop() came first.
  std::optional<StartOutcome> onStartResolved(StartOutcome* heapOutcome);

  /// @brief Cancel any in-flight search and clear all search state
  void cancel();

  /// @brief The Find bar's Stop, and Escape while a search runs: end the search in flight
  /// and keep everything else -- the query, the highlighted match -- so the next thing can
  /// be an edit and a new search. getStatus() then says "Search stopped". Nothing if idle.
  void stop();

  /// @brief Whether a Find or Mark All is in flight: the Find bar disables all but Stop.
  [[nodiscard]] bool isRunning() const
  {
    return _running;
  }

  /// @brief A FindProgress notice: @p done of @p total bytes. Ignored when no search runs.
  void onFindProgress(uint64_t done, uint64_t total);

  /// @brief The Find bar's progress field: "42%" while a search runs and has reported, else "".
  [[nodiscard]] StringT progressText() const;

  /// @brief Adopt a FindResult payload (takes ownership of the heap outcome)
  /// @return The adopted match when a query is still active, otherwise nullopt
  ///         (stale result after cancel) — the caller scrolls/repaints on a value
  std::optional<SearchMatch> onFindResult(FindOutcome* heapOutcome);

  /// @brief No match found (takes ownership of the FindNotFound payload, which may be
  /// null): arm wrap-around for the next find
  void onNotFound(FindOutcome* heapOutcome = nullptr);

  /// @brief Adopt a FindAllResult payload (takes ownership of the heap outcome) and
  /// bookmark every matched line not already marked. Mark All only adds:
  /// nothing is unmarked, so a second query adds to the first.
  /// A result arriving after cancel (no query) is stale and marks nothing.
  /// @return how many lines were newly bookmarked; getStatus() reports it with the matches
  size_t onFindAllResult(FindAllOutcome* heapOutcome, Bookmarks& bookmarks);

  /// @brief The read errors the last finished search skipped; empty while one runs.
  [[nodiscard]] const ReadErrorTally& readErrors() const
  {
    return _readErrors;
  }

  /// @brief The user deliberately repositioned (clicked a line): dismiss a pending wrap
  void dismissWrap()
  {
    _wrapPending = false;
  }

  /// @brief Status text for the FindBar label: "Found" / "Not found" / ""
  [[nodiscard]] StringT getStatus() const;

  [[nodiscard]] const std::optional<SearchMatch>& activeMatch() const
  {
    return _activeMatch;
  }

  /// @brief Current query, UTF-8 — for platform makeHighlights() implementations
  [[nodiscard]] const std::string& query() const
  {
    return _query;
  }

  [[nodiscard]] bool caseSensitive() const
  {
    return _caseSensitive;
  }

  // Start-offset policy, exposed for tests. sameQuery = the incoming query and
  // case flag match the current search state. A pending wrap is consumed:
  // one "not found" ding arms it, the next find fires from the file edge.
  [[nodiscard]] uint64_t computeNextFrom(bool sameQuery, std::optional<uint64_t> currentLine,
                                         uint64_t topOffset);
  [[nodiscard]] uint64_t computePrevBefore(bool sameQuery, std::optional<uint64_t> currentLine,
                                           uint64_t topOffset);

private:
  SearchWorker _worker{};
  std::string  _query{};              // UTF-8
  bool         _caseSensitive{false};
  std::optional<SearchMatch> _activeMatch{};
  bool         _wrapPending{false};   // armed by not-found; next find wraps from file edge

  /// What the last finished search came to, which getStatus() reports. A not-found Find
  /// leaves the previous match highlighted, so _activeMatch alone cannot say this.
  enum class Outcome
  {
    None,      ///< nothing has finished since the query was set
    Found,
    NotFound,
    Marked,    ///< Mark All; _markedCount matches, _newlyMarked of them added
    Stopped,   ///< stop(): "Search stopped"
    PastEnd,   ///< the command line's start is past the end: _pastEnd says so
  };
  Outcome        _outcome{Outcome::None};
  size_t         _markedCount{0};
  size_t         _newlyMarked{0};
  ReadErrorTally _readErrors{};
  bool           _running{false};
  int            _percent{-1};        ///< -1 until the first FindProgress
  /// Set by stop(): the result of the stopped search may already be queued, and must not be
  /// taken as an answer. Cleared by the next search's start, or by that one stale result.
  bool           _discardResult{false};
  bool           _startPending{false};  ///< resolveStart() is in flight; cancel() clears it
  std::string    _pastEnd{};            ///< Outcome::PastEnd's text

  /// A new search is starting: forget what the last one came to.
  void resetOutcome()
  {
    _outcome = Outcome::None;
    _markedCount = 0;
    _newlyMarked = 0;
    _readErrors = {};
    _percent = -1;
  }

  /// A search starts: it is running, and any stale result of a stopped one is gone with it.
  void startSearch()
  {
    resetOutcome();
    _running = true;
    _discardResult = false;
  }

  /// A result arrived: the search is over. @returns false when it is the stale result of a
  /// stopped search, which the caller drops.
  bool finishSearch()
  {
    _running = false;
    _percent = -1;
    if (_discardResult)
    {
      _discardResult = false;
      return false;
    }
    return true;
  }
};

}  // namespace fview
