// The export walk (common/ExportRange.h) and the memory reader it is tested through
// (common/MemoryChunkReader.h). Wholly in
// memory -- input from a string, output to a string, no temporary files.

#include <gtest/gtest.h>

#include <algorithm>
#include <cstdio>
#include <memory>
#include <sstream>
#include <string>

#include "ExportRange.h"
#include "FaultInjectingChunkReader.h"
#include "Manager.h"
#include "MemoryChunkReader.h"

using namespace fview;

namespace
{
constexpr size_t LINE_COUNT{2000};
constexpr uint64_t LINE_BYTES{10};  // "line 0042\n"

std::string numberedLines(size_t count = LINE_COUNT)
{
  std::string text{};
  char line[32]{};
  for (size_t i{0}; i < count; ++i)
  {
    std::snprintf(line, sizeof(line), "line %04zu\n", i);
    text += line;
  }
  return text;
}

/// The lines [first, first + count) of numberedLines(), as the export writes them.
std::string linesFrom(size_t first, size_t count)
{
  return numberedLines().substr(first * LINE_BYTES, count * LINE_BYTES);
}

/// A Manager reading @p content from memory, already started, as exportRange() expects.
Manager startedOn(const std::string& content, std::vector<uint64_t> faults = {})
{
  auto buffer{std::make_shared<const std::string>(content)};
  Manager manager{[buffer, faults](const std::string&) -> std::unique_ptr<ChunkReader>
                  {
                    auto reader{std::make_unique<MemoryChunkReader>(buffer)};
                    if (faults.empty())
                    {
                      return reader;
                    }
                    return std::make_unique<FaultInjectingChunkReader>(std::move(reader), faults);
                  }};
  (void)manager.start("memory", "file", "text", {}, 0, 0, 0);
  return manager;
}

ExportResult run(const ExportRange& range, std::string& output, const std::string& content = numberedLines())
{
  Manager manager{startedOn(content)};
  std::ostringstream out{};
  const ExportResult result{exportRange(manager, range, out)};
  output = out.str();
  return result;
}
}  // namespace

// --- MemoryChunkReader --------------------------------------------------------------------

TEST(MemoryChunkReaderTests, ReadsForwardAndBackward_WithTheDiskReadersRules)
{
  MemoryChunkReader reader{std::make_shared<const std::string>("0123456789")};
  EXPECT_EQ(10U, reader.open("ignored", 0).fileSize);

  const auto forward{reader.read(4, 3, false)};
  EXPECT_EQ(3U, forward->descriptor.fileOffset);
  EXPECT_EQ("3456", std::string(forward->data.begin(), forward->data.end()));
  EXPECT_FALSE(forward->descriptor.isLastChunk);

  const auto backward{reader.read(4, 3, true)};
  EXPECT_EQ(0U, backward->descriptor.fileOffset) << "shortened at the start, never past position";
  EXPECT_EQ("012", std::string(backward->data.begin(), backward->data.end()));
  EXPECT_TRUE(backward->descriptor.readBackward);

  const auto atEnd{reader.read(4, 99, false)};
  EXPECT_EQ("6789", std::string(atEnd->data.begin(), atEnd->data.end())) << "a position past the end reads the last chunk";
  EXPECT_TRUE(atEnd->descriptor.isLastChunk);
}

TEST(MemoryChunkReaderTests, ReadersShareTheBufferWithoutSharingAPosition)
{
  const auto buffer{std::make_shared<const std::string>("abcdef")};
  MemoryChunkReader one{buffer};
  MemoryChunkReader two{buffer};
  (void)one.open("", 0);
  (void)two.open("", 4);
  auto text = [](const ChunkPtr& chunk) { return std::string(chunk->data.begin(), chunk->data.end()); };
  EXPECT_EQ("ef", text(two.read(2)));
  EXPECT_EQ("ab", text(one.read(2))) << "reading the second did not move the first";
  EXPECT_EQ("cd", text(one.read(2)));
}

// --- exportRange --------------------------------------------------------------------------

// The whole input, unchanged: the export writes each line's text and "\n", across every
// chunk boundary (4 KB in Debug, so this crosses several).
TEST(ExportRangeTests, NoRange_WritesTheWholeInputUnchanged)
{
  std::string output{};
  const ExportResult result{run({}, output)};
  EXPECT_EQ(numberedLines(), output);
  EXPECT_EQ(LINE_COUNT, result.linesWritten);
  EXPECT_TRUE(result.found);
}

// 1. Start: the line containing the byte, as the GUI's Go To.
TEST(ExportRangeTests, Position_StartsAtTheLineContainingIt)
{
  std::string output{};
  (void)run({.position = 1234 * LINE_BYTES + 6, .count = 3}, output);
  EXPECT_EQ(linesFrom(1234, 3), output) << "mid-line";

  (void)run({.position = 1234 * LINE_BYTES, .count = 3}, output);
  EXPECT_EQ(linesFrom(1234, 3), output) << "on a line's first byte";

  const ExportResult pastEnd{run({.position = 99999999}, output)};
  EXPECT_EQ("", output) << "past the end: nothing";
  EXPECT_TRUE(pastEnd.startPastEnd);
  EXPECT_FALSE(pastEnd.found) << "asked for what is not there: exit code 1";

  (void)run({.position = 3 * LINE_BYTES - 4, .positionFromEnd = true}, output);
  EXPECT_EQ(linesFrom(LINE_COUNT - 3, 3), output) << "from the end: the line containing that byte, on";
}

// 1. Start, by formatted line: from 1 at the top, or back from the end.
TEST(ExportRangeTests, Line_FromTheTop_OrTheEnd)
{
  std::string output{};
  (void)run({.line = 5, .lineFromEnd = true}, output);
  EXPECT_EQ(linesFrom(LINE_COUNT - 5, 5), output) << "-5: the last five";

  (void)run({.line = 999999, .lineFromEnd = true}, output);
  EXPECT_EQ(numberedLines(), output) << "more than there are: the whole input";

  (void)run({.line = 1235, .count = 2}, output);
  EXPECT_EQ(linesFrom(1234, 2), output) << "line 1,235 is the one numbered 1234: lines count from 1";

  (void)run({.line = 1, .count = 1}, output);
  EXPECT_EQ(linesFrom(0, 1), output);

  ExportResult result{run({.line = LINE_COUNT + 1}, output)};
  EXPECT_EQ("", output) << "past the last line: nothing";
  EXPECT_TRUE(result.startPastEnd);
  EXPECT_FALSE(result.found) << "asked for what is not there: exit code 1";
  EXPECT_EQ(LINE_COUNT, result.linesInFile);

  result = run({.line = LINE_COUNT, .count = 1}, output);
  EXPECT_EQ(linesFrom(LINE_COUNT - 1, 1), output) << "the last line is there";
  EXPECT_FALSE(result.startPastEnd);

  result = run({}, output, "");
  EXPECT_FALSE(result.startPastEnd) << "an empty file, nothing asked: not past anything";
  EXPECT_TRUE(result.found);
}

// --before moves any start up, not only a found one; a start never limits.
TEST(ExportRangeTests, Before_FromAnyStart)
{
  std::string output{};
  (void)run({.position = 1234 * LINE_BYTES + 6, .before = 2, .count = 3}, output);
  EXPECT_EQ(linesFrom(1232, 3), output) << "two lines of lead-up to the line at that byte";

  (void)run({.line = 3, .before = 10, .count = 1}, output);
  EXPECT_EQ(linesFrom(0, 1), output) << "no further up than the top";

  const ExportResult result{run({.line = 1000, .lineFromEnd = true, .find = "line 1500"}, output)};
  EXPECT_EQ(linesFrom(1500, LINE_COUNT - 1500), output)
    << "from the match to the end of the file, not to the end of those 1,000 lines";
  EXPECT_EQ(1500 * LINE_BYTES, result.foundAt.value_or(0));
}

// 2. Find: from the start, the first line containing the text; `before` lines above it.
TEST(ExportRangeTests, Find_StartsAtTheMatch_OrBeforeIt)
{
  std::string output{};
  ExportResult result{run({.find = "line 1500", .count = 2}, output)};
  EXPECT_TRUE(result.found);
  EXPECT_EQ(linesFrom(1500, 2), output);

  (void)run({.find = "line 1500", .before = 3, .count = 5}, output);
  EXPECT_EQ(linesFrom(1497, 5), output);

  (void)run({.position = 1600 * LINE_BYTES, .find = "line 15"}, output);
  EXPECT_EQ("", output) << "the find starts at the start: line 15xx is behind it";

  result = run({.find = "LINE 1500", .matchCase = true}, output);
  EXPECT_FALSE(result.found);
  EXPECT_EQ("", output) << "nothing written when nothing is found";
  result = run({.find = "LINE 1500", .count = 1}, output);
  EXPECT_EQ(linesFrom(1500, 1), output) << "case-insensitive unless asked";
}

// 3. Filter: only the lines containing the text, after formatting.
TEST(ExportRangeTests, Matching_WritesOnlyMatchingLines)
{
  std::string output{};
  ExportResult result{run({.matching = "99"}, output)};
  // line 0099, 0199, ..., 1999 (20), line 0990-0999 and 1990-1999 (20, two already counted)
  EXPECT_EQ(38U, result.linesWritten);
  EXPECT_NE(std::string::npos, output.find("line 0099\n"));
  EXPECT_EQ(std::string::npos, output.find("line 0098\n"));

  result = run({.matching = "zebra"}, output);
  EXPECT_FALSE(result.found);
  EXPECT_EQ(0U, result.linesWritten);
}

// 4. Limit: lines written, or bytes past the first line -- whole lines either way.
TEST(ExportRangeTests, Limits_LinesAndBytes)
{
  std::string output{};
  (void)run({.position = 100 * LINE_BYTES, .count = 4}, output);
  EXPECT_EQ(linesFrom(100, 4), output);

  (void)run({.position = 100 * LINE_BYTES, .bytes = 25}, output);
  EXPECT_EQ(linesFrom(100, 3), output) << "lines starting within 25 bytes: 100, 101, 102";

  (void)run({.matching = "1", .count = 2}, output);
  EXPECT_EQ("line 0001\nline 0010\n", output) << "the limit counts lines written, after the filter";
}

TEST(ExportRangeTests, Stop_EndsTheWalk)
{
  Manager manager{startedOn(numberedLines())};
  std::ostringstream out{};
  size_t calls{0};
  const ExportResult result{exportRange(manager, {}, out, [&calls] { return 100 < ++calls; })};
  EXPECT_TRUE(result.stopped);
  EXPECT_LT(result.linesWritten, LINE_COUNT);
}

TEST(ExportRangeTests, Progress_RunsToTheRangesEnd)
{
  Manager manager{startedOn(numberedLines())};
  std::ostringstream out{};
  uint64_t lastDone{0};
  uint64_t lastTotal{0};
  (void)exportRange(manager, {.position = 1000 * LINE_BYTES}, out, {},
                    [&](uint64_t done, uint64_t total) { lastDone = done; lastTotal = total; });
  EXPECT_EQ(1000 * LINE_BYTES, lastTotal);
  EXPECT_EQ(lastTotal, lastDone);
}

// A failed read is one "ERROR: " line in its place, and the export carries on past it.
TEST(ExportRangeTests, ReadError_IsAnErrorLine_AndTheExportCarriesOn)
{
  // Three chunks in either build (4 KB Debug, 4 MB Release), so the fault in the second has
  // readable data on both sides of it -- in memory, so a 12 MB input costs nothing.
  std::string content{};
  char line[32]{};
  for (size_t i{0}; content.size() < 3 * Manager::DEFAULT_CHUNK_SIZE; ++i)
  {
    std::snprintf(line, sizeof(line), "line %09zu\n", i);
    content += line;
  }
  const std::string lastLine{content.substr(content.rfind("line "))};

  Manager manager{startedOn(content, {Manager::DEFAULT_CHUNK_SIZE + 5})};
  std::ostringstream out{};
  const ExportResult result{exportRange(manager, {.matching = "line"}, out)};
  const std::string output{out.str()};
  EXPECT_EQ(1U, result.readErrors.count);
  EXPECT_NE(std::string::npos, output.find("ERROR: ")) << "written even under a filter";
  EXPECT_NE(std::string::npos, output.find(lastLine)) << "and on to the end";
}

// --- Bookmarked lines ---------------------------------------------------------------------

namespace
{
/// Records the far end of every read, so a test can say what was never read.
class RecordingChunkReader : public ChunkReader
{
public:
  RecordingChunkReader(std::unique_ptr<ChunkReader> inner, std::shared_ptr<uint64_t> farthest)
      : _inner{std::move(inner)}, _farthest{std::move(farthest)}
  {
  }
  FileInfo open(const std::string& filePath, uint64_t position = 0) override
  {
    return _inner->open(filePath, position);
  }
  ChunkPtr read(size_t chunkSize) override
  {
    return note(_inner->read(chunkSize));
  }
  ChunkPtr read(size_t chunkSize, uint64_t position, bool readBackward = false) override
  {
    return note(_inner->read(chunkSize, position, readBackward));
  }
  FileInfo info() override
  {
    return _inner->info();
  }
  void close() override
  {
    _inner->close();
  }

private:
  ChunkPtr note(ChunkPtr chunk)
  {
    if (chunk)
    {
      *_farthest = std::max(*_farthest, chunk->descriptor.fileOffset + chunk->data.size());
    }
    return chunk;
  }
  std::unique_ptr<ChunkReader> _inner{};
  std::shared_ptr<uint64_t> _farthest{};
};

/// Three chunks of "line 000000042\n" in either build.
std::string threeChunks()
{
  std::string content{};
  char line[32]{};
  for (size_t i{0}; content.size() < 3 * Manager::DEFAULT_CHUNK_SIZE; ++i)
  {
    std::snprintf(line, sizeof(line), "line %09zu\n", i);
    content += line;
  }
  return content;
}
constexpr uint64_t LONG_LINE_BYTES{15};
}  // namespace

TEST(ExportRangeTests, Bookmarks_WriteOnlyTheMarkedLines)
{
  Bookmarks bookmarks{};
  (void)bookmarks.set(3 * LINE_BYTES);
  (void)bookmarks.set(7 * LINE_BYTES + 4);  // inside line 7: a mark anywhere in a line marks it
  (void)bookmarks.set(1500 * LINE_BYTES);

  std::string output{};
  const ExportResult result{run(bookmarkedRange(bookmarks), output)};
  EXPECT_EQ(linesFrom(3, 1) + linesFrom(7, 1) + linesFrom(1500, 1), output);
  EXPECT_EQ(3U, result.linesWritten);
  EXPECT_EQ(3 * LINE_BYTES, result.start);
}

TEST(ExportRangeTests, Bookmarks_NoneWritesNothing)
{
  std::string output{};
  const ExportResult result{run(bookmarkedRange(Bookmarks{}), output)};
  EXPECT_TRUE(output.empty());
  EXPECT_FALSE(result.found);
}

TEST(ExportRangeTests, Bookmarks_NothingPastTheLastMarkIsRead)
{
  const std::string content{threeChunks()};
  auto buffer{std::make_shared<const std::string>(content)};
  auto farthest{std::make_shared<uint64_t>(0)};
  Manager manager{[buffer, farthest](const std::string&) -> std::unique_ptr<ChunkReader>
                  { return std::make_unique<RecordingChunkReader>(std::make_unique<MemoryChunkReader>(buffer), farthest); }};
  (void)manager.start("memory", "file", "text", {}, 0, 0, 0);
  *farthest = 0;  // what start() read is not the export's

  Bookmarks bookmarks{};
  (void)bookmarks.set(2 * LONG_LINE_BYTES);
  (void)bookmarks.set(10 * LONG_LINE_BYTES);
  std::ostringstream out{};
  const ExportResult result{exportRange(manager, bookmarkedRange(bookmarks), out)};

  EXPECT_EQ(content.substr(2 * LONG_LINE_BYTES, LONG_LINE_BYTES) + content.substr(10 * LONG_LINE_BYTES, LONG_LINE_BYTES),
            out.str());
  EXPECT_EQ(2U, result.linesWritten);
  // One window, read from the first mark: the walk stopped there instead of going on to the
  // second and third chunks.
  EXPECT_LE(*farthest, 2 * LONG_LINE_BYTES + Manager::DEFAULT_CHUNK_SIZE);
}

TEST(ExportRangeTests, Bookmarks_AnErrorLineIsWrittenOnlyWhereItHidesAMark)
{
  // The fault fails the read that covers it, in the second chunk: one mark inside that
  // range and one on each side of it.
  const std::string content{threeChunks()};
  const uint64_t chunk{Manager::DEFAULT_CHUNK_SIZE};
  const uint64_t firstLine{0};
  const uint64_t hidden{chunk + 5 * LONG_LINE_BYTES};
  const uint64_t lastWhole{(content.size() / LONG_LINE_BYTES - 1) * LONG_LINE_BYTES};  // the file's last line

  Bookmarks bookmarks{};
  (void)bookmarks.set(firstLine);
  (void)bookmarks.set(hidden);
  (void)bookmarks.set(lastWhole);

  Manager manager{startedOn(content, {chunk + 5})};
  std::ostringstream out{};
  const ExportResult result{exportRange(manager, bookmarkedRange(bookmarks), out)};
  const std::string output{out.str()};

  EXPECT_EQ(0U, output.find(content.substr(0, LONG_LINE_BYTES))) << "the first mark, first";
  EXPECT_NE(std::string::npos, output.find("ERROR: ")) << "the hidden mark's error line";
  EXPECT_NE(std::string::npos, output.find(content.substr(lastWhole, LONG_LINE_BYTES))) << "the last mark";
  EXPECT_EQ(1U, result.readErrors.count);
  EXPECT_EQ(3U, result.linesWritten);

  // Without a mark inside the failed range, no error line at all.
  Bookmarks around{};
  (void)around.set(firstLine);
  (void)around.set(lastWhole);
  Manager again{startedOn(content, {chunk + 5})};
  std::ostringstream out2{};
  const ExportResult quiet{exportRange(again, bookmarkedRange(around), out2)};
  EXPECT_EQ(std::string::npos, out2.str().find("ERROR: "));
  EXPECT_EQ(0U, quiet.readErrors.count);
  EXPECT_EQ(2U, quiet.linesWritten);
}
