#include "SearchEngine.h"

#include <algorithm>
#include <cctype>
#include <string>

#include "Manager.h"
#include "Utilities.h"

namespace fview
{

namespace
{

// Treat each byte as unsigned char to avoid UB with std::tolower.
std::string toLower(std::string_view sv)
{
  std::string result;
  result.reserve(sv.size());
  for (const unsigned char character : sv)
  {
    result.push_back(static_cast<char>(std::tolower(character)));
  }
  return result;
}

size_t findInLine(std::string_view haystack, const std::string& query, bool caseSensitive)
{
  if (query.empty())
  {
    return std::string::npos;
  }

  if (caseSensitive)
  {
    return haystack.find(query);
  }

  // Case-insensitive: lowercase both sides
  const std::string lowerHaystack{toLower(haystack)};
  return lowerHaystack.find(query);
}

} // anonymous namespace

bool lineContains(std::string_view line, std::string_view query, bool caseSensitive)
{
  const std::string effectiveQuery{caseSensitive ? std::string{query} : toLower(query)};
  return findInLine(line, effectiveQuery, caseSensitive) != std::string::npos;
}

std::optional<SearchMatch> SearchEngine::findNext(
  const std::string& filePath,
  const std::string& formatterName,
  const FormatterOptions& options,
  uint64_t fromFileOffset,
  const std::string& query,
  bool caseSensitive,
  const CancelCheck& shouldCancel,
  ReadErrorTally* errors,
  const ProgressReport& progress) const
{
  if (query.empty())
  {
    return std::nullopt;
  }

  // Normalise query for case-insensitive search once.
  const std::string effectiveQuery{caseSensitive ? query : toLower(query)};

  Manager manager{makeManager()};
  manager.enablePrefetch(false);

  const FileInfo info{manager.start(filePath, "auto", formatterName, options, fromFileOffset, 0, 0)};
  if (!info.exists)
  {
    return std::nullopt;
  }

  // With prefetch off and no byte/line limit, getNext() drains exactly one
  // chunk (DEFAULT_CHUNK_SIZE) and stops — a match further away than that
  // would never be seen. Step forward one chunk-window at a time, mirroring
  // findPrev()'s backward-window loop, until a match is found or we reach the
  // real end of the file (not just the end of the current chunk).
  uint64_t searchFrom{fromFileOffset};
  // The range walked: from the start offset to the end of the file as it was when opened.
  const uint64_t total{fromFileOffset < info.fileSize ? info.fileSize - fromFileOffset : 0};

  while (true)
  {
    if (shouldCancel && shouldCancel())
    {
      return std::nullopt;
    }
    if (progress)
    {
      progress(std::min(searchFrom - fromFileOffset, total), total);
    }

    const FormattedBlockList blocks{manager.getNext()};
    if (blocks.empty())
    {
      return std::nullopt;
    }

    uint64_t nextOffset{searchFrom};
    bool reachedEndOfFile{false};
    bool rereadCutLine{false};

    for (const auto& block : blocks)
    {
      for (size_t i{0}; i < block->lines.size(); ++i)
      {
        const FormattedLine line{block->getLine(i)};

        // Skip lines that belong to the re-formatted overlap before searchFrom.
        if (line.information.fileOffset < searchFrom)
        {
          continue;
        }

        // A failed read: count it and carry on past the range it stands for. Manager
        // reads nothing after it, so it is this window's last line.
        if (line.information.isErrorMessage)
        {
          if (errors != nullptr)
          {
            errors->add(line.information.range());
          }
          nextOffset = line.information.nextOffset();
          reachedEndOfFile = reachedEndOfFile || line.information.isEndOfFile;
          continue;
        }

        // A line cut short by the chunk boundary: don't search the fragment —
        // a match straddling the cut would be missed by both halves. Restart
        // the next window at the line's start so it is re-read whole (same
        // rule as findAll). When the fragment already fills the entire window
        // (fileOffset == searchFrom, a line longer than a chunk), fall through
        // and search it — advancing beats never terminating.
        if (line.information.isIncomplete && !line.information.isEndOfFile
            && searchFrom < line.information.fileOffset)
        {
          nextOffset = line.information.fileOffset;
          rereadCutLine = true;
          break;
        }

        const size_t pos{findInLine(line.text, effectiveQuery, caseSensitive)};
        if (pos != std::string::npos)
        {
          SearchMatch match{};
          match.lineOffset   = line.information.fileOffset;
          match.lineEnd      = line.information.fileOffset + line.information.fileBytes;
          match.byteStart    = pos;
          match.byteLength   = effectiveQuery.size();
          match.wcharStart   = utf8ToWcharCount(line.text, pos);
          match.wcharLength  = utf8ToWcharCount(line.text.substr(pos), effectiveQuery.size());
          return match;
        }

        nextOffset = line.information.nextOffset();
        reachedEndOfFile = reachedEndOfFile || line.information.isEndOfFile;
      }
      if (rereadCutLine)
      {
        break;
      }
    }

    if (reachedEndOfFile || nextOffset <= searchFrom)
    {
      return std::nullopt;
    }

    // No match in this window — advance to the next chunk and keep looking.
    searchFrom = nextOffset;
    manager.restart(searchFrom, 0, 0);
  }
}

std::optional<SearchMatch> SearchEngine::findPrev(
  const std::string& filePath,
  const std::string& formatterName,
  const FormatterOptions& options,
  uint64_t beforeFileOffset,
  const std::string& query,
  bool caseSensitive,
  const CancelCheck& shouldCancel,
  ReadErrorTally* errors,
  const ProgressReport& progress) const
{
  if (query.empty() || beforeFileOffset == 0)
  {
    return std::nullopt;
  }

  // Normalise query for case-insensitive search once.
  const std::string effectiveQuery{caseSensitive ? query : toLower(query)};

  const uint64_t chunkSize{static_cast<uint64_t>(Manager::DEFAULT_CHUNK_SIZE)};

  // Compute the first window before constructing the Manager.
  uint64_t windowEnd{beforeFileOffset};
  uint64_t windowStart{(chunkSize < windowEnd) ? windowEnd - chunkSize : 0};

  // Construct the Manager once and open the file for the first window.
  Manager manager{makeManager()};
  manager.enablePrefetch(false);

  const FileInfo info{manager.start(
    filePath,
    "auto",
    formatterName,
    options,
    windowStart,
    chunkSize,
    0)};

  if (!info.exists)
  {
    return std::nullopt;
  }

  // Step backward through file in chunks, reusing the same Manager. The range walked runs
  // from beforeFileOffset back to the start of the file.
  while (true)
  {
    if (shouldCancel && shouldCancel())
    {
      return std::nullopt;
    }
    if (progress)
    {
      progress(beforeFileOffset - windowEnd, beforeFileOffset);
    }

    std::optional<SearchMatch> lastMatchInWindow{};
    uint64_t firstTrustedOffset{windowStart};
    bool haveTrusted{false};
    bool firstRecord{true};

    // getNext() drains all chunks via its internal loop; one call suffices.
    const FormattedBlockList blocks{manager.getNext()};
    for (const auto& block : blocks)
    {
      for (size_t i{0}; i < block->lines.size(); ++i)
      {
        const FormattedLine line{block->getLine(i)};
        // A failed read: count it. A window is one read, so a failed one has no trusted
        // record and the raw slide below steps over it to the next window back.
        if (line.information.isErrorMessage)
        {
          if (errors != nullptr)
          {
            errors->add(line.information.range());
          }
          continue;
        }

        // A window starting mid-file begins mid-line, so the first record is
        // a synthetic fragment with an untrusted start — searching it can
        // miss matches straddling the window boundary and report wrong line
        // offsets. Skip it: the next window ends exactly at the first trusted
        // record (see the slide below), so the skipped bytes are re-read
        // whole there. At windowStart == 0 the first record is the file's
        // real first line — search it.
        if (firstRecord)
        {
          firstRecord = false;
          if (0 < windowStart)
          {
            continue;
          }
        }
        if (!haveTrusted)
        {
          firstTrustedOffset = line.information.fileOffset;
          haveTrusted = true;
        }

        // Only consider lines strictly before beforeFileOffset.
        if (beforeFileOffset <= line.information.fileOffset)
        {
          continue;
        }

        const size_t pos{findInLine(line.text, effectiveQuery, caseSensitive)};
        if (pos != std::string::npos)
        {
          SearchMatch match{};
          match.lineOffset  = line.information.fileOffset;
          match.lineEnd     = line.information.fileOffset + line.information.fileBytes;
          match.byteStart   = pos;
          match.byteLength  = effectiveQuery.size();
          match.wcharStart  = utf8ToWcharCount(line.text, pos);
          match.wcharLength = utf8ToWcharCount(line.text.substr(pos), effectiveQuery.size());
          lastMatchInWindow = match;
        }
      }
    }

    if (lastMatchInWindow.has_value())
    {
      return lastMatchInWindow;
    }

    // No match in this window. If we already covered the start of file, stop.
    if (windowStart == 0)
    {
      break;
    }

    // Slide so the next window ENDS at this window's first trusted line
    // start: the skipped synthetic head is re-read whole there, and window
    // ends always sit on real line boundaries — no cut tails, no straddle
    // misses. Degenerate window (no trusted record — one giant fragment):
    // raw slide, progress over completeness, same trade as findNext's
    // window-filling-line case.
    windowEnd   = haveTrusted ? firstTrustedOffset : windowStart;
    windowStart = (chunkSize < windowEnd) ? windowEnd - chunkSize : 0;
    manager.restart(windowStart, chunkSize, 0);
  }

  return std::nullopt;
}

std::vector<SearchMatch> SearchEngine::findAll(
  const std::string& filePath,
  const std::string& formatterName,
  const FormatterOptions& options,
  const std::string& query,
  bool caseSensitive,
  const CancelCheck& shouldCancel,
  ReadErrorTally* errors,
  const ProgressReport& progress) const
{
  std::vector<SearchMatch> results;
  if (query.empty())
  {
    return results;
  }

  const std::string effectiveQuery{caseSensitive ? query : toLower(query)};

  Manager manager{makeManager()};
  // Prefetch OFF: one chunk-window per getNext(), mirroring findNext()'s walk.
  // Prefetch would make a single getNext() drain the entire file, holding every
  // formatted block in memory at once — on a multi-GB file that exhausts RAM,
  // and the drain cannot be cancelled (SearchWorker::cancel() joins the worker,
  // freezing the GUI for the duration).
  manager.enablePrefetch(false);

  const FileInfo info{manager.start(filePath, "auto", formatterName, options, 0, 0, 0)};
  if (!info.exists)
  {
    return results;
  }

  uint64_t searchFrom{0};

  while (true)
  {
    if (shouldCancel && shouldCancel())
    {
      results.clear();
      return results;
    }
    if (progress)
    {
      progress(std::min(searchFrom, info.fileSize), info.fileSize);
    }

    const FormattedBlockList blocks{manager.getNext()};
    if (blocks.empty())
    {
      return results;
    }

    uint64_t nextOffset{searchFrom};
    bool reachedEndOfFile{false};
    bool rereadCutLine{false};

    for (const auto& block : blocks)
    {
      for (size_t i{0}; i < block->lines.size(); ++i)
      {
        const FormattedLine line{block->getLine(i)};

        // Skip lines that belong to the re-formatted overlap before searchFrom.
        if (line.information.fileOffset < searchFrom)
        {
          continue;
        }

        // A failed read: count it and carry on past the range it stands for. Manager
        // reads nothing after it, so it is this window's last line.
        if (line.information.isErrorMessage)
        {
          if (errors != nullptr)
          {
            errors->add(line.information.range());
          }
          nextOffset = line.information.nextOffset();
          reachedEndOfFile = reachedEndOfFile || line.information.isEndOfFile;
          continue;
        }

        // A line cut short by the chunk boundary: don't search the fragment
        // (its match would duplicate or truncate the real one) — restart the
        // next window at the line's start so it is re-read whole. When the
        // fragment already fills the entire window (fileOffset == searchFrom,
        // a line longer than a chunk), fall through and search it like
        // findNext() does — advancing is better than never terminating.
        if (line.information.isIncomplete && !line.information.isEndOfFile
            && searchFrom < line.information.fileOffset)
        {
          nextOffset = line.information.fileOffset;
          rereadCutLine = true;
          break;
        }

        const size_t pos{findInLine(line.text, effectiveQuery, caseSensitive)};
        if (pos != std::string::npos)
        {
          SearchMatch match{};
          match.lineOffset  = line.information.fileOffset;
          match.lineEnd     = line.information.fileOffset + line.information.fileBytes;
          match.byteStart   = pos;
          match.byteLength  = effectiveQuery.size();
          match.wcharStart  = utf8ToWcharCount(line.text, pos);
          match.wcharLength = utf8ToWcharCount(line.text.substr(pos), effectiveQuery.size());
          results.push_back(match);
        }

        nextOffset = line.information.nextOffset();
        reachedEndOfFile = reachedEndOfFile || line.information.isEndOfFile;
      }
      if (rereadCutLine)
      {
        break;
      }
    }

    if (reachedEndOfFile || nextOffset <= searchFrom)
    {
      return results;
    }

    searchFrom = nextOffset;
    manager.restart(searchFrom, 0, 0);
  }
}

} // namespace fview
