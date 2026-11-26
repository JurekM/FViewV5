// ContentSearchControllerT.cpp
// Implementation of the portable find-policy core, encoding-templated via
// CharT: std::wstring paths/queries convert to UTF-8 at the SearchWorker
// boundary via fview::wideToUtf8 (TextConvert.h); a UTF-8 GUI (CharT=char)
// uses the identity conversion. One compiled implementation, so the two GUIs
// cannot disagree about find policy.

#include "ContentSearchControllerT.h"

#include <algorithm>
#include <memory>
#include "TextConvert.h"
#include "Utilities.h"  // formatCount

#include <spdlog/spdlog.h>

#include <type_traits>

namespace fview
{

namespace
{

template <typename CharT>
std::string toUtf8(const std::basic_string<CharT>& text)
{
  if constexpr (std::is_same_v<CharT, char>)
  {
    return text;
  }
  else
  {
    return fview::wideToUtf8(text);
  }
}

}  // namespace

template <typename CharT>
void ContentSearchControllerT<CharT>::findNext(WorkerNotifier& notify, const StringT& filePath,
                                               const std::string& formatterName,
                                               const FormatterOptions& options,
                                               const StringT& query, bool caseSensitive,
                                               std::optional<uint64_t> currentLine, uint64_t topOffset)
{
  if (query.empty() || filePath.empty())
  {
    return;
  }

  std::string newQuery{toUtf8<CharT>(query)};
  const bool sameQuery{newQuery == _query && caseSensitive == _caseSensitive};
  if (!sameQuery) { _wrapPending = false; }  // new query resets wrap state

  const uint64_t fromOffset{computeNextFrom(sameQuery, currentLine, topOffset)};

  _query = std::move(newQuery);
  _caseSensitive = caseSensitive;
  if (!sameQuery) { _activeMatch = std::nullopt; }  // clear stale highlight on query change

  startSearch();
  // A user action: the normal log records what was searched for, not only what came of it.
  SPDLOG_INFO("Find next: \"{}\"{} from offset {}", _query, _caseSensitive ? " (match case)" : "",
              fromOffset);
  _worker.findNext(notify, toUtf8<CharT>(filePath), formatterName, options,
                   fromOffset, _query, _caseSensitive);
}

template <typename CharT>
void ContentSearchControllerT<CharT>::findPrev(WorkerNotifier& notify, const StringT& filePath,
                                               const std::string& formatterName,
                                               const FormatterOptions& options,
                                               const StringT& query, bool caseSensitive,
                                               std::optional<uint64_t> currentLine, uint64_t topOffset)
{
  if (query.empty() || filePath.empty())
  {
    return;
  }

  std::string newQuery{toUtf8<CharT>(query)};
  const bool sameQuery{newQuery == _query && caseSensitive == _caseSensitive};
  if (!sameQuery) { _wrapPending = false; }  // new query resets wrap state

  const uint64_t beforeOffset{computePrevBefore(sameQuery, currentLine, topOffset)};

  _query = std::move(newQuery);
  _caseSensitive = caseSensitive;
  if (!sameQuery) { _activeMatch = std::nullopt; }  // clear stale highlight on query change

  startSearch();
  SPDLOG_INFO("Find previous: \"{}\"{} before offset {}", _query,
              _caseSensitive ? " (match case)" : "", beforeOffset);
  _worker.findPrev(notify, toUtf8<CharT>(filePath), formatterName, options,
                   beforeOffset, _query, _caseSensitive);
}

// Determine search start. Wrap takes priority: one ding armed it, next F3 fires from
// file start. Otherwise use the "you are here" model: step past the active match when
// it is the current line, or start from the current line inclusive. Fall back to
// screen top when no position is known.
template <typename CharT>
uint64_t ContentSearchControllerT<CharT>::computeNextFrom(bool sameQuery,
                                                          std::optional<uint64_t> currentLine,
                                                          uint64_t topOffset)
{
  if (_wrapPending)
  {
    _wrapPending = false;
    return 0;
  }
  if (currentLine.has_value())
  {
    if (sameQuery && _activeMatch.has_value() && _activeMatch->lineOffset == *currentLine)
    {
      return _activeMatch->lineEnd;
    }
    return *currentLine;
  }
  return topOffset;
}

// Mirror of computeNextFrom. Wrap fires from UINT64_MAX (past end of file) so
// findPrev scans the whole file backward and lands on the last match.
template <typename CharT>
uint64_t ContentSearchControllerT<CharT>::computePrevBefore(bool sameQuery,
                                                            std::optional<uint64_t> currentLine,
                                                            uint64_t topOffset)
{
  if (_wrapPending)
  {
    _wrapPending = false;
    return UINT64_MAX;
  }
  if (currentLine.has_value())
  {
    if (sameQuery && _activeMatch.has_value() && _activeMatch->lineOffset == *currentLine)
    {
      return _activeMatch->lineOffset;
    }
    return *currentLine;
  }
  return topOffset;
}

template <typename CharT>
void ContentSearchControllerT<CharT>::bookmarkAll(WorkerNotifier& notify, const StringT& filePath,
                                                  const std::string& formatterName,
                                                  const FormatterOptions& options,
                                                  const StringT& query, bool caseSensitive)
{
  if (query.empty() || filePath.empty())
  {
    return;
  }
  // Record the search state exactly as findNext() does: both GUIs' makeHighlights()
  // return nothing while _query is empty, so a Mark All that skipped this would
  // bookmark the matching lines and highlight none of the matched words.
  _query = toUtf8<CharT>(query);
  _caseSensitive = caseSensitive;

  startSearch();
  SPDLOG_INFO("Mark All: \"{}\"{}", _query, _caseSensitive ? " (match case)" : "");
  _worker.findAll(notify, toUtf8<CharT>(filePath), formatterName, options, _query,
                  _caseSensitive);
}

template <typename CharT>
void ContentSearchControllerT<CharT>::resolveStart(WorkerNotifier& notify, const StringT& filePath,
                                                   const std::string& formatterName,
                                                   const FormatterOptions& options,
                                                   const ExportRange& range)
{
  if (filePath.empty())
  {
    return;
  }
  _activeMatch = std::nullopt;
  _wrapPending = false;
  _pastEnd.clear();
  if (range.find.empty())
  {
    resetOutcome();
  }
  else
  {
    _query = range.find;
    _caseSensitive = range.matchCase;
    startSearch();
  }
  _startPending = true;
  _worker.resolveStart(notify, toUtf8<CharT>(filePath), formatterName, options, range);
}

template <typename CharT>
std::optional<StartOutcome> ContentSearchControllerT<CharT>::onStartResolved(StartOutcome* heapOutcome)
{
  const std::unique_ptr<StartOutcome> owned{heapOutcome};
  const bool pending{_startPending};
  _startPending = false;
  if (!owned || !pending)
  {
    return std::nullopt;
  }
  if (owned->findAsked && !finishSearch())
  {
    return std::nullopt;  // stopped: the view stays where it is
  }
  if (!owned->pastEnd.empty())
  {
    _outcome = Outcome::PastEnd;
    _pastEnd = owned->pastEnd;
  }
  else if (owned->findAsked)
  {
    _activeMatch = owned->match;
    _outcome = owned->match ? Outcome::Found : Outcome::NotFound;
    _wrapPending = !owned->match.has_value();  // as a Find that found nothing: F3 wraps
    _readErrors = owned->readErrors;
  }
  return *owned;
}

template <typename CharT>
void ContentSearchControllerT<CharT>::cancel()
{
  _worker.cancel();
  _startPending = false;
  _pastEnd.clear();
  _activeMatch = std::nullopt;
  _wrapPending = false;
  _query.clear();
  resetOutcome();
  _running = false;
  _discardResult = false;
}

template <typename CharT>
void ContentSearchControllerT<CharT>::stop()
{
  if (!_running)
  {
    return;
  }
  _worker.cancel();
  resetOutcome();
  _outcome = Outcome::Stopped;
  _running = false;
  _discardResult = true;
}

template <typename CharT>
void ContentSearchControllerT<CharT>::onFindProgress(uint64_t done, uint64_t total)
{
  if (_running && 0 < total)
  {
    _percent = static_cast<int>(std::min<uint64_t>(done, total) * 100 / total);
  }
}

template <typename CharT>
typename ContentSearchControllerT<CharT>::StringT ContentSearchControllerT<CharT>::progressText() const
{
  if (!_running || _percent < 0)
  {
    return {};
  }
  const std::string text{std::to_string(_percent) + "%"};
  return StringT(text.begin(), text.end());
}

template <typename CharT>
std::optional<SearchMatch> ContentSearchControllerT<CharT>::onFindResult(FindOutcome* heapOutcome)
{
  // Take ownership at once. The sender allocated and the receiver frees (the
  // WorkerNotifier payload protocol); a unique_ptr makes that true on every exit path
  // rather than only the one that reaches the delete -- copying a SearchMatch can throw.
  const std::unique_ptr<FindOutcome> owned{heapOutcome};
  if (!finishSearch())
  {
    return std::nullopt;
  }
  if (owned && owned->match.has_value())
  {
    _activeMatch = *owned->match;
  }

  if (_activeMatch.has_value() && !_query.empty())
  {
    _wrapPending = false;
    _outcome = Outcome::Found;
    _readErrors = owned ? owned->readErrors : ReadErrorTally{};
    return _activeMatch;
  }
  return std::nullopt;
}

template <typename CharT>
void ContentSearchControllerT<CharT>::onNotFound(FindOutcome* heapOutcome)
{
  const std::unique_ptr<FindOutcome> owned{heapOutcome};
  if (!finishSearch())
  {
    return;
  }
  _wrapPending = true;
  if (!_query.empty())
  {
    _outcome = Outcome::NotFound;
    _readErrors = owned ? owned->readErrors : ReadErrorTally{};
  }
}

template <typename CharT>
size_t ContentSearchControllerT<CharT>::onFindAllResult(FindAllOutcome* heapOutcome,
                                                        Bookmarks& bookmarks)
{
  const std::unique_ptr<FindAllOutcome> owned{heapOutcome};
  if (!finishSearch() || !owned || _query.empty())
  {
    return 0;
  }

  std::vector<std::pair<uint64_t, uint64_t>> lines{};
  lines.reserve(owned->matches.size());
  for (const auto& match : owned->matches)
  {
    lines.emplace_back(match.lineOffset, match.lineEnd);
  }
  _outcome = Outcome::Marked;
  _markedCount = owned->matches.size();
  _newlyMarked = bookmarks.addLines(lines);
  _readErrors = owned->readErrors;
  return _newlyMarked;
}

template <typename CharT>
typename ContentSearchControllerT<CharT>::StringT ContentSearchControllerT<CharT>::getStatus() const
{
  if (_outcome == Outcome::PastEnd)
  {
    return StringT(_pastEnd.begin(), _pastEnd.end());  // ASCII: digits and words
  }
  if (_query.empty())
  {
    return {};
  }

  // UTF-8 bytes: the build sets no source character set (see Formatter::readErrorText()).
  constexpr const char* EM_DASH_SPACED{" \xE2\x80\x94 "};
  const std::string errors{summarizeReadErrors(_readErrors)};
  std::string status{};
  switch (_outcome)
  {
  case Outcome::Found:
    status = errors.empty() ? "Found" : "Found" + std::string{EM_DASH_SPACED} + "skipped " + errors;
    break;
  case Outcome::NotFound:
    status = errors.empty() ? "Not found" : "Not found" + std::string{EM_DASH_SPACED} + errors;
    break;
  case Outcome::Marked:
    // Both counts: a repeat Mark All finds the same matches and marks none, and says so.
    status = formatCount(_markedCount) + (_markedCount == 1 ? " match" : " matches");
    if (0 < _markedCount)
    {
      status += ", " + formatCount(_newlyMarked) + " newly marked";
    }
    if (!errors.empty())
    {
      status += EM_DASH_SPACED + errors;
    }
    break;
  case Outcome::Stopped:
    status = "Search stopped";
    break;
  case Outcome::PastEnd:
    break;  // answered above
  case Outcome::None:
    status = _activeMatch.has_value() ? "Found" : "Not found";
    break;
  }

  if constexpr (std::is_same_v<CharT, char>)
  {
    return status;
  }
  else
  {
    return fview::utf8ToWide(status);
  }
}

// Explicit instantiations: UTF-8 (Linux/Qt GUI) and UTF-16 (Windows GUI)
template class ContentSearchControllerT<char>;
template class ContentSearchControllerT<wchar_t>;

}  // namespace fview
