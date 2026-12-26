#include <gtest/gtest.h>
#include <algorithm>
#include <filesystem>
#include <fstream>
#include <set>
#include <string>
#include <utility>
#include <vector>
#include "FormatterOptionsImpl.h"
#include "Manager.h"

using namespace fview;

namespace
{

class ManagerTests : public ::testing::Test
{
protected:
  void SetUp() override
  {
    // Create test file
    _testFilePath = "test_manager.txt";
    std::ofstream file(_testFilePath, std::ios::binary);
    file << "Line 1\nLine 2\nLine 3\nLine 4\nLine 5\n";
    file.close();
  }

  void TearDown() override
  {
    // Clean up test files
    if (std::filesystem::exists(_testFilePath))
    {
      std::filesystem::remove(_testFilePath);
    }
    if (std::filesystem::exists("large_file.txt"))
    {
      std::filesystem::remove("large_file.txt");
    }
    if (std::filesystem::exists("no_newlines.txt"))
    {
      std::filesystem::remove("no_newlines.txt");
    }
  }

  /// @returns {lines written, size the filesystem reports}
  /// @details The size comes from the filesystem, not from tellp(). Those differ when a
  ///          flush fails at close — which the 9p mounts this project is often built on
  ///          can do — and a caller that derives a read offset from the stream's figure
  ///          would then seek past a real EOF and get nothing back. The write is checked
  ///          for the same reason: a silently truncated fixture makes the test under it
  ///          fail for a reason that has nothing to do with what it is testing.
  std::pair<unsigned, uint64_t> makeLargeFile(const std::string& path)
  {
    unsigned lines{0};
    {
      std::ofstream file(path, std::ios::binary);
      const uint64_t sizeLimit{3 * Manager::DEFAULT_CHUNK_SIZE};
      while (static_cast<uint64_t>(file.tellp()) <= sizeLimit)
      {
        file << "Line " << ++lines << " with content to make it longer - padding here\n";
      }
      file.close();
      EXPECT_TRUE(file.good()) << "writing the " << path << " fixture failed";
    }

    std::error_code errorCode{};
    const uint64_t bytes{std::filesystem::file_size(path, errorCode)};
    EXPECT_FALSE(errorCode) << "cannot size the " << path << " fixture: "
                            << errorCode.message();

    return {lines, bytes};
  }

  std::string _testFilePath{};
};

}  // namespace

// Test start() with valid file
TEST_F(ManagerTests, Start_ValidFile_Succeeds)
{
  Manager manager;
  auto info{manager.start(_testFilePath, "auto", "text", {}, 0, 0, 0)};

  EXPECT_TRUE(info.exists);
  EXPECT_GT(info.fileSize, 0);
  EXPECT_TRUE(info.errorMessage.empty());
}

// Test start() with non-existent file
TEST_F(ManagerTests, Start_NonExistentFile_ReturnsError)
{
  Manager manager;
  auto info{manager.start("nonexistent.txt", "auto", "text", {}, 0, 0, 0)};

  EXPECT_FALSE(info.exists);
  EXPECT_FALSE(info.errorMessage.empty());
}

// Test hasMore() after start
TEST_F(ManagerTests, HasMore_AfterStart_ReturnsTrue)
{
  Manager manager;
  manager.start(_testFilePath, "auto", "text", {}, 0, 0, 0);

  EXPECT_TRUE(manager.hasMore());
}

// Test getNext() returns formatted data
TEST_F(ManagerTests, GetNext_ValidFile_ReturnsFormattedBlocks)
{
  Manager manager;
  manager.start(_testFilePath, "auto", "text", {}, 0, 0, 0);

  auto blocks{manager.getNext()};

  EXPECT_FALSE(blocks.empty());
  ASSERT_GT(blocks.size(), 0);

  const auto& block{blocks[0]};
  ASSERT_GT(block->lines.size(), 0);

  auto line{block->getLine(0)};
  EXPECT_EQ(line.text, "Line 1");
}

// Test streaming API - multiple getNext() calls
TEST_F(ManagerTests, StreamingAPI_MultipleGetNext_ReturnsAllData)
{
  Manager manager;
  manager.start(_testFilePath, "auto", "text", {}, 0, 0, 0);

  size_t totalLines{0};
  while (manager.hasMore())
  {
    auto blocks{manager.getNext()};
    for (const auto& block : blocks)
    {
      totalLines += block->lines.size();
    }
  }

  EXPECT_EQ(totalLines, 5);  // 5 lines in test file
}

// Test start() with startOffset
TEST_F(ManagerTests, Start_WithOffset_StartsAtCorrectPosition)
{
  Manager manager;
  manager.start(_testFilePath, "auto", "text", {}, 7, 0, 0);  // Skip "Line 1\n"

  auto blocks{manager.getNext()};
  const auto& block{blocks[0]};
  auto line{block->getLine(0)};

  EXPECT_EQ(line.text, "Line 2");
}

// Test hex format
TEST_F(ManagerTests, Start_HexFormat_ProducesHexOutput)
{
  Manager manager;
  manager.start(_testFilePath, "auto", "hex", {}, 0, 0, 0);

  auto blocks{manager.getNext()};
  const auto& block{blocks[0]};
  auto line{block->getLine(0)};

  // Hex format should start with offset
  EXPECT_TRUE(line.text.find("00000000:") != std::string_view::npos);
}

// Test auto input type detection (file)
TEST_F(ManagerTests, Start_AutoType_DetectsFile)
{
  Manager manager;
  auto info{manager.start(_testFilePath, "auto", "text", {}, 0, 0, 0)};

  EXPECT_TRUE(info.exists);
  EXPECT_TRUE(manager.hasMore());
}

// Test explicit file type
TEST_F(ManagerTests, Start_FileType_Works)
{
  Manager manager;
  auto info{manager.start(_testFilePath, "file", "text", {}, 0, 0, 0)};

  EXPECT_TRUE(info.exists);
}

// Pipeline: text format returns non-empty blocks
TEST_F(ManagerTests, FormatToFile_CreatesOutputFile)
{
  Manager manager;
  const auto info{manager.start(_testFilePath, "auto", "text", {}, 0, 0, 0)};

  EXPECT_TRUE(info.exists);
  EXPECT_TRUE(manager.hasMore());

  const auto blocks{manager.getNext()};
  EXPECT_FALSE(blocks.empty());
  EXPECT_GT(blocks[0]->lines.size(), 0);
}

// Pipeline: first line of text output matches source
TEST_F(ManagerTests, FormatToFile_OutputContainsCorrectData)
{
  Manager manager;
  manager.start(_testFilePath, "auto", "text", {}, 0, 0, 0);

  const auto blocks{manager.getNext()};
  ASSERT_FALSE(blocks.empty());
  ASSERT_TRUE(blocks[0] && !blocks[0]->lines.empty());

  const std::string firstLine{blocks[0]->getLine(0).text};
  EXPECT_EQ(firstLine, "Line 1");
}

// Pipeline: non-existent input sets error on FileInfo
TEST_F(ManagerTests, FormatToFile_NonExistentInput_ReturnsError)
{
  Manager manager;
  const auto info{manager.start("nonexistent.txt", "auto", "text", {}, 0, 0, 0)};

  EXPECT_FALSE(info.exists);
  EXPECT_FALSE(info.errorMessage.empty());
}

// Pipeline: all five lines are returned across one or more blocks
TEST_F(ManagerTests, FormatToFile_CreatesParentDirectories)
{
  Manager manager;
  manager.start(_testFilePath, "auto", "text", {}, 0, 0, 0);

  size_t totalLines{0};
  while (manager.hasMore())
  {
    for (const auto& block : manager.getNext())
    {
      totalLines += block->lines.size();
    }
  }

  EXPECT_EQ(totalLines, 5);
}

// Test large file streaming
TEST_F(ManagerTests, StreamingAPI_LargeFile_HandlesCorrectly)
{
  // Create large file
  std::ofstream file("large_file.txt", std::ios::binary);
  for (int i{0}; i < 1000; ++i)
  {
    file << "Line" << std::setw(4) << i << "\r\n";
  }
  const size_t fsize{static_cast<size_t>(file.tellp())};
  file.close();

  Manager manager;
  manager.start("large_file.txt", "auto", "text", {}, 0, 0, 0);

  size_t totalLines{0};
  size_t blockCount{0};
  while (manager.hasMore())
  {
    auto blocks{manager.getNext()};
    blockCount++;
    for (const auto& block : blocks)
    {
      totalLines += block->lines.size();
    }
  }

  const size_t bsize{Manager::DEFAULT_CHUNK_SIZE < fsize ? Manager::DEFAULT_CHUNK_SIZE : fsize};
  // Each line is "LineXXXX\r\n" = 10 bytes plus partial line at end
  auto expectedLines{bsize / 10 + (0 != bsize % 10 ? 1U : 0U)};

  EXPECT_EQ(totalLines, expectedLines);
  EXPECT_GT(blockCount, 0);
}

// Test hasMore() returns false after all data consumed
TEST_F(ManagerTests, HasMore_AfterAllData_ReturnsFalse)
{
  Manager manager;
  manager.start(_testFilePath, "auto", "text", {}, 0, 0, 0);

  // Consume all data
  while (manager.hasMore())
  {
    manager.getNext();
  }

  EXPECT_FALSE(manager.hasMore());
}

// Test getFileInfo() static method
TEST_F(ManagerTests, GetFileInfo_ValidFile_ReturnsInfo)
{
  auto info{Manager::getFileInfo(_testFilePath, "file")};

  EXPECT_TRUE(info.exists);
  EXPECT_GT(info.fileSize, 0);
}

// "auto" must resolve here exactly as it does in start(). The two entry points taking
// different input-type vocabularies is a trap: a caller that passes one config to both
// — as the Qt print job does — gets a working start() and an exists=false getFileInfo(),
// which costs the print footer its page count (a "Page 1 of ?" on every file).
TEST_F(ManagerTests, GetFileInfo_AutoType_ResolvesLikeStart)
{
  const auto autoInfo{Manager::getFileInfo(_testFilePath, "auto")};
  const auto fileInfo{Manager::getFileInfo(_testFilePath, "file")};

  EXPECT_TRUE(autoInfo.exists) << "\"auto\" must resolve, not report unknown input type";
  EXPECT_EQ(fileInfo.fileSize, autoInfo.fileSize);

  // start() accepts "auto" for the same path; the two must agree about existence.
  Manager manager;
  EXPECT_EQ(manager.start(_testFilePath, "auto", "text", {}, 0, 0, 0).exists,
            autoInfo.exists);
}

TEST_F(ManagerTests, GetFileInfo_UnknownType_StillReportsTheOriginalName)
{
  const auto info{Manager::getFileInfo(_testFilePath, "nonsense")};

  EXPECT_FALSE(info.exists);
  EXPECT_NE(std::string::npos, info.errorMessage.find("nonsense"))
    << "the message must name what the caller passed, not a resolved substitute";
}

// Test getFileInfo() with non-existent file
TEST_F(ManagerTests, GetFileInfo_NonExistentFile_ReturnsError)
{
  auto info{Manager::getFileInfo("nonexistent.txt", "file")};

  EXPECT_FALSE(info.exists);
  EXPECT_FALSE(info.errorMessage.empty());
}

// Test invalid format type
TEST_F(ManagerTests, Start_InvalidFormatType_ReturnsError)
{
  Manager manager;
  auto info{manager.start(_testFilePath, "auto", "invalid", {}, 0, 0, 0)};

  EXPECT_FALSE(info.exists);
  EXPECT_FALSE(info.errorMessage.empty());
}

// A failed start leaves no session, and a restart must not pretend there is one. Both GUIs
// crashed on `-f <unknown formatter>`: start() failed, the first data request called
// restart(), and getNext() dereferenced the reader start() had never created.
TEST_F(ManagerTests, Restart_AfterFailedStart_StartsNothing)
{
  Manager manager;
  const auto info{manager.start(_testFilePath, "auto", "invalid", {}, 0, 0, 0)};
  ASSERT_FALSE(info.exists);

  for (const ReadDirection direction : {ReadDirection::Forward, ReadDirection::Backward,
                                        ReadDirection::BackThenForward})
  {
    manager.restart(0, 0, 50, direction);
    EXPECT_FALSE(manager.hasMore());
    EXPECT_TRUE(manager.getNext().empty());
  }
}

// Test invalid input type
TEST_F(ManagerTests, Start_InvalidInputType_ReturnsError)
{
  Manager manager;
  auto info{manager.start(_testFilePath, "invalid", "text", {}, 0, 0, 0)};

  EXPECT_FALSE(info.exists);
  EXPECT_FALSE(info.errorMessage.empty());
}

// Test sequential start() calls (reuse manager)
TEST_F(ManagerTests, Start_SequentialCalls_WorksCorrectly)
{
  Manager manager;

  // First file
  manager.start(_testFilePath, "auto", "text", {}, 0, 0, 0);
  auto blocks1{manager.getNext()};
  EXPECT_FALSE(blocks1.empty());

  // Second file (should reset)
  manager.start(_testFilePath, "auto", "hex", {}, 0, 0, 0);
  auto blocks2{manager.getNext()};
  EXPECT_FALSE(blocks2.empty());

  // Should be hex format now
  auto line{blocks2[0]->getLine(0)};
  EXPECT_TRUE(line.text.find("00000000:") != std::string_view::npos);
}

// Test empty file
TEST_F(ManagerTests, Start_EmptyFile_HandlesGracefully)
{
  // Create empty file
  std::ofstream file("empty.txt");
  file.close();

  // Process empty file, make sure file is closed after
  {
    Manager manager;
    auto info{manager.start("empty.txt", "auto", "text", {}, 0, 0, 0)};

    EXPECT_TRUE(info.exists);
    EXPECT_EQ(info.fileSize, 0);
  }

  // Clean up
  std::filesystem::remove("empty.txt");
}

// Pipeline: hex format produces hex-dump lines with offset prefix
TEST_F(ManagerTests, FormatToFile_HexFormat_ProducesHexOutput)
{
  Manager manager;
  manager.start(_testFilePath, "auto", "hex", {}, 0, 0, 0);

  const auto blocks{manager.getNext()};
  ASSERT_FALSE(blocks.empty());
  ASSERT_GT(blocks[0]->lines.size(), 0);

  const auto line{blocks[0]->getLine(0)};
  EXPECT_TRUE(line.text.find("00000000:") != std::string_view::npos);
}

// Test offset beyond file size
TEST_F(ManagerTests, Start_OffsetBeyondFileSize_HandlesGracefully)
{
  Manager manager;
  auto info{manager.start(_testFilePath, "auto", "text", {}, 10000, 0, 0)};

  // Should still open successfully
  EXPECT_TRUE(info.exists);

  // But may return no data or empty data
  if (manager.hasMore())
  {
    auto blocks{manager.getNext()};
    // May be empty or have error
  }
}

// === RESTART METHOD TESTS ===

// Test restart() at different position (forward)
TEST_F(ManagerTests, Restart_ForwardRead_ReadsFromNewPosition)
{
  Manager manager;
  manager.start(_testFilePath, "auto", "text", {}, 0, 0, 0);

  // Get first data
  auto blocks1{manager.getNext()};
  ASSERT_FALSE(blocks1.empty());

  // Restart at position 7 (skip "Line 1\n")
  manager.restart(7, 0, 100);

  EXPECT_TRUE(manager.hasMore());

  auto blocks2{manager.getNext()};
  ASSERT_FALSE(blocks2.empty());

  auto line{blocks2[0]->getLine(0)};
  EXPECT_EQ(line.text, "Line 2");
}

// Test restart() with backward read
TEST_F(ManagerTests, Restart_BackwardRead_ReadsBackward)
{
  Manager manager;
  auto info{manager.start(_testFilePath, "auto", "text", {}, 0, 0, 0)};
  ASSERT_TRUE(info.exists);

  // Get all data to reach end
  while (manager.hasMore())
  {
    manager.getNext();
  }

  // Now restart reading backward from position 20
  manager.restart(20, 0, 100, fview::ReadDirection::Backward);

  EXPECT_TRUE(manager.hasMore());

  auto blocks{manager.getNext()};
  ASSERT_FALSE(blocks.empty());

  // Should have read data ending at position 20
  auto& block{blocks[0]};
  ASSERT_GT(block->lines.size(), 0);

  // Verify data ends at or before position 20
  auto& lastLine{block->lines.back()};
  EXPECT_LE(lastLine.fileOffset + lastLine.fileBytes, 20);
}

// Test restart() backward from file end
TEST_F(ManagerTests, Restart_BackwardFromEnd_ReadsLastData)
{
  Manager manager;
  auto info{manager.start(_testFilePath, "auto", "text", {}, 0, 0, 0)};
  ASSERT_TRUE(info.exists);

  const uint64_t fileSize{info.fileSize};

  // Restart reading backward from EOF
  manager.restart(fileSize, 0, 100, fview::ReadDirection::Backward);

  EXPECT_TRUE(manager.hasMore());

  auto blocks{manager.getNext()};
  ASSERT_FALSE(blocks.empty());

  // Should have read the last part of the file
  auto& block{blocks[0]};
  ASSERT_GT(block->lines.size(), 0);

  // Last line should end at or near EOF
  auto& lastLine{block->lines.back()};
  EXPECT_LE(lastLine.fileOffset + lastLine.fileBytes, fileSize);
}

// Test restart() with zero bytes
TEST_F(ManagerTests, Restart_ZeroBytes_ReadsMinimumData)
{
  Manager manager;
  manager.start(_testFilePath, "auto", "text", {}, 0, 0, 0);

  // Restart with bytesToProcess=0 and linesToProcess=2
  manager.restart(0, 0, 2);

  EXPECT_TRUE(manager.hasMore());

  auto blocks{manager.getNext()};
  ASSERT_FALSE(blocks.empty());

  // Should have read at least some data
  auto& block{blocks[0]};
  EXPECT_GT(block->lines.size(), 0);
}

// Test restart() multiple times
TEST_F(ManagerTests, Restart_MultipleTimes_WorksCorrectly)
{
  Manager manager;
  manager.start(_testFilePath, "auto", "text", {}, 0, 0, 0);

  // First restart
  manager.restart(0, 0, 100);
  auto blocks1{manager.getNext()};
  ASSERT_FALSE(blocks1.empty());

  // Second restart at different position
  manager.restart(7, 0, 100);
  auto blocks2{manager.getNext()};
  ASSERT_FALSE(blocks2.empty());

  // Verify different data
  auto line1{blocks1[0]->getLine(0)};
  auto line2{blocks2[0]->getLine(0)};
  EXPECT_NE(line1.text, line2.text);
}

// Test restart() backward symmetry
TEST_F(ManagerTests, Restart_BackwardSymmetry_DataMatches)
{
  Manager manager;
  auto info{manager.start(_testFilePath, "auto", "text", {}, 0, 0, 0)};
  const uint64_t fileSize{info.fileSize};

  // Read forward from middle
  manager.restart(fileSize / 2, 0, 100);
  auto forwardBlocks{manager.getNext()};

  // Read backward to middle
  manager.restart(fileSize, 0, 100, fview::ReadDirection::Backward);
  auto backwardBlocks{manager.getNext()};

  // Both should have data
  ASSERT_FALSE(forwardBlocks.empty());
  ASSERT_FALSE(backwardBlocks.empty());
}

// Test restart() at position 0 backward
TEST_F(ManagerTests, Restart_BackwardFromZero_ReturnsEmpty)
{
  Manager manager;
  manager.start(_testFilePath, "auto", "text", {}, 0, 0, 0);

  // Restart backward from position 0 (nothing before it)
  manager.restart(0, 0, 100, fview::ReadDirection::Backward);

  // May or may not have data depending on implementation
  // Just verify no crash
  if (manager.hasMore())
  {
    auto blocks{manager.getNext()};
    // Should be empty or minimal data
  }
}

// Test restart() backward respects line limits
TEST_F(ManagerTests, Restart_BackwardWithLineLimit_RespectsLimit)
{
  Manager manager;
  auto info{manager.start(_testFilePath, "auto", "text", {}, 0, 0, 0)};
  const uint64_t fileSize{info.fileSize};

  // Restart backward with specific line limit
  manager.restart(fileSize, 0, 2, fview::ReadDirection::Backward);

  size_t totalLines{0};
  while (manager.hasMore())
  {
    auto blocks{manager.getNext()};
    for (const auto& block : blocks)
    {
      totalLines += block->lines.size();
    }
  }

  // Should have read at least 2 lines (may be more due to chunking)
  EXPECT_GE(totalLines, 2);
}

// Test restart() backward with byte limit
TEST_F(ManagerTests, Restart_BackwardWithByteLimit_RespectsLimit)
{
  Manager manager;
  auto info{manager.start(_testFilePath, "auto", "text", {}, 0, 0, 0)};
  const uint64_t fileSize{info.fileSize};

  // Restart backward with byte limit of 10
  manager.restart(fileSize, 10, 0, fview::ReadDirection::Backward);

  // Should have data (at least some portion of file)
  EXPECT_TRUE(manager.hasMore());

  auto blocks{manager.getNext()};
  EXPECT_FALSE(blocks.empty());
}

// Test startNextRead logic with zero line limit (unlimited)
TEST_F(ManagerTests, Start_ZeroLineLimit_ReadsEntireFile)
{
  Manager manager;
  manager.start(_testFilePath, "auto", "text", {}, 0, 0, 0);

  size_t totalLines{0};
  while (manager.hasMore())
  {
    auto blocks{manager.getNext()};
    for (const auto& block : blocks)
    {
      totalLines += block->lines.size();
    }
  }

  // Should have read all 5 lines (zero means unlimited)
  EXPECT_EQ(totalLines, 5);
}

// Test startNextRead logic with zero byte limit (unlimited)
TEST_F(ManagerTests, Start_ZeroByteLimit_ReadsEntireFile)
{
  Manager manager;
  auto info{manager.start(_testFilePath, "auto", "text", {}, 0, 0, 0)};

  uint64_t bytesRead{0};
  while (manager.hasMore())
  {
    auto blocks{manager.getNext()};
    for (const auto& block : blocks)
    {
      for (const auto& line : block->lines)
      {
        bytesRead += line.fileBytes;
      }
    }
  }

  // Should have read entire file (zero means unlimited)
  EXPECT_EQ(bytesRead, info.fileSize);
}

// Test backward read with file that grows during reading
TEST_F(ManagerTests, Restart_BackwardGrowingFile_UpdatesFileSize)
{
  // Create initial file
  const std::string growingFile{"growing_file.txt"};
  {
    std::ofstream file(growingFile);
    file << "Initial content\n";
  }

  uint64_t initialSize{0};
  uint64_t updatedSize{0};

  {
    Manager manager;
    auto info1{manager.start(growingFile, "auto", "text", {}, 0, 0, 0)};
    initialSize = info1.fileSize;

    // Consume initial data
    while (manager.hasMore())
    {
      manager.getNext();
    }

    // Grow the file
    {
      std::ofstream file(growingFile, std::ios::app);
      file << "Additional content\n";
    }

    // Restart backward from end - should see updated file size
    manager.restart(initialSize + 100, 0, 100, fview::ReadDirection::Backward);

    if (manager.hasMore())
    {
      auto blocks{manager.getNext()};
      auto updatedInfo{manager.info()};
      updatedSize = updatedInfo.fileSize;
    }
  }  // Manager destructor closes file

  // File size should be updated
  EXPECT_GT(updatedSize, initialSize);

  // Cleanup
  std::filesystem::remove(growingFile);
}

// Test backward read without prior forward read
TEST_F(ManagerTests, Restart_BackwardImmediatelyAfterStart_Works)
{
  Manager manager;
  auto info{manager.start(_testFilePath, "auto", "text", {}, 0, 0, 0)};

  // Immediately restart backward without calling getNext() first
  manager.restart(info.fileSize, 0, 100, fview::ReadDirection::Backward);

  EXPECT_TRUE(manager.hasMore());

  auto blocks{manager.getNext()};
  EXPECT_FALSE(blocks.empty());
}

// Test alternating forward and backward reads
TEST_F(ManagerTests, Restart_AlternatingForwardBackward_Works)
{
  Manager manager;
  auto info{manager.start(_testFilePath, "auto", "text", {}, 0, 0, 0)};
  const uint64_t mid{info.fileSize / 2};

  // Forward from start
  manager.restart(0, 0, 100);
  auto forward1{manager.getNext()};
  EXPECT_FALSE(forward1.empty());

  // Backward from middle
  manager.restart(mid, 0, 100, fview::ReadDirection::Backward);
  auto backward1{manager.getNext()};
  EXPECT_FALSE(backward1.empty());

  // Forward from middle
  manager.restart(mid, 0, 100);
  auto forward2{manager.getNext()};
  EXPECT_FALSE(forward2.empty());

  // Backward from end
  manager.restart(info.fileSize, 0, 100, fview::ReadDirection::Backward);
  auto backward2{manager.getNext()};
  EXPECT_FALSE(backward2.empty());
}

// ============================================================================
// Prefetch and Line Limit Tests
//
// Forward read continuation rules (see Manager::startNextRead):
// - prefetch=false, lines=N>0: Read chunks until N lines (GUI use case)
// - prefetch=false, lines=0:   Single chunk only (edge case)
// - prefetch=true,  lines=N>0: Stream until N lines limit reached (CLI with limit)
// - prefetch=true,  lines=0:   Stream until EOF (CLI streaming entire file)
//
// The prefetch flag only matters when lines=0 (unlimited mode).
// When a line limit is specified, reading continues until that limit regardless of prefetch.
// (Backward reads have their own continuation policy - see the "Backward Read Tests"
// section further below.)
// ============================================================================

// Test prefetch is disabled by default
TEST_F(ManagerTests, Prefetch_DefaultDisabled)
{
  const Manager manager;
  EXPECT_FALSE(manager.isPrefetchEnabled());
}

// Test enablePrefetch changes the flag
TEST_F(ManagerTests, Prefetch_EnableChangesFlag)
{
  Manager manager;

  manager.enablePrefetch(true);
  EXPECT_TRUE(manager.isPrefetchEnabled());

  manager.enablePrefetch(false);
  EXPECT_FALSE(manager.isPrefetchEnabled());
}

// Test: prefetch=false, lines=0 -> Single chunk only
TEST_F(ManagerTests, Prefetch_Disabled_Lines0_SingleChunk)
{
  // Create a file larger than debug chunk size (4KB)
  const std::string largeFile{"prefetch_test.txt"};
  {
    std::ofstream file(largeFile, std::ios::binary);
    for (int i{0}; i < 1000; ++i)
    {
      file << "Line " << i << " with some content to make it longer\n";
    }
  }

  {
    Manager manager;
    EXPECT_FALSE(manager.isPrefetchEnabled());

    // lines=0 with prefetch disabled = single chunk only
    auto info{manager.start(largeFile, "auto", "text", {}, 0, 0, 0)};
    EXPECT_TRUE(info.exists);

    auto blocks{manager.getNext()};
    EXPECT_FALSE(blocks.empty());

    // Should stop after first chunk
    EXPECT_FALSE(manager.hasMore());
  }

  std::filesystem::remove(largeFile);
}

// Test: prefetch=false, lines=N -> Read until N lines (GUI use case)
TEST_F(ManagerTests, Prefetch_Disabled_LinesN_ReadsUntilLimit)
{
  // Create a file with many short lines to ensure multiple chunks needed
  const std::string largeFile{"prefetch_test.txt"};
  {
    std::ofstream file(largeFile, std::ios::binary);
    // Write many lines - each ~50 bytes, need >4KB to span multiple chunks
    for (int i{0}; i < 200; ++i)
    {
      file << "Line " << i << " - content padding here\n";
    }
  }

  size_t totalLines{0};
  {
    Manager manager;
    EXPECT_FALSE(manager.isPrefetchEnabled());

    // Request 150 lines - should read multiple chunks if needed
    auto info{manager.start(largeFile, "auto", "text", {}, 0, 0, 150)};
    EXPECT_TRUE(info.exists);

    while (manager.hasMore())
    {
      auto blocks{manager.getNext()};
      for (const auto& block : blocks)
      {
        totalLines += block->lines.size();
      }
    }
  }

  // Should have read approximately 150 lines (may be slightly more due to chunk boundaries)
  EXPECT_GE(totalLines, 100U);  // At least got a good portion

  std::filesystem::remove(largeFile);
}

// Test: the line quota counts lines the caller gets to KEEP, not lines formatted.
//
// A chunk that ends mid-line marks its last line isIncomplete, and startNextRead()
// rewinds the next read to that line's own offset so it is re-read in full. The next
// chunk therefore re-emits it, and LineCache stitches the two copies back into one
// line. Counting both against the quota promises the caller a line it never keeps.
//
// The overshoot from chunk granularity normally hides this: Manager stops on the first
// chunk that meets or exceeds the quota, so it usually delivers more than asked. The
// shortfall surfaces when the cumulative count lands exactly on the requested number --
// which is why this test measures a chunk's yield and then asks for exactly twice it.
//
// That resonance is what wedged the Qt GUI's deferred jump, which waits for
// `linesVisible` lines to reach its cache before applying a search jump. With ~17 lines
// per debug chunk and a 34-line viewport it came up one line short, forever, and
// re-requested the identical region hundreds of times a second.
//
// Counting DISTINCT fileOffsets is the whole point. Counting raw lines -- as
// BackThenForward_ForwardPhase_ProducesAtLeastRequestedLines does -- measures the same
// quantity Manager itself counts, duplicates included, and so cannot see the gap.
TEST_F(ManagerTests, Forward_LineQuota_DeliversRequestedDistinctLines)
{
  const std::string quotaFile{"line_quota.txt"};

  // 61-byte lines, deliberately not a divisor of DEFAULT_CHUNK_SIZE (4 KB debug,
  // 4 MB release): chunk boundaries have to land mid-line for the incomplete-line
  // rewind to happen at all. An even divisor would yield no incomplete lines and
  // the test would prove nothing.
  constexpr size_t LINE_BYTES{61};
  static_assert(Manager::DEFAULT_CHUNK_SIZE % LINE_BYTES != 0,
                "chunk boundaries must fall mid-line for this test to exercise anything");

  {
    std::ofstream file(quotaFile, std::ios::binary);
    const std::string filler(LINE_BYTES - 1, 'x');
    for (uint64_t written{0}; written < 4 * Manager::DEFAULT_CHUNK_SIZE; written += LINE_BYTES)
    {
      file << filler << '\n';
    }
  }

  // Measured, not computed: the request below has to be an exact multiple of a
  // chunk's yield, and deriving that from byte arithmetic here would just be a
  // second, drift-prone copy of the formatter's chunking rules.
  size_t linesPerChunk{0};
  {
    Manager manager;
    ASSERT_TRUE(manager.start(quotaFile, "auto", "text", {}, 0, 0, 1).exists);
    for (const auto& block : manager.getNext())
    {
      linesPerChunk += block->lines.size();
    }
  }
  ASSERT_LT(0U, linesPerChunk);

  // Sweep the neighbourhood of the two-chunk multiple. The exact multiple is the
  // failing case; its neighbours overshoot and pass either way, so they are here to
  // show the failure is about the boundary rather than about the read being short.
  for (size_t requestedLines{2 * linesPerChunk - 2};
       requestedLines <= 2 * linesPerChunk + 2; ++requestedLines)
  {
    std::set<uint64_t> distinctOffsets{};
    size_t rawLines{0};
    bool reachedEof{false};

    Manager manager;
    ASSERT_TRUE(manager.start(quotaFile, "auto", "text", {}, 0, 0, requestedLines).exists);
    for (const auto& block : manager.getNext())
    {
      for (const auto& line : block->lines)
      {
        distinctOffsets.insert(line.fileOffset);
        ++rawLines;
        reachedEof = reachedEof || line.isEndOfFile;
      }
    }

    ASSERT_FALSE(reachedEof) << "test file is too small: reaching EOF is a legitimate "
                                "reason to deliver fewer lines than requested";

    EXPECT_LE(requestedLines, distinctOffsets.size())
      << "requested " << requestedLines << ", formatted " << rawLines << ", but only "
      << distinctOffsets.size() << " are distinct -- the difference is incomplete lines "
         "the next chunk re-reads and supersedes, so a caller counting cached lines "
         "comes up short and can wait for a line that will never arrive";
  }

  std::filesystem::remove(quotaFile);
}

// Test: prefetch=true, lines=0 -> Stream until EOF
TEST_F(ManagerTests, Prefetch_Enabled_Lines0_StreamsUntilEOF)
{
  const std::string largeFile{"prefetch_test.txt"};
  auto [flines, fbytes]{makeLargeFile(largeFile)};
  EXPECT_LT(0, flines);
  EXPECT_LT(0, fbytes);

  size_t totalLines{0};
  {
    Manager manager;
    manager.enablePrefetch(true);

    // lines=0 with prefetch enabled = stream until EOF
    auto info{manager.start(largeFile, "auto", "text", {}, 0, 0, 0)};
    EXPECT_TRUE(info.exists);
    EXPECT_GT(info.fileSize, Manager::DEFAULT_CHUNK_SIZE);  // Ensure file spans multiple chunks

    // getNext() drains all chunks via the internal while loop — one call returns everything
    auto blocks{manager.getNext()};
    for (const auto& block : blocks)
    {
      totalLines += block->lines.size();
    }

    // All data consumed in the single getNext() call
    EXPECT_FALSE(manager.hasMore()) << "All data should be consumed after getNext()";
  }

  // Should have read all lines from the file (entire file streamed to EOF)
  EXPECT_GE(totalLines, flines);

  std::filesystem::remove(largeFile);
}

// Test: prefetch=true, lines=N -> Stream until N lines limit
TEST_F(ManagerTests, Prefetch_Enabled_LinesN_StopsAtLimit)
{
  const std::string largeFile{"prefetch_test.txt"};
  auto [flines, fbytes]{makeLargeFile(largeFile)};
  EXPECT_LT(0, flines);
  EXPECT_LT(0, fbytes);

  size_t totalLines{0};
  int chunkCount{0};
  {
    Manager manager;
    manager.enablePrefetch(true);

    // Request 50 lines - should stop at limit even with prefetch enabled
    auto info{manager.start(largeFile, "auto", "text", {}, 0, 0, 50)};
    EXPECT_TRUE(info.exists);

    while (manager.hasMore())
    {
      auto blocks{manager.getNext()};
      ++chunkCount;
      for (const auto& block : blocks)
      {
        totalLines += block->lines.size();
      }
    }
  }

  // Should have stopped early, not read the entire 1000 line file.
  // Note: Due to pipelining (read N+1 while formatting N), we may overshoot
  // the line limit by roughly one chunk's worth of lines. The key test is
  // that we stopped reading before reaching the end of the file.
  EXPECT_GE(totalLines, 50U);
  EXPECT_LT(totalLines, flines);  // Did not read the entire file
  EXPECT_LT(chunkCount, fbytes / Manager::DEFAULT_CHUNK_SIZE); // Stopped early

  std::filesystem::remove(largeFile);
}

// ============================================================================
// Backward Read Tests
//
// Backward reads continue across multiple chunks when the requested line/byte
// quota is not yet met, mirroring forward-read continuation (see
// Manager::startNextRead). This is what fixes the Debug-build PageUp-from-EOF
// under-fill: a single small (4 KB) backward chunk may not contain enough
// lines to satisfy the request, so the Manager keeps reading further back -
// each chunk ending at the previous chunk's first line's offset (NOT its raw
// chunk start, which would silently drop a trimmed fragment's bytes) -
// until either the quota is met or the start of the file is reached.
//
// A request for zero lines/bytes (no minimum) is trivially satisfied by a
// single chunk, so it never continues - there is nothing to chase.
// ============================================================================

// Test: backward read with lines=0 -> Single chunk only
TEST_F(ManagerTests, BackwardRead_Lines0_SingleChunk)
{
  const std::string largeFile{"prefetch_test.txt"};
  auto [flines, fbytes]{makeLargeFile(largeFile)};
  EXPECT_LT(0, flines);
  EXPECT_LT(0, fbytes);

  {
    Manager manager;
    EXPECT_FALSE(manager.isPrefetchEnabled());

    auto info{manager.start(largeFile, "auto", "text", {}, 0, 0, 0)};

    // Restart with backward read, lines=0
    manager.restart(info.fileSize, 0, 0, fview::ReadDirection::Backward);

    auto blocks{manager.getNext()};
    EXPECT_FALSE(blocks.empty());

    // lines=0: quota is trivially met - single chunk only.
    EXPECT_FALSE(manager.hasMore());
  }

  std::filesystem::remove(largeFile);
}

// Test: backward read with lines=N, N exceeding a single chunk's worth of lines,
// continues reading further back until the quota is met.
TEST_F(ManagerTests, BackwardRead_LinesExceedingSingleChunk_ContinuesUntilQuotaMet)
{
  const std::string largeFile{"prefetch_test.txt"};
  auto [flines, fbytes]{makeLargeFile(largeFile)};
  EXPECT_LT(0, flines);
  EXPECT_LT(0, fbytes);

  {
    Manager manager;

    auto info{manager.start(largeFile, "auto", "text", {}, 0, 0, 0)};

    // Request far more lines than a single backward chunk can contain
    // (the file spans 3 chunks, so half its lines is well beyond one chunk).
    const size_t requestedLines{flines / 2};
    manager.restart(info.fileSize, 0, requestedLines, fview::ReadDirection::Backward);

    size_t totalLines{0};
    for (const auto& block : manager.getNext())
    {
      totalLines += block->lines.size();
    }

    EXPECT_GE(totalLines, requestedLines)
      << "Backward read must continue across multiple chunks until the line quota is met";
    EXPECT_FALSE(manager.hasMore());
  }

  std::filesystem::remove(largeFile);
}

// Test: a backward line request larger than the entire file forces continuation
// all the way back to the start of the file, then stops.
TEST_F(ManagerTests, BackwardRead_RequestExceedsFileLineCount_ReachesStartOfFileAndStops)
{
  const std::string largeFile{"prefetch_test.txt"};
  auto [flines, fbytes]{makeLargeFile(largeFile)};
  EXPECT_LT(0, flines);
  EXPECT_LT(0, fbytes);

  {
    Manager manager;

    auto info{manager.start(largeFile, "auto", "text", {}, 0, 0, 0)};

    // Request far more lines than the file actually has.
    manager.restart(info.fileSize, 0, static_cast<size_t>(flines) * 2, fview::ReadDirection::Backward);

    uint64_t minOffsetSeen{info.fileSize};
    size_t totalLines{0};
    for (const auto& block : manager.getNext())
    {
      totalLines += block->lines.size();
      if (!block->lines.empty())
      {
        minOffsetSeen = std::min(minOffsetSeen, block->lines.front().fileOffset);
      }
    }

    EXPECT_FALSE(manager.hasMore()) << "Must stop once the start of the file is reached";
    EXPECT_EQ(minOffsetSeen, 0U) << "Backward continuation must reach the very start of the file";
    EXPECT_GE(totalLines, flines)
      << "Should have covered every line in the file (duplicates from overlap are OK)";
  }

  std::filesystem::remove(largeFile);
}

// Test: successive backward chunks must not silently drop file content.
//
// When the formatter trims an ambiguous leading fragment from a backward chunk (the
// 3-newline heuristic in PlainTextFormatter::processTextData), the trustworthy first
// line's fileOffset moves forward from the chunk's raw start. If the next backward read
// is anchored on the chunk's raw start instead of that first line's offset, the trimmed
// fragment is never re-fetched by any read - a real, permanent gap in the file's content,
// not just a display glitch. A line-count check alone cannot catch this (the truncated
// line still counts as one line), so this test verifies the union of every returned
// line's byte range covers the entire file with no gaps (duplicates from intentional
// overlap are fine).
TEST_F(ManagerTests, BackwardRead_MultiChunkContinuation_CoversEntireFileWithNoGaps)
{
  const std::string largeFile{"prefetch_test.txt"};
  auto [flines, fbytes]{makeLargeFile(largeFile)};
  EXPECT_LT(0, flines);
  EXPECT_LT(0, fbytes);

  {
    Manager manager;

    auto info{manager.start(largeFile, "auto", "text", {}, 0, 0, 0)};

    // Request more lines than the file has, forcing continuation all the way back.
    manager.restart(info.fileSize, 0, static_cast<size_t>(flines) * 2, fview::ReadDirection::Backward);

    std::vector<std::pair<uint64_t, uint64_t>> ranges; // [fileOffset, fileOffset+fileBytes)
    for (const auto& block : manager.getNext())
    {
      for (const auto& line : block->lines)
      {
        if (0 < line.fileBytes)
        {
          ranges.emplace_back(line.fileOffset, line.fileOffset + line.fileBytes);
        }
      }
    }

    ASSERT_FALSE(ranges.empty());
    std::sort(ranges.begin(), ranges.end());

    uint64_t coveredUpTo{0};
    for (const auto& [start, end] : ranges)
    {
      EXPECT_LE(start, coveredUpTo)
        << "Gap detected: no line covers [" << coveredUpTo << ", " << start
        << ") - that file content would never be displayed";
      coveredUpTo = std::max(coveredUpTo, end);
    }
    EXPECT_GE(coveredUpTo, info.fileSize) << "Backward continuation must cover the entire file";
  }

  std::filesystem::remove(largeFile);
}

// Test: backward read with prefetch=true -> Still single chunk (no continuation)
TEST_F(ManagerTests, BackwardRead_PrefetchEnabled_StillSingleChunk)
{
  const std::string largeFile{"prefetch_test.txt"};
  auto [flines, fbytes]{makeLargeFile(largeFile)};
  EXPECT_LT(0, flines);
  EXPECT_LT(0, fbytes);

  {
    Manager manager;
    manager.enablePrefetch(true);  // Enable prefetch

    auto info{manager.start(largeFile, "auto", "text", {}, 0, 0, 0)};

    // Restart with backward read, prefetch enabled
    manager.restart(info.fileSize, 0, 0, fview::ReadDirection::Backward);

    auto blocks{manager.getNext()};
    EXPECT_FALSE(blocks.empty());

    // lines=0, bytes=0: quota is trivially met, so prefetch has no effect on backward
    // reads (unlike forward streaming mode) - single chunk only.
    EXPECT_FALSE(manager.hasMore());
  }

  std::filesystem::remove(largeFile);
}

// Test prefetch state persists across restart
TEST_F(ManagerTests, Prefetch_StatePersistsAcrossRestart)
{
  Manager manager;

  manager.enablePrefetch(true);
  manager.start(_testFilePath, "auto", "text", {}, 0, 0, 0);

  // Restart should not change prefetch state
  manager.restart(0, 0, 100);
  EXPECT_TRUE(manager.isPrefetchEnabled());

  manager.restart(10, 0, 100, fview::ReadDirection::Backward);
  EXPECT_TRUE(manager.isPrefetchEnabled());
}

// ============================================================================
// Incomplete Line Stitching Test
//
// When a chunk ends with an incomplete line, Manager should restart the next
// read from the incomplete line's file offset (not from the next sequential byte).
// This ensures the formatter can re-read and produce the complete line.
// ============================================================================

TEST_F(ManagerTests, GetNext_IncompleteLineAtChunkBoundary_RestartsFromLineOffset)
{
  // Create a file with a line that spans read chunk boundary
  const std::string testFile{"incomplete_line_test.txt"};

  // Create a line that:  // - Starts near the end of first DEFAULT_CHUNK_SIZE (4MB) read chunk
  // - Extends into the second chunk
  // - Is small enough to fit in one 1MB formatter block when re-read
  const uint64_t paddingSize{
      Manager::DEFAULT_CHUNK_SIZE - 100};  // Leave 100 bytes free in first chunk
  const uint64_t longLineLength{
      2 * (Manager::DEFAULT_CHUNK_SIZE - paddingSize)};  // Span into second chunk

  {
    std::ofstream file(testFile, std::ios::binary);
    // Write padding lines to fill most of first chunk
    uint64_t bytesWritten{0};
    int lineNum{0};
    while (bytesWritten < paddingSize)
    {
      const std::string line{
          "Line " + std::to_string(lineNum++) + " with padding content here\n"};
      file << line;
      bytesWritten += line.size();
    }
    // Write long line that spans into chunk 2
    const std::string longLine(longLineLength, 'X');
    file << longLine << "\n";
    // Write final line
    file << "Last\n";
  }

  {
    Manager manager;
    manager.enablePrefetch(true);  // Enable to read multiple chunks
    auto info{manager.start(testFile, "auto", "text", {}, 0, 0, 0)};
    EXPECT_TRUE(info.exists);

    // getNext() drains all chunks via the internal while loop — one call returns everything
    ASSERT_TRUE(manager.hasMore());
    auto allBlocks{manager.getNext()};
    ASSERT_FALSE(allBlocks.empty()) << "Should have formatted blocks";

    // All chunks are consumed in a single getNext() call
    EXPECT_FALSE(manager.hasMore()) << "All data should be consumed";

    // Find the incomplete line produced at the chunk boundary
    uint64_t incompleteLongLineOffset{0};
    bool foundIncomplete{false};
    size_t incompleteBlockIdx{0};

    for (size_t bi{0}; bi < allBlocks.size(); ++bi)
    {
      const auto& block{allBlocks[bi]};
      if (!block->lines.empty() && block->lines.back().isIncomplete)
      {
        foundIncomplete = true;
        incompleteLongLineOffset = block->lines.back().fileOffset;
        incompleteBlockIdx = bi;
      }
    }

    ASSERT_TRUE(foundIncomplete) << "Should contain an incomplete line at the chunk boundary";

    // After the incomplete block, the restart must produce a block starting at the
    // same file offset whose first line is the complete version of the long line
    bool foundRestartBlock{false};
    for (size_t bi{incompleteBlockIdx + 1}; bi < allBlocks.size(); ++bi)
    {
      const auto& block{allBlocks[bi]};
      if (!block->lines.empty() && block->lines.front().fileOffset == incompleteLongLineOffset)
      {
        foundRestartBlock = true;
        EXPECT_FALSE(block->lines.front().isIncomplete)
          << "Restarted long line should be complete";
        break;
      }
    }
    ASSERT_TRUE(foundRestartBlock) << "Should have a restart block at the incomplete line's offset";

    // The very last line should be the end-of-file marker
    ASSERT_FALSE(allBlocks.back()->lines.empty());
    EXPECT_TRUE(allBlocks.back()->lines.back().isEndOfFile)
      << "Last line should be the end-of-file marker";
  }

  std::filesystem::remove(testFile);
}

// ============================================================================
// Prefetch / no-limits drain tests
//
// These tests guard against the bug where a job (ExportJob, PrintJob, CLI)
// starts Manager with no byte/line limits and without calling enablePrefetch().
// startNextRead() returns false after the first chunk in that configuration,
// so only the first ~chunkSize bytes are processed.
// ============================================================================

namespace
{
/// Helper: create a file that spans at least two debug chunks.
/// Returns {filePath, expectedLineCount} and registers the path for cleanup.
std::pair<std::string, size_t> makeMultiChunkFile()
{
  const std::string path{"test_multiChunk.txt"};
  std::ofstream file{path, std::ios::binary};

  // Write lines until we exceed 2× the chunk size.
  // Each line is fixed-width so we can predict the count.
  size_t lines{0};
  while (static_cast<uint64_t>(file.tellp()) <= 2 * Manager::DEFAULT_CHUNK_SIZE)
  {
    file << "MultiChunkLine " << ++lines << "\n";
  }
  return {path, lines};
}
}  // namespace

// Without enablePrefetch the manager returns only the first chunk's data when
// no byte/line limits are set.  This is the pre-fix behaviour that the bug
// exploited — the test documents the constraint rather than asserting EOF.
TEST_F(ManagerTests, Prefetch_Disabled_NoLimits_StopsAfterFirstChunk)
{
  const auto [path, totalLines]{makeMultiChunkFile()};

  size_t linesRead{0};
  {
    Manager manager;
    // prefetch stays disabled (default)
    manager.start(path, "auto", "text", {}, 0, 0, 0);

    while (manager.hasMore())
    {
      for (const auto& block : manager.getNext())
      {
        if (block)
        {
          linesRead += block->lines.size();
        }
      }
    }
  }  // manager destroyed here — file handle released

  // Without prefetch the manager drains only one chunk — far fewer lines than
  // the full file contains.
  EXPECT_LT(linesRead, totalLines)
    << "Without prefetch, manager should NOT read the entire multi-chunk file";

  std::filesystem::remove(path);
}

// With enablePrefetch(true) the manager drains all chunks and returns every
// line.  This is the behaviour that ExportJob, PrintJob, and the CLI all rely
// on when they call enablePrefetch(true) before start().
TEST_F(ManagerTests, Prefetch_Enabled_NoLimits_ReturnsAllLines)
{
  const auto [path, totalLines]{makeMultiChunkFile()};

  size_t linesRead{0};
  {
    Manager manager;
    manager.enablePrefetch(true);
    manager.start(path, "auto", "text", {}, 0, 0, 0);

    while (manager.hasMore())
    {
      for (const auto& block : manager.getNext())
      {
        if (block)
        {
          linesRead += block->lines.size();
        }
      }
    }
  }  // manager destroyed here — file handle released

  // The file ends with a newline so the last line is the EOF marker —
  // account for ±1 to stay robust across platforms.
  EXPECT_GE(linesRead, totalLines)
    << "With prefetch enabled, manager must read the entire multi-chunk file";

  std::filesystem::remove(path);
}

// A file larger than one chunk with no newlines must not cause an infinite read loop.
// Without the guard in getNext(), the incomplete line's fileOffset equals the chunk's
// start offset, triggering a seek back to the same position on every iteration.
// With the guard, CONTINUE_AT_CURRENT is used instead, advancing by one chunk each time.
TEST_F(ManagerTests, GetNext_FileWithNoNewlines_MakesForwardProgress)
{
  const std::string path{"no_newlines.txt"};
  {
    std::ofstream file{path, std::ios::binary};
    const std::string content(Manager::DEFAULT_CHUNK_SIZE + 100, 'x');
    file.write(content.data(), static_cast<std::streamsize>(content.size()));
  }

  Manager manager;
  manager.start(path, "auto", "text", {}, 0, 0, 10);

  const auto blocks{manager.getNext()};

  // Collect all line offsets for diagnostics.
  // In Debug (4 KB chunks) one chunk → one truncated line → 2 lines total.
  // In Release (4 MB chunks) one chunk fills several ~1 MB formatter buffers → 4+ lines total.
  // The exact number of buffers (and where the incomplete-line restart lands) depends on how
  // many usable bytes std::string::reserve() grants per buffer, which is stdlib-defined and
  // differs between libstdc++ (exact match) and MSVC STL (rounds up) — so line *count* and the
  // last line's *start* offset are not portable things to assert on.
  // Either way the guard must prevent re-reading the same file region.
  std::vector<uint64_t> offsets;
  uint64_t maxCoveredOffset{0};
  for (const auto& block : blocks)
  {
    for (size_t lineIndex{0}; lineIndex < block->lines.size(); ++lineIndex)
    {
      const auto& information{block->getLine(lineIndex).information};
      offsets.push_back(information.fileOffset);
      maxCoveredOffset = std::max(maxCoveredOffset, information.nextOffset());
    }
  }

  // At least 2 lines must be produced (we have more than one chunk).
  ASSERT_GE(offsets.size(), 2U);

  // First line must start at the beginning of the file.
  EXPECT_EQ(offsets.front(), 0U);

  // The union of all returned lines' byte ranges must extend past the first physical
  // chunk — proves we advanced past it, regardless of how many formatter buffers that took.
  EXPECT_GE(maxCoveredOffset, static_cast<uint64_t>(Manager::DEFAULT_CHUNK_SIZE));

  // Last line must be marked as end-of-file — proves we reached the end.
  EXPECT_TRUE(blocks.back()->lines.back().isEndOfFile);

  // Core forward-progress check: without the guard every re-read returns to offset 0,
  // so all offsets cluster at 0.  With the guard the maximum offset exceeds the minimum.
  EXPECT_LT(offsets.front(), offsets.back())
    << "Guard failed: last line is not beyond first line — possible infinite re-read";
}

// ============================================================================
// BackThenForward Read Tests
//
// BackThenForward reads one backward chunk for context (lines ending at the
// target offset), resets the line counter, then continues reading forward.
// This is used by GoTo offset to ensure lines above the target position are
// properly bounded — not fragments starting mid-line.
//
// Key invariants:
//   1. Result contains lines from before the target offset (backward context).
//   2. Result contains lines at/after the target offset (forward viewport).
//   3. The forward phase runs with a full line budget (counter reset), so
//      it produces at least `requestedLines` forward lines regardless of
//      how many lines the backward chunk contributed.
// ============================================================================

// Test: both backward context and forward content are present in the result.
// The test file is smaller than one chunk, so the backward read reads the
// entire file.  Lines at offsets both below and above midOffset must be present.
TEST_F(ManagerTests, BackThenForward_Basic_HasLinesBeforeAndAfterOffset)
{
  // "Line 1\nLine 2\nLine 3\nLine 4\nLine 5\n"
  // Offset 14 is the exact start of "Line 3" — a known line boundary.
  constexpr uint64_t MID_OFFSET{14};

  Manager manager;
  manager.start(_testFilePath, "auto", "text", {}, 0, 0, 100);
  manager.getNext();

  manager.restart(MID_OFFSET, 0, 100, ReadDirection::BackThenForward);
  auto blocks{manager.getNext()};

  ASSERT_FALSE(blocks.empty());

  bool hasLineBefore{false};
  bool hasLineAtOrAfter{false};
  for (const auto& block : blocks)
  {
    for (const auto& line : block->lines)
    {
      if (line.fileOffset < MID_OFFSET)
      {
        hasLineBefore = true;
      }
      if (MID_OFFSET <= line.fileOffset)
      {
        hasLineAtOrAfter = true;
      }
    }
  }

  EXPECT_TRUE(hasLineBefore) << "Backward context lines (fileOffset < MID_OFFSET) must be present";
  EXPECT_TRUE(hasLineAtOrAfter) << "Forward lines (fileOffset >= MID_OFFSET) must be present";
}

// Test: the forward phase of BackThenForward produces at least `requestedLines`
// forward lines.  This validates the counter-reset in startNextRead().
//
// On a large file (> 1 chunk) the backward chunk produces roughly one chunk's
// worth of lines.  Without the counter reset, those lines would be counted
// against `requestedLines` and the forward phase would never start (the budget
// is exhausted before the phase transition).  With the reset the forward phase
// gets a fresh budget and continues until `requestedLines` are collected.
TEST_F(ManagerTests, BackThenForward_ForwardPhase_ProducesAtLeastRequestedLines)
{
  const std::string largeFile{"btf_counter_reset.txt"};
  auto [totalLines, totalBytes]{makeLargeFile(largeFile)};

  // Choose a midpoint well into the file so the backward chunk has content.
  const uint64_t midOffset{totalBytes / 2};

  // Request fewer lines than a single chunk produces (~80 in debug mode with
  // 4 KB chunks and ~50-byte lines).  Without the counter reset the backward
  // chunk exhausts the budget and the forward phase never runs.
  constexpr size_t REQUESTED_LINES{30};

  size_t forwardLines{0};
  size_t returnedLines{0};
  size_t errorLines{0};
  size_t blockCount{0};
  {
    Manager manager;
    // Check the open and the size: a fixture that did not reach the disk intact makes
    // midOffset point past EOF, and the forward phase then finds nothing — a failure
    // that looks identical to a broken counter reset but is not one.
    const auto info{manager.start(largeFile, "auto", "text", {}, 0, 0, 0)};
    ASSERT_TRUE(info.exists) << "cannot open " << largeFile << ": " << info.errorMessage;
    ASSERT_EQ(totalBytes, info.fileSize)
      << "fixture on disk is not the size makeLargeFile reported, so midOffset is wrong";
    manager.getNext();

    manager.restart(midOffset, 0, REQUESTED_LINES, ReadDirection::BackThenForward);
    const auto blocks{manager.getNext()};
    blockCount = blocks.size();

    for (const auto& block : blocks)
    {
      for (const auto& line : block->lines)
      {
        ++returnedLines;
        if (line.isErrorMessage)
        {
          ++errorLines;
        }
        if (midOffset <= line.fileOffset)
        {
          ++forwardLines;
        }
      }
    }
  }

  // Separate the read failing from the behaviour under test. Both show up as zero
  // forward lines, and only one of them is this test's business.
  EXPECT_EQ(0U, errorLines)
    << "the read reported an error, so the counter reset is not implicated";

  // The forward phase must deliver at least the requested line count.
  // Without the counter reset this would be 0 (no forward phase at all).
  EXPECT_LE(REQUESTED_LINES, forwardLines)
    << "counter reset may be broken — but check these first: " << forwardLines
    << " forward of " << returnedLines << " lines returned in " << blockCount
    << " block(s), " << errorLines << " error line(s), midOffset " << midOffset
    << " in a " << totalBytes << "-byte fixture of " << totalLines << " lines";

  std::filesystem::remove(largeFile);
}

// Test: BackThenForward at offset 0 does not crash and returns data.
// At position 0 the backward chunk has no preceding bytes; the forward phase
// must still proceed normally and return the file's content.
TEST_F(ManagerTests, BackThenForward_AtOffsetZero_ReturnsData)
{
  Manager manager;
  manager.start(_testFilePath, "auto", "text", {}, 0, 0, 100);
  manager.getNext();

  manager.restart(0, 0, 100, ReadDirection::BackThenForward);
  auto blocks{manager.getNext()};

  size_t lineCount{0};
  for (const auto &block : blocks)
  {
    lineCount += block->lines.size();
  }

  EXPECT_GT(lineCount, 0U) << "BackThenForward at offset 0 must still return file data";
}

// Test: forward lines from BackThenForward match a direct forward read at the
// same offset.  Both reads start the formatter at `midOffset`, so the lines
// at/after that offset must be identical regardless of what the backward phase
// added before them.
TEST_F(ManagerTests, BackThenForward_ForwardLines_MatchDirectForwardRead)
{
  // Use a line-boundary offset so neither read has an incomplete first line.
  // "Line 1\n" = 7 bytes, so offset 7 is the exact start of "Line 2".
  constexpr uint64_t MID_OFFSET{7};

  auto collectForwardLines{[&](ReadDirection dir) -> std::vector<std::string>
  {
    Manager manager;
    manager.start(_testFilePath, "auto", "text", {}, 0, 0, 100);
    manager.getNext();
    manager.restart(MID_OFFSET, 0, 100, dir);
    auto blocks{manager.getNext()};

    std::vector<std::string> lines;
    for (const auto& block : blocks)
    {
      for (size_t i{0}; i < block->lines.size(); ++i)
      {
        const auto& descriptor{block->lines[i]};
        if (MID_OFFSET <= descriptor.fileOffset)
        {
          lines.emplace_back(block->getLine(i).text);
        }
      }
    }
    return lines;
  }};

  auto btfLines{collectForwardLines(ReadDirection::BackThenForward)};
  auto fwdLines{collectForwardLines(ReadDirection::Forward)};

  ASSERT_FALSE(btfLines.empty());
  ASSERT_FALSE(fwdLines.empty());

  // The forward portions must be identical.
  EXPECT_EQ(btfLines, fwdLines)
    << "Forward lines from BackThenForward must match a direct forward read at the same offset";
}

// ============================================================================
// createFormatter — the name-to-instance factory
//
// Public so a settings dialog can ask a formatter for its option set
// instead of showing only what a previous save happened to write. These tests
// pin the option vocabulary each formatter advertises, because that is what the
// dialog renders: a key going missing here silently empties a row of the
// Formatting tab, which no GUI test would catch (guilinux/ is not in the test
// target, and the Win32 tab is hand-rolled).
// ============================================================================

TEST_F(ManagerTests, CreateFormatter_UnknownName_ReturnsNull)
{
  EXPECT_EQ(nullptr, Manager::createFormatter("nonesuch"));
  EXPECT_EQ(nullptr, Manager::createFormatter(""));
}

TEST_F(ManagerTests, CreateFormatter_KnownNames_AdvertiseTheirPersistentOptions)
{
  struct Expectation
  {
    std::string name{};
    std::set<std::string> keys{};
  };

  // Persistent keys only: '*'-prefixed runtime keys are injected by the GUI and
  // stripped before display, so they are deliberately not asserted here.
  const std::vector<Expectation> expectations{
    {.name = "text", .keys = {"wrap:bool", "width:int", "tab-width:int", "encoding:str"}},
    {.name = "hex", .keys = {"bytes-per-line:int", "uppercase:bool", "group-by:int"}},
    {.name = "strings", .keys = {"min-length:int"}},
  };

  for (const auto& expected : expectations)
  {
    const auto formatter{Manager::createFormatter(expected.name)};
    ASSERT_NE(nullptr, formatter) << "no formatter for '" << expected.name << "'";

    auto options{formatter->getOptions()};
    fview::optionNames::removeRuntimeOptions(options);

    for (const auto& key : expected.keys)
    {
      EXPECT_TRUE(options.contains(key))
        << "formatter '" << expected.name << "' no longer advertises '" << key
        << "' — the settings dialog renders exactly this set, so the row vanishes";
    }
  }
}
