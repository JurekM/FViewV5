// A failed read becomes one error line that takes the place of exactly the bytes that
// read asked for, in either direction, and is the file's last line only when that range
// reaches the end of the file. These tests hold the readers, the formatters and the line
// cache to that, using FaultInjectingChunkReader to fail reads on demand.

#include <gtest/gtest.h>
#include <algorithm>
#include <filesystem>
#include <fstream>
#include <memory>
#include <string>
#include <vector>

#include "Chunk.h"
#include "DiskChunkReader.h"
#include "FaultInjectingChunkReader.h"
#include "FormattedData.h"
#include "Formatter.h"
#include "LineCache.h"
#include "Manager.h"
#include "ReadErrorTally.h"

using namespace fview;

namespace
{
constexpr uint64_t CHUNK{Manager::DEFAULT_CHUNK_SIZE};

Manager makeFaultingManager(uint64_t failAtOffset, FaultReach reach = FaultReach::Covering)
{
  return Manager{[failAtOffset, reach](const std::string&) -> std::unique_ptr<ChunkReader>
                 {
                   return std::make_unique<FaultInjectingChunkReader>(
                     std::make_unique<DiskChunkReader>(), failAtOffset, reach);
                 }};
}

/// The one error line among @p blocks; fails the test if there is not exactly one.
LineInformation onlyErrorLine(const FormattedBlockList& blocks)
{
  LineInformation found{};
  size_t count{0};
  for (const auto& block : blocks)
  {
    for (size_t i{0}; i < block->lines.size(); ++i)
    {
      if (const auto line{block->getLine(i)}; line.information.isErrorMessage)
      {
        found = line.information;
        ++count;
      }
    }
  }
  EXPECT_EQ(1U, count) << "expected exactly one error line";
  return found;
}

/// As both GUIs do: one read's blocks in one call.
void addAll(LineCacheT<char>& cache, const FormattedBlockList& blocks)
{
  cache.addBlocks(blocks);
}

/// Every line in the cache follows the previous one with no gap or overlap.
/// @returns how many of them are error lines.
size_t expectContiguous(const LineCacheT<char>& cache)
{
  size_t errorLines{0};
  bool first{true};
  uint64_t coveredUpTo{0};
  for (auto iter{cache.begin()}; iter.valid(); ++iter)
  {
    const auto line{*iter};
    if (!first)
    {
      EXPECT_EQ(coveredUpTo, line.information.fileOffset);
    }
    first = false;
    coveredUpTo = line.information.nextOffset();
    errorLines += line.information.isErrorMessage ? 1 : 0;
  }
  return errorLines;
}

class ReadErrorTests : public ::testing::Test
{
protected:
  void SetUp() override
  {
    {
      std::ofstream file(_path, std::ios::binary);
      unsigned line{0};
      while (static_cast<uint64_t>(file.tellp()) <= 4 * CHUNK)
      {
        file << "Line " << ++line << " with content to make it longer - padding here\n";
      }
    }
    _fileSize = std::filesystem::file_size(_path);
  }

  void TearDown() override
  {
    std::filesystem::remove(_path);
  }

  std::string _path{"read_error_test.txt"};
  uint64_t _fileSize{0};
};

}  // namespace

TEST(SetErrorExtentTests, CoversExactlyTheRequestedRange)
{
  ChunkDescriptor descriptor{};
  setErrorExtent(descriptor, 100, 50, 1000);
  EXPECT_EQ(100U, descriptor.errorStart);
  EXPECT_EQ(150U, descriptor.errorEnd);
  EXPECT_FALSE(descriptor.isLastChunk);
}

TEST(SetErrorExtentTests, ReachingEndOfFile_IsTheLastChunk)
{
  ChunkDescriptor descriptor{};
  setErrorExtent(descriptor, 900, 200, 1000);
  EXPECT_EQ(900U, descriptor.errorStart);
  EXPECT_EQ(1000U, descriptor.errorEnd);
  EXPECT_TRUE(descriptor.isLastChunk);
}

TEST(SetErrorExtentTests, StartPastEndOfFile_IsAnEmptyRangeAtTheEnd)
{
  ChunkDescriptor descriptor{};
  setErrorExtent(descriptor, 5000, 10, 1000);
  EXPECT_EQ(1000U, descriptor.errorStart);
  EXPECT_EQ(1000U, descriptor.errorEnd);
  EXPECT_TRUE(descriptor.isLastChunk);
}

namespace
{

// The injector itself. Reads are half-open, so
// 1000 bytes at 7000 end at 7999 and do not touch a fault at 8000.
class FaultInjectorTests : public ReadErrorTests
{
protected:
  /// Whether reading [start, start + bytes) through @p reader fails.
  static bool fails(FaultInjectingChunkReader& reader, uint64_t start, size_t bytes)
  {
    const auto chunk{reader.read(bytes, start)};
    return chunk && chunk->descriptor.isError;
  }

  std::unique_ptr<FaultInjectingChunkReader> open(std::vector<uint64_t> faults,
                                                  FaultReach reach = FaultReach::Covering)
  {
    auto reader{std::make_unique<FaultInjectingChunkReader>(std::make_unique<DiskChunkReader>(),
                                                            std::move(faults), reach)};
    EXPECT_TRUE(reader->open(_path).exists);
    return reader;
  }
};

}  // namespace

TEST_F(FaultInjectorTests, Covering_FailsOnlyTheReadsThatCoverTheFault)
{
  ASSERT_LT(9000U, _fileSize);
  auto reader{open({8000})};
  EXPECT_FALSE(fails(*reader, 6000, 1000));
  EXPECT_FALSE(fails(*reader, 7000, 1000)) << "7000-7999 does not include 8000";
  EXPECT_TRUE(fails(*reader, 7000, 1001));
  EXPECT_TRUE(fails(*reader, 7500, 1000));
  EXPECT_TRUE(fails(*reader, 8000, 1000));
  EXPECT_FALSE(fails(*reader, 8001, 999)) << "a read past a bad sector succeeds";
  EXPECT_EQ(3U, reader->faultsInjected());
}

TEST_F(FaultInjectorTests, FromFirstFault_AlsoFailsEveryReadAfterIt)
{
  auto reader{open({8000}, FaultReach::FromFirstFault)};
  EXPECT_FALSE(fails(*reader, 6000, 1000));
  EXPECT_TRUE(fails(*reader, 8000, 1000));
  EXPECT_TRUE(fails(*reader, 8001, 999)) << "a dead device fails everything after the fault";
}

TEST_F(FaultInjectorTests, SeveralFaults_EachFailsItsOwnReads)
{
  auto reader{open({9000, 3000})};
  EXPECT_TRUE(fails(*reader, 2500, 1000));
  EXPECT_FALSE(fails(*reader, 4000, 1000));
  EXPECT_TRUE(fails(*reader, 8500, 1000));
  EXPECT_FALSE(fails(*reader, 9001, 999));
}

TEST_F(FaultInjectorTests, Healed_NothingFailsUntilUnhealed)
{
  auto reader{open({8000})};
  FaultInjectingChunkReader::setHealed(true);
  const bool failedWhileHealed{fails(*reader, 7500, 1000)};
  FaultInjectingChunkReader::setHealed(false);  // process-wide: restore before asserting
  EXPECT_FALSE(failedWhileHealed);
  EXPECT_TRUE(fails(*reader, 7500, 1000));
}

TEST(ParseFaultOffsetsTests, ListOfDecimalOffsets)
{
  EXPECT_EQ((std::vector<uint64_t>{8000}), parseFaultOffsets("8000"));
  EXPECT_EQ((std::vector<uint64_t>{8000, 50000, 0}), parseFaultOffsets("8000,50000,0"));
  EXPECT_EQ((std::vector<uint64_t>{18446744073709551615ULL}), parseFaultOffsets("18446744073709551615"));
}

TEST(ParseFaultOffsetsTests, AnythingElse_IsRejectedWhole)
{
  for (const char* text : {"", ",", "8000,", ",8000", "8000,,9000", "0x1F40", "-1", "8000 ", "8 KB", "18446744073709551616"})
  {
    EXPECT_FALSE(parseFaultOffsets(text).has_value()) << "'" << text << "'";
  }
}

// As the GUI shows it: the fault at 8000 failed [0x1EDF, 0x2EDF).
TEST(ReadErrorTextTests, SaysWhereHowMuchAndWhy)
{
  ChunkDescriptor descriptor{};
  descriptor.isError = true;
  descriptor.errorStart = 0x1EDF;
  descriptor.errorEnd = 0x2EDF;
  descriptor.errorMessage = "Injected read error at offset 8000";
  EXPECT_EQ("Read error at 7.7 KB\xE2\x80\x93" "11.7 KB (4.0 KB): Injected read error at offset 8000",
            Formatter::readErrorText(descriptor));
}

TEST_F(ReadErrorTests, TheErrorLineIsReadErrorText)
{
  const uint64_t readAt{2 * CHUNK};
  Manager manager{makeFaultingManager(readAt + CHUNK / 2)};
  ASSERT_TRUE(manager.start(_path, "auto", "text", {}, readAt, 0, 0).exists);
  for (const auto& block : manager.getNext())
  {
    for (size_t i{0}; i < block->lines.size(); ++i)
    {
      if (const auto line{block->getLine(i)}; line.information.isErrorMessage)
      {
        EXPECT_EQ(0U, line.text.find("Read error at ")) << line.text;
        EXPECT_NE(std::string_view::npos, line.text.find("Injected read error")) << line.text;
      }
    }
  }
}

TEST(ReadErrorTallyTests, CountsBytesAndKeepsTheLowestRange)
{
  ReadErrorTally tally{};
  EXPECT_FALSE(tally.any());

  // As a backward Find meets them: the nearest first.
  tally.add({.start = 49152, .next = 53248});
  tally.add({.start = 7903, .next = 11999});
  tally.add({.start = 90000, .next = 94096});

  EXPECT_TRUE(tally.any());
  EXPECT_EQ(3U, tally.count);
  EXPECT_EQ(7903U, tally.first.start) << "first means lowest in the file, not first met";
  EXPECT_EQ(11999U, tally.first.next);
  EXPECT_EQ(3U * 4096U, tally.bytes);
}

TEST_F(ReadErrorTests, ForwardReadError_ErrorLineCoversThatReadOnly)
{
  const uint64_t readAt{2 * CHUNK};
  Manager manager{makeFaultingManager(readAt + CHUNK / 2)};
  ASSERT_TRUE(manager.start(_path, "auto", "text", {}, readAt, 0, 0).exists);

  const auto error{onlyErrorLine(manager.getNext())};
  EXPECT_EQ(readAt, error.fileOffset);
  EXPECT_EQ(readAt + CHUNK, error.nextOffset());
  EXPECT_FALSE(error.isEndOfFile);
}

TEST_F(ReadErrorTests, BackwardReadError_ErrorLineCoversThatReadOnly)
{
  const uint64_t readEnd{3 * CHUNK};
  Manager manager{makeFaultingManager(readEnd - CHUNK / 2)};
  ASSERT_TRUE(manager.start(_path, "auto", "text", {}, 0, 0, 0).exists);
  (void)manager.getNext();  // the first chunk, well before the fault

  manager.restart(readEnd, 0, 1, ReadDirection::Backward);
  const auto error{onlyErrorLine(manager.getNext())};
  EXPECT_EQ(readEnd - CHUNK, error.fileOffset);
  EXPECT_EQ(readEnd, error.nextOffset());
  EXPECT_FALSE(error.isEndOfFile);
}

// The display's case: everything before the failure is cached, then the failed read
// arrives and has to take its place after the last good line -- including when the
// previous chunk ended in a cut line, whose re-read is the read that fails.
TEST_F(ReadErrorTests, ForwardError_JoinsTheLineCacheAfterTheLastGoodLine)
{
  const uint64_t failAt{5 * CHUNK / 2};
  Manager manager{makeFaultingManager(failAt)};
  manager.enablePrefetch(true);  // drain until the failure stops it
  ASSERT_TRUE(manager.start(_path, "auto", "text", {}, 0, 0, 0).exists);

  LineCacheT<char> cache{};
  addAll(cache, manager.getNext());

  EXPECT_EQ(1U, expectContiguous(cache));
  EXPECT_EQ(0U, cache.cacheRange().start);

  const auto last{cache.lastLine()};
  EXPECT_TRUE(last.information.isErrorMessage);
  EXPECT_FALSE(last.information.isEndOfFile) << "the file goes on past this one read";
  EXPECT_TRUE((*cache.find(failAt)).information.isErrorMessage)
    << "the failing offset should land on the error line";
}

// A device that has died fails every read. The view must still move: each failed read
// covers the range it asked for, so the next request starts past it and the cache
// grows, rather than asking for the same bytes again.
TEST_F(ReadErrorTests, DeadDevice_EachFailedReadStillMovesTheViewForward)
{
  Manager manager{makeFaultingManager(CHUNK / 2, FaultReach::FromFirstFault)};
  ASSERT_TRUE(manager.start(_path, "auto", "text", {}, 0, 0, 0).exists);

  LineCacheT<char> cache{};
  addAll(cache, manager.getNext());
  for (int request{0}; request < 3; ++request)
  {
    const uint64_t before{cache.cacheRange().next};
    ASSERT_FALSE(cache.hasLines(before, 36, false));
    manager.restart(before, 0, 36);
    addAll(cache, manager.getNext());
    EXPECT_LT(before, cache.cacheRange().next) << "request " << request << " made no progress";
  }
  EXPECT_EQ(4U, expectContiguous(cache));
}

// Found by hand in the Linux GUI: Go To past the end of a file whose last chunk fails.
// The context read (backward, ending at end of file) failed but was not marked end of
// file, so the view asked for lines forward from the end; that read failed with an empty
// extent, the cache rightly discarded it, and the view asked again every few
// milliseconds -- 23 MB of log before it was closed. An error line reaching the end of
// the file is the last line, whichever direction its read went.
TEST_F(ReadErrorTests, GoToPastEndOfFile_FailedContextRead_LeavesTheViewNothingToAskFor)
{
  Manager manager{makeFaultingManager(_fileSize - CHUNK / 2)};
  ASSERT_TRUE(manager.start(_path, "auto", "text", {}, 0, 0, 0).exists);
  (void)manager.getNext();

  LineCacheT<char> cache{};
  manager.restart(_fileSize + 10000, 0, 36, ReadDirection::BackThenForward);
  addAll(cache, manager.getNext());

  const auto error{cache.lastLine().information};
  EXPECT_TRUE(error.isErrorMessage);
  EXPECT_EQ(_fileSize - CHUNK, error.fileOffset);
  EXPECT_EQ(_fileSize, error.nextOffset());
  EXPECT_TRUE(error.isEndOfFile) << "it reaches the end of the file, so it is the last line";

  // What the view asks next. If this is false, it asks forever.
  EXPECT_TRUE(cache.hasLines(_fileSize, 36, false));
}

// Found by hand on both platforms, under the earlier rule that stretched a backward
// failure to the start of the file: paging down showed the good lines and then the
// error, while Ctrl+End showed one error line from offset 0 that hid the same good
// lines, and scrolling up could not bring them back. Both routes must end up showing
// the same file.
TEST_F(ReadErrorTests, CtrlEndOntoAFailure_ThenScrollUp_RecoversTheGoodLinesBeforeIt)
{
  const uint64_t failAt{_fileSize - CHUNK / 2};
  Manager manager{makeFaultingManager(failAt)};
  ASSERT_TRUE(manager.start(_path, "auto", "text", {}, 0, 0, 0).exists);
  (void)manager.getNext();

  // Ctrl+End: a backward read ending at end of file, which touches the fault.
  LineCacheT<char> cache{};
  manager.restart(_fileSize, 0, 36, ReadDirection::Backward);
  addAll(cache, manager.getNext());
  ASSERT_TRUE(cache.firstLine().information.isErrorMessage);
  ASSERT_LT(0U, cache.cacheRange().start) << "the error must not claim the start of the file";

  // Scroll up: a backward read ending where the cache starts, clear of the fault.
  manager.restart(cache.cacheRange().start, 0, 36, ReadDirection::Backward);
  addAll(cache, manager.getNext());

  EXPECT_FALSE(cache.firstLine().information.isErrorMessage) << "good lines come back above it";
  EXPECT_EQ(1U, expectContiguous(cache));
  EXPECT_TRUE(cache.lastLine().information.isErrorMessage);
  EXPECT_TRUE(cache.lastLine().information.isEndOfFile);
}

TEST_F(ReadErrorTests, BackwardError_JoinsTheLineCacheBeforeTheFirstGoodLine)
{
  const uint64_t cacheFrom{3 * CHUNK};
  LineCacheT<char> cache{};
  {
    Manager healthy{};
    ASSERT_TRUE(healthy.start(_path, "auto", "text", {}, cacheFrom, 0, 0).exists);
    addAll(cache, healthy.getNext());
  }
  const uint64_t firstCached{cache.cacheRange().start};
  ASSERT_LT(CHUNK, firstCached);

  // Scrolling up from the top of the cache: the backward read fails.
  Manager manager{makeFaultingManager(firstCached - 1)};
  ASSERT_TRUE(manager.start(_path, "auto", "text", {}, 0, 0, 0).exists);
  (void)manager.getNext();
  manager.restart(firstCached, 0, 1, ReadDirection::Backward);
  addAll(cache, manager.getNext());

  const auto first{cache.firstLine()};
  EXPECT_TRUE(first.information.isErrorMessage);
  EXPECT_EQ(firstCached - CHUNK, first.information.fileOffset);
  EXPECT_EQ(firstCached, first.information.nextOffset());
  EXPECT_EQ(firstCached, (*++cache.begin()).information.fileOffset)
    << "the good lines must still follow the error line, untouched";
}

// Continue and Refresh.
// Continue reads only what is not cached, so it reads past an error line and never retries
// it; Refresh clears the cache and reads from the top line, which retries it.
namespace
{
/// Heals every fault for its lifetime; process-wide, so it must not outlive the test.
struct HealedFaults
{
  HealedFaults() { FaultInjectingChunkReader::setHealed(true); }
  ~HealedFaults() { FaultInjectingChunkReader::setHealed(false); }
  HealedFaults(const HealedFaults&) = delete;
  HealedFaults& operator=(const HealedFaults&) = delete;
};
}  // namespace

TEST_F(ReadErrorTests, ContinueForward_ReadsPastAMidFileError)
{
  const uint64_t failAt{5 * CHUNK / 2};
  Manager manager{makeFaultingManager(failAt)};
  ASSERT_TRUE(manager.start(_path, "auto", "text", {}, 0, 0, 36).exists);

  LineCacheT<char> cache{};
  addAll(cache, manager.getNext());
  // Page Down until the cache is past the failed read, as the view asks: from where the
  // cache ends, for a screen of lines.
  for (int request{0}; request < 200 && cache.cacheRange().next <= failAt + CHUNK; ++request)
  {
    const uint64_t before{cache.cacheRange().next};
    manager.restart(before, 0, 36);
    addAll(cache, manager.getNext());
    ASSERT_LT(before, cache.cacheRange().next) << "request " << request << " made no progress";
  }

  EXPECT_EQ(1U, expectContiguous(cache)) << "one failed read, one error line, no gaps";
  EXPECT_TRUE((*cache.find(failAt)).information.isErrorMessage);
  EXPECT_FALSE(cache.lastLine().information.isErrorMessage) << "text again after the error";
}

TEST_F(ReadErrorTests, ContinueBackward_ReadsPastAMidFileError)
{
  const uint64_t failAt{5 * CHUNK / 2};
  LineCacheT<char> cache{};
  {
    Manager healthy{};
    ASSERT_TRUE(healthy.start(_path, "auto", "text", {}, failAt + CHUNK, 0, 0).exists);
    addAll(cache, healthy.getNext());
  }

  Manager manager{makeFaultingManager(failAt)};
  ASSERT_TRUE(manager.start(_path, "auto", "text", {}, 0, 0, 0).exists);
  (void)manager.getNext();
  // Page Up until the cache starts before the failed read.
  for (int request{0}; request < 200 && failAt - CHUNK < cache.cacheRange().start; ++request)
  {
    const uint64_t before{cache.cacheRange().start};
    manager.restart(before, 0, 36, ReadDirection::Backward);
    addAll(cache, manager.getNext());
    ASSERT_LT(cache.cacheRange().start, before) << "request " << request << " made no progress";
  }

  EXPECT_EQ(1U, expectContiguous(cache));
  EXPECT_TRUE((*cache.find(failAt)).information.isErrorMessage);
  EXPECT_FALSE(cache.firstLine().information.isErrorMessage) << "text again above the error";
}

TEST_F(ReadErrorTests, Refresh_AfterTheFaultHeals_ReadsTheFailedRangeAsText)
{
  const uint64_t failAt{5 * CHUNK / 2};
  Manager manager{makeFaultingManager(failAt)};
  ASSERT_TRUE(manager.start(_path, "auto", "text", {}, 0, 0, 0).exists);
  (void)manager.getNext();

  // The view has scrolled so the error line is its top line.
  LineCacheT<char> cache{};
  manager.restart(failAt, 0, 36, ReadDirection::BackThenForward);
  addAll(cache, manager.getNext());
  const auto error{(*cache.find(failAt)).information};
  ASSERT_TRUE(error.isErrorMessage);
  const uint64_t top{error.fileOffset};

  // Refresh without healing: the same read fails the same way.
  cache.clear();
  manager.restart(top, 0, 36);
  addAll(cache, manager.getNext());
  EXPECT_TRUE(cache.firstLine().information.isErrorMessage) << "a fault that has not healed";

  // Refresh after healing: the range comes back as text.
  const HealedFaults healed{};
  cache.clear();
  manager.restart(top, 0, 36);
  addAll(cache, manager.getNext());
  EXPECT_EQ(0U, expectContiguous(cache));
  EXPECT_EQ(top, cache.cacheRange().start);
  ASSERT_LT(failAt, cache.cacheRange().next);
  EXPECT_FALSE((*cache.find(failAt)).information.isErrorMessage) << "the failing offset reads as text";
}
