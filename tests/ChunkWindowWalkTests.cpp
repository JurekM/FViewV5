#include <gtest/gtest.h>
#include <algorithm>
#include <filesystem>
#include <fstream>
#include <string>
#include <utility>
#include <vector>
#include "ChunkWindowWalk.h"
#include "DiskChunkReader.h"
#include "FaultInjectingChunkReader.h"
#include "Manager.h"

using namespace fview;

namespace
{
/// What a walk handed to onLine: the file lines' byte ranges, and the error lines.
struct WalkRecord
{
  std::vector<std::pair<uint64_t, uint64_t>> ranges{};       ///< file lines
  std::vector<std::pair<uint64_t, uint64_t>> errorRanges{};  ///< error lines
  bool lineAfterError{false};

  /// Every byte handed over, file lines and error lines together, must follow on from the
  /// one before with no gap or overlap. @returns where the coverage ends.
  [[nodiscard]] uint64_t expectContiguousFrom(uint64_t start) const
  {
    auto all{ranges};
    all.insert(all.end(), errorRanges.begin(), errorRanges.end());
    std::sort(all.begin(), all.end());
    uint64_t coveredUpTo{start};
    for (const auto& [from, until] : all)
    {
      EXPECT_EQ(coveredUpTo, from);
      coveredUpTo = until;
    }
    return coveredUpTo;
  }
};

/// A Manager whose disk reader fails every read covering one of @p faults. @p reader is
/// set to the injecting reader so the test can prove the fault fired.
Manager makeFaultingManager(const std::vector<uint64_t>& faults, FaultInjectingChunkReader*& reader,
                            FaultReach reach = FaultReach::Covering)
{
  return Manager{[faults, reach, &reader](const std::string&) -> std::unique_ptr<ChunkReader>
                 {
                   auto faulting{std::make_unique<FaultInjectingChunkReader>(
                     std::make_unique<DiskChunkReader>(), faults, reach)};
                   reader = faulting.get();
                   return faulting;
                 }};
}

WalkEnd walkAndRecord(Manager& manager, uint64_t startOffset, WalkRecord& record)
{
  return walkChunkWindows(manager, startOffset, std::function<bool()>{},
                          [&record](const FormattedLine& line)
                          {
                            if (line.information.isErrorMessage)
                            {
                              record.errorRanges.emplace_back(line.information.fileOffset,
                                                              line.information.nextOffset());
                              return;
                            }
                            record.lineAfterError = record.lineAfterError || !record.errorRanges.empty();
                            record.ranges.emplace_back(line.information.fileOffset,
                                                       line.information.nextOffset());
                          });
}

class ChunkWindowWalkTests : public ::testing::Test
{
protected:
  void TearDown() override
  {
    if (std::filesystem::exists(_testFilePath))
    {
      std::filesystem::remove(_testFilePath);
    }
  }

  /// @returns {lines written, size the filesystem reports} — mirrors
  /// ManagerTests::makeLargeFile: the size comes from the filesystem, not tellp(),
  /// so a silently truncated write doesn't masquerade as a fixture bug.
  std::pair<unsigned, uint64_t> makeLargeFile(uint64_t sizeLimit)
  {
    unsigned lines{0};
    {
      std::ofstream file(_testFilePath, std::ios::binary);
      while (static_cast<uint64_t>(file.tellp()) <= sizeLimit)
      {
        file << "Line " << ++lines << " with content to make it longer - padding here\n";
      }
      file.close();
      EXPECT_TRUE(file.good()) << "writing the fixture failed";
    }

    std::error_code errorCode{};
    const uint64_t bytes{std::filesystem::file_size(_testFilePath, errorCode)};
    EXPECT_FALSE(errorCode) << "cannot size the fixture: " << errorCode.message();
    return {lines, bytes};
  }

  std::string _testFilePath{"chunk_window_walk_test.txt"};
};

}  // namespace

// The whole point of walking window-by-window rather than dumping raw getNext()
// output is that the re-read overlap at each chunk boundary is skipped exactly
// once — not just "no gaps" (Manager's own contract) but no duplicates either.
// A line-count check can't see this: the duplicate line still counts as a line.
TEST_F(ChunkWindowWalkTests, ForwardWalk_MultiChunkFile_CoversEveryByteExactlyOnce)
{
  const auto [lines, fileSize]{makeLargeFile(3 * Manager::DEFAULT_CHUNK_SIZE)};
  ASSERT_LT(0U, lines);
  ASSERT_LT(0U, fileSize);

  Manager manager;
  manager.enablePrefetch(false);
  const auto info{manager.start(_testFilePath, "auto", "text", {}, 0, 0, 0)};
  ASSERT_TRUE(info.exists);

  std::vector<std::pair<uint64_t, uint64_t>> ranges;
  const WalkEnd ended{walkChunkWindows(
    manager, 0, std::function<bool()>{},
    [&ranges](const FormattedLine& line)
    {
      ranges.emplace_back(line.information.fileOffset, line.information.nextOffset());
    })};

  EXPECT_EQ(WalkEnd::Completed, ended) << "walk should reach end of file, not stop early";
  ASSERT_FALSE(ranges.empty());

  std::sort(ranges.begin(), ranges.end());
  uint64_t coveredUpTo{0};
  for (const auto& [start, end] : ranges)
  {
    EXPECT_EQ(start, coveredUpTo)
      << "walkChunkWindows must dedupe the chunk-boundary overlap, not just avoid gaps";
    coveredUpTo = end;
  }
  EXPECT_EQ(coveredUpTo, fileSize);
}

TEST_F(ChunkWindowWalkTests, ShouldStop_TrueImmediately_StopsBeforeAnyLineAndReturnsFalse)
{
  const auto [lines, fileSize]{makeLargeFile(3 * Manager::DEFAULT_CHUNK_SIZE)};
  ASSERT_LT(0U, lines);
  (void)fileSize;

  Manager manager;
  manager.enablePrefetch(false);
  const auto info{manager.start(_testFilePath, "auto", "text", {}, 0, 0, 0)};
  ASSERT_TRUE(info.exists);

  size_t seen{0};
  const WalkEnd ended{walkChunkWindows(
    manager, 0, std::function<bool()>{[] { return true; }},
    [&seen](const FormattedLine&) { ++seen; })};

  EXPECT_EQ(WalkEnd::Stopped, ended);
  EXPECT_EQ(0U, seen);
}

TEST_F(ChunkWindowWalkTests, ShouldStop_AfterSomeLines_StopsPartway)
{
  const auto [lines, fileSize]{makeLargeFile(3 * Manager::DEFAULT_CHUNK_SIZE)};
  ASSERT_LT(4U, lines);
  (void)fileSize;

  Manager manager;
  manager.enablePrefetch(false);
  const auto info{manager.start(_testFilePath, "auto", "text", {}, 0, 0, 0)};
  ASSERT_TRUE(info.exists);

  constexpr size_t STOP_AFTER{3};
  size_t seen{0};
  const WalkEnd ended{walkChunkWindows(
    manager, 0, std::function<bool()>{[&seen] { return STOP_AFTER <= seen; }},
    [&seen](const FormattedLine&) { ++seen; })};

  EXPECT_EQ(WalkEnd::Stopped, ended);
  EXPECT_EQ(STOP_AFTER, seen);
}

// Starting mid-file must not hand the caller anything before startOffset — the same
// re-formatted-overlap skip that dedupes chunk boundaries also has to hold at the
// walk's own starting point.
TEST_F(ChunkWindowWalkTests, ForwardWalk_FromMidFileOffset_NeverEmitsLinesBeforeIt)
{
  const auto [lines, fileSize]{makeLargeFile(3 * Manager::DEFAULT_CHUNK_SIZE)};
  ASSERT_LT(0U, lines);

  const uint64_t startOffset{fileSize / 2};

  Manager manager;
  manager.enablePrefetch(false);
  const auto info{manager.start(_testFilePath, "auto", "text", {}, startOffset, 0, 0)};
  ASSERT_TRUE(info.exists);

  uint64_t minOffsetSeen{UINT64_MAX};
  uint64_t maxNextOffsetSeen{0};
  const WalkEnd ended{walkChunkWindows(
    manager, startOffset, std::function<bool()>{},
    [&](const FormattedLine& line)
    {
      minOffsetSeen = std::min(minOffsetSeen, line.information.fileOffset);
      maxNextOffsetSeen = std::max(maxNextOffsetSeen, line.information.nextOffset());
    })};

  EXPECT_EQ(WalkEnd::Completed, ended);
  EXPECT_LE(startOffset, minOffsetSeen);
  EXPECT_EQ(fileSize, maxNextOffsetSeen);
}

// A read error does not end the walk: the error line takes the place of the read that failed, and the walk carries on
// from the end of that range to the end of the file. Coverage is checked over file lines and
// error lines together, so a hole or an overlap at the error shows.
//
// The defect the first of these used to guard still holds: a failed read once arrived as
// one line at fileOffset 0, which the overlap skip took for already-seen content past the
// first window, so the walk saw no progress and ended as if at end of file.
TEST_F(ChunkWindowWalkTests, ReadErrorMidFile_WalkCarriesOnToTheEndOfTheFile)
{
  const auto [lines, fileSize]{makeLargeFile(3 * Manager::DEFAULT_CHUNK_SIZE)};
  ASSERT_LT(0U, lines);

  const uint64_t failAt{5 * Manager::DEFAULT_CHUNK_SIZE / 2};
  ASSERT_LT(failAt, fileSize);

  FaultInjectingChunkReader* reader{nullptr};
  Manager manager{makeFaultingManager({failAt}, reader)};
  ASSERT_TRUE(manager.start(_testFilePath, "auto", "text", {}, 0, 0, 0).exists);

  WalkRecord record{};
  const WalkEnd ended{walkAndRecord(manager, 0, record)};

  ASSERT_NE(nullptr, reader);
  EXPECT_LT(0U, reader->faultsInjected()) << "the fault never fired, so this proves nothing";
  EXPECT_EQ(WalkEnd::Completed, ended);
  ASSERT_EQ(1U, record.errorRanges.size()) << "the error line must reach the caller, once";
  EXPECT_TRUE(record.lineAfterError) << "the walk must read on past the failure";
  EXPECT_EQ(fileSize, record.expectContiguousFrom(0)) << "every byte, once, to the end";

  const auto [errorStart, errorNext]{record.errorRanges.front()};
  EXPECT_LE(errorStart, failAt);
  EXPECT_LT(failAt, errorNext);
  EXPECT_EQ(std::min<uint64_t>(errorStart + Manager::DEFAULT_CHUNK_SIZE, fileSize), errorNext)
    << "the error line covers the one read that failed";
}

TEST_F(ChunkWindowWalkTests, ReadErrorInTheFirstWindow_WalkCarriesOn)
{
  const auto [lines, fileSize]{makeLargeFile(3 * Manager::DEFAULT_CHUNK_SIZE)};
  ASSERT_LT(0U, lines);

  FaultInjectingChunkReader* reader{nullptr};
  Manager manager{makeFaultingManager({0}, reader)};
  ASSERT_TRUE(manager.start(_testFilePath, "auto", "text", {}, 0, 0, 0).exists);

  WalkRecord record{};
  EXPECT_EQ(WalkEnd::Completed, walkAndRecord(manager, 0, record));
  ASSERT_EQ(1U, record.errorRanges.size());
  EXPECT_EQ(0U, record.errorRanges.front().first);
  EXPECT_FALSE(record.ranges.empty());
  EXPECT_EQ(fileSize, record.expectContiguousFrom(0));
}

// A walk starting mid-file puts even its first window past offset 0, which is where an
// error line at fileOffset 0 used to be skipped as overlap.
TEST_F(ChunkWindowWalkTests, ReadErrorOnAWalkStartedMidFile_StartsAtTheWalkAndCarriesOn)
{
  const auto [lines, fileSize]{makeLargeFile(3 * Manager::DEFAULT_CHUNK_SIZE)};
  ASSERT_LT(0U, lines);

  const uint64_t startOffset{fileSize / 2};
  FaultInjectingChunkReader* reader{nullptr};
  Manager manager{makeFaultingManager({startOffset}, reader)};
  ASSERT_TRUE(manager.start(_testFilePath, "auto", "text", {}, startOffset, 0, 0).exists);

  WalkRecord record{};
  EXPECT_EQ(WalkEnd::Completed, walkAndRecord(manager, startOffset, record));
  ASSERT_EQ(1U, record.errorRanges.size());
  EXPECT_EQ(startOffset, record.errorRanges.front().first);
  EXPECT_EQ(fileSize, record.expectContiguousFrom(startOffset));
}

TEST_F(ChunkWindowWalkTests, TwoFaults_TwoErrorLines_EverythingElseRead)
{
  const auto [lines, fileSize]{makeLargeFile(6 * Manager::DEFAULT_CHUNK_SIZE)};
  ASSERT_LT(0U, lines);

  const uint64_t first{3 * Manager::DEFAULT_CHUNK_SIZE / 2};
  const uint64_t second{9 * Manager::DEFAULT_CHUNK_SIZE / 2};
  FaultInjectingChunkReader* reader{nullptr};
  Manager manager{makeFaultingManager({first, second}, reader)};
  ASSERT_TRUE(manager.start(_testFilePath, "auto", "text", {}, 0, 0, 0).exists);

  WalkRecord record{};
  EXPECT_EQ(WalkEnd::Completed, walkAndRecord(manager, 0, record));
  ASSERT_EQ(2U, record.errorRanges.size());
  EXPECT_LE(record.errorRanges[0].first, first);
  EXPECT_LT(first, record.errorRanges[0].second);
  EXPECT_LE(record.errorRanges[1].first, second);
  EXPECT_LT(second, record.errorRanges[1].second);
  EXPECT_EQ(fileSize, record.expectContiguousFrom(0));
}

// A device that has died fails every read from the first fault on. The walk still reaches
// the end of the file -- one error line per chunk it tried, each tried once -- rather than
// stopping or spinning: until readers can tell a dead source from a bad place, this is the
// rule.
TEST_F(ChunkWindowWalkTests, DeadDevice_OneErrorLinePerChunk_ToTheEndOfTheFile)
{
  const auto [lines, fileSize]{makeLargeFile(4 * Manager::DEFAULT_CHUNK_SIZE)};
  ASSERT_LT(0U, lines);

  const uint64_t failAt{3 * Manager::DEFAULT_CHUNK_SIZE / 2};
  FaultInjectingChunkReader* reader{nullptr};
  Manager manager{makeFaultingManager({failAt}, reader, FaultReach::FromFirstFault)};
  ASSERT_TRUE(manager.start(_testFilePath, "auto", "text", {}, 0, 0, 0).exists);

  WalkRecord record{};
  EXPECT_EQ(WalkEnd::Completed, walkAndRecord(manager, 0, record));
  ASSERT_FALSE(record.errorRanges.empty());
  EXPECT_FALSE(record.lineAfterError);
  EXPECT_EQ(fileSize, record.expectContiguousFrom(0));
  const uint64_t failedBytes{fileSize - record.errorRanges.front().first};
  EXPECT_EQ((failedBytes + Manager::DEFAULT_CHUNK_SIZE - 1) / Manager::DEFAULT_CHUNK_SIZE,
            record.errorRanges.size()) << "each chunk tried once";
  EXPECT_EQ(record.errorRanges.size(), reader->faultsInjected());
}

// The injector must be inert when its offset is never reached, or every other result
// here could be an artefact of the double rather than of the walk.
TEST_F(ChunkWindowWalkTests, FaultBeyondEndOfFile_WalkCompletesNormally)
{
  const auto [lines, fileSize]{makeLargeFile(3 * Manager::DEFAULT_CHUNK_SIZE)};
  ASSERT_LT(0U, lines);

  FaultInjectingChunkReader* reader{nullptr};
  Manager manager{makeFaultingManager({fileSize + 1}, reader)};
  ASSERT_TRUE(manager.start(_testFilePath, "auto", "text", {}, 0, 0, 0).exists);

  WalkRecord record{};
  const WalkEnd ended{walkAndRecord(manager, 0, record)};

  ASSERT_NE(nullptr, reader);
  EXPECT_EQ(0U, reader->faultsInjected());
  EXPECT_EQ(WalkEnd::Completed, ended);
  EXPECT_TRUE(record.errorRanges.empty());
  ASSERT_FALSE(record.ranges.empty());
  EXPECT_EQ(fileSize, record.ranges.back().second);
}
