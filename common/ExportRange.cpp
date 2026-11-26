#include "ExportRange.h"

#include <algorithm>
#include <set>

#include "ChunkWindowWalk.h"
#include "CommandLine.h"
#include "OutputDiagnostic.h"
#include "ReadDirection.h"
#include "SearchEngine.h"  // lineContains: the Find's own matching rule

namespace fview
{

namespace
{
/// The start of the formatted line containing byte @p position: one backward read ending
/// there. Its last line either ends exactly at @p position -- which then starts a line -- or
/// runs on past it, and then that line contains it.
uint64_t lineContaining(Manager& manager, uint64_t position)
{
  if (position == 0)
  {
    return 0;
  }
  manager.restart(position, 0, 1, ReadDirection::Backward);
  std::optional<LineInformation> last{};
  for (const auto& block : manager.getNext())
  {
    for (size_t i{0}; block && i < block->lines.size(); ++i)
    {
      const auto line{block->getLine(i)};
      if (!last || last->fileOffset < line.information.fileOffset)
      {
        last = line.information;
      }
    }
  }
  if (!last || (!last->isIncomplete && last->nextOffset() <= position))
  {
    return position;
  }
  return last->fileOffset;
}

/// The start of the last @p count formatted lines before @p end -- the backend's backward
/// read, which carries on across chunks until it has them or reaches the start of the file.
uint64_t startOfLinesBefore(Manager& manager, uint64_t end, size_t count)
{
  if (end == 0 || count == 0)
  {
    return end;
  }
  manager.restart(end, 0, count, ReadDirection::Backward);
  std::set<uint64_t> starts{};
  for (const auto& block : manager.getNext())
  {
    for (size_t i{0}; block && i < block->lines.size(); ++i)
    {
      const auto line{block->getLine(i)};
      if (line.information.fileOffset < end)
      {
        starts.insert(line.information.fileOffset);
      }
    }
  }
  if (starts.empty())
  {
    return end;
  }
  if (starts.size() <= count)
  {
    return *starts.begin();
  }
  return *std::next(starts.begin(), static_cast<std::ptrdiff_t>(starts.size() - count));
}

/// The start of formatted line @p number, counting from 1 at the top -- a walk as far as that
/// line, which whoever asked for line 1,234,567 asked for. Past the last line: @p fileSize,
/// with @p seen how many lines there are.
uint64_t startOfLine(Manager& manager, uint64_t number, uint64_t fileSize,
                     const std::function<bool()>& shouldStop, uint64_t& seen)
{
  seen = 0;
  if (number <= 1)
  {
    return 0;
  }
  std::optional<uint64_t> found{};
  manager.restart(0, 0, 0);
  (void)walkChunkWindows(
    manager, 0,
    std::function<bool()>{[&] { return found.has_value() || (shouldStop && shouldStop()); }},
    [&](const FormattedLine& line)
    {
      if (!found && ++seen == number)
      {
        found = line.information.fileOffset;
      }
    });
  return found.value_or(fileSize);
}

/// The first line at or after @p from containing @p text, or nullopt.
std::optional<uint64_t> findFrom(Manager& manager, uint64_t from, const std::string& text,
                                 bool matchCase, const std::function<bool()>& shouldStop,
                                 ReadErrorTally& readErrors)
{
  std::optional<uint64_t> found{};
  manager.restart(from, 0, 0);
  (void)walkChunkWindows(
    manager, from,
    std::function<bool()>{[&] { return found.has_value() || (shouldStop && shouldStop()); }},
    [&](const FormattedLine& line)
    {
      if (line.information.isErrorMessage)
      {
        readErrors.add(line.information.range());
      }
      else if (lineContains(line.text, text, matchCase))
      {
        found = line.information.fileOffset;
      }
    });
  return found;
}
}  // namespace

StartResult findStart(Manager& manager, const ExportRange& range, const std::function<bool()>& shouldStop)
{
  StartResult result{};
  // One chunk-window per read: memory stays one chunk at any file size.
  manager.enablePrefetch(false);
  const uint64_t fileSize{manager.info().fileSize};

  // By line or by byte...
  uint64_t start{0};
  if (range.line != 0)
  {
    start = range.lineFromEnd ? startOfLinesBefore(manager, fileSize, range.line)
                              : startOfLine(manager, range.line, fileSize, shouldStop, result.linesInFile);
    result.startPastEnd = !range.lineFromEnd && fileSize <= start;
  }
  else
  {
    start = lineContaining(manager, range.positionFromEnd
                                      ? (range.position < fileSize ? fileSize - range.position : 0)
                                      : std::min(range.position, fileSize));
    result.startPastEnd = !range.positionFromEnd && range.position != 0 && fileSize <= range.position;
  }
  result.start = start;  // where the find starts, should it find nothing
  // Asked for what is not there: nothing to write, and a script must be able to tell that from
  // an empty line -- exit code 1, as for a find that finds nothing.
  if (result.startPastEnd)
  {
    result.found = false;
    return result;
  }

  // ...then on to a match...
  if (!range.find.empty())
  {
    ReadErrorTally findErrors{};
    const auto match{findFrom(manager, start, range.find, range.matchCase, shouldStop, findErrors)};
    if (shouldStop && shouldStop())
    {
      result.stopped = true;
      return result;
    }
    if (!match)
    {
      result.found = false;
      result.readErrors = findErrors;
      return result;
    }
    result.foundAt = match;
    start = *match;
  }
  // ...then up, from whichever start it is.
  result.start = startOfLinesBefore(manager, start, range.before);
  return result;
}

ExportRange rangeFrom(const CommandLine& commandLine)
{
  ExportRange range{};
  range.position = commandLine.position;
  range.positionFromEnd = commandLine.positionFromEnd;
  range.line = commandLine.line;
  range.lineFromEnd = commandLine.lineFromEnd;
  range.find = commandLine.find;
  range.before = commandLine.before;
  range.matching = commandLine.matching;
  range.matchCase = commandLine.matchCase;
  range.count = commandLine.count;
  range.bytes = commandLine.bytes;
  return range;
}

bool asksForStart(const ExportRange& range)
{
  return range.line != 0 || range.position != 0 || !range.find.empty() || range.before != 0;
}

std::string describeStart(const ExportRange& range)
{
  if (range.line != 0)
  {
    return "line " + std::string{range.lineFromEnd ? "-" : ""} + std::to_string(range.line);
  }
  if (range.position != 0)
  {
    return "position " + std::string{range.positionFromEnd ? "-" : ""} + std::to_string(range.position);
  }
  return {};
}

std::string startPastEndText(const ExportRange& range, const StartResult& start, uint64_t fileSize)
{
  return describeStart(range) + " is past the end ("
         + (range.line != 0 ? std::to_string(start.linesInFile) + " lines" : std::to_string(fileSize) + " bytes")
         + ")";
}

ExportRange bookmarkedRange(const Bookmarks& bookmarks)
{
  ExportRange range{};
  range.bookmarks = bookmarks;
  const auto [first, hasFirst]{bookmarks.first()};
  const auto [last, hasLast]{bookmarks.last()};
  if (hasFirst && hasLast)
  {
    // A mark is its line's start, so the walk starts at the first marked line, and the byte
    // limit -- tested on where a line starts -- stops it after the last.
    range.position = first;
    range.bytes = last - first + 1;
  }
  return range;
}

ExportResult exportRange(Manager& manager, const ExportRange& range, std::ostream& out,
                         const std::function<bool()>& shouldStop,
                         const std::function<void(uint64_t done, uint64_t total)>& progress)
{
  ExportResult result{};
  const uint64_t fileSize{manager.info().fileSize};
  if (range.bookmarks && range.bookmarks->count() == 0)
  {
    result.found = false;
    return result;
  }

  // 1. Start: by line or by byte, then on to a match, then up.
  const StartResult begin{findStart(manager, range, shouldStop)};
  result.start = begin.start;
  result.foundAt = begin.foundAt;
  result.found = begin.found;
  result.startPastEnd = begin.startPastEnd;
  result.linesInFile = begin.linesInFile;
  result.stopped = begin.stopped;
  if (begin.stopped || !begin.found)
  {
    result.readErrors = begin.readErrors;
    return result;
  }
  const uint64_t start{begin.start};

  // 2 and 3. Filter and limit, writing as it goes.
  const uint64_t limitEnd{range.bytes != 0 ? start + range.bytes : 0};
  const uint64_t total{(limitEnd != 0 ? std::min(limitEnd, fileSize) : fileSize) - std::min(start, fileSize)};
  OutputDiagnostic diag;
  size_t matched{0};
  bool done{false};

  manager.restart(start, 0, 0);
  const WalkEnd ended{walkChunkWindows(
    manager, start,
    std::function<bool()>{[&] { return done || (shouldStop && shouldStop()); }},
    [&](const FormattedLine& line)
    {
      // Whole lines are the unit: a line straddling the byte limit is written complete, so
      // the test is on where it starts.
      if ((limitEnd != 0 && limitEnd <= line.information.fileOffset)
          || (range.count != 0 && range.count <= result.linesWritten))
      {
        done = true;
        return;
      }
      if (!diag.checkLine(line.information, "export"))
      {
        return;
      }

      if (range.bookmarks
          && !range.bookmarks->isBookmarked(line.information.fileOffset, line.information.nextOffset()))
      {
        return;
      }
      if (line.information.isErrorMessage)
      {
        result.readErrors.add(line.information.range());
        out << "ERROR: ";
      }
      else if (!range.matching.empty())
      {
        if (!lineContains(line.text, range.matching, range.matchCase))
        {
          return;
        }
        ++matched;
      }
      out << line.text << '\n';
      if (out.fail())
      {
        result.error = "write failed";
        done = true;
        return;
      }
      ++result.linesWritten;

      if (progress)
      {
        progress(std::min(line.information.nextOffset() - start, total), total);
      }
    })};

  diag.summarize("export");
  result.stopped = ended == WalkEnd::Stopped && !done;
  if (!range.matching.empty() && matched == 0)
  {
    result.found = false;
  }
  return result;
}

}  // namespace fview
