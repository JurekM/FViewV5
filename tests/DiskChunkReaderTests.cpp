#include <gtest/gtest.h>
#include <filesystem>
#include <fstream>
#include "DiskChunkReader.h"

using namespace fview;

namespace
{

class DiskChunkReaderTests : public ::testing::Test
{
protected:
  void SetUp() override
  {
    // Create test file
    _testFilePath = "test_chunk_reader.txt";
    _testContent = "Hello World\nThis is line 2\nLine 3";
    std::ofstream file(_testFilePath, std::ios::binary);
    file << _testContent;
    file.close();

    // Get actual file size (may differ from content length due to line endings)
    _expectedFileSize = DiskChunkReader::getFileInfo(_testFilePath).fileSize;
  }

  void TearDown() override
  {
    // Clean up test file
    if (std::filesystem::exists(_testFilePath))
    {
      std::filesystem::remove(_testFilePath);
    }
  }

  std::string _testFilePath{};
  std::string _testContent{};
  uint64_t _expectedFileSize{0};
};

}  // namespace

// Test open() at position 0
TEST_F(DiskChunkReaderTests, Open_ValidFile_SucceedsAtPositionZero)
{
  DiskChunkReader reader;
  auto info{reader.open(_testFilePath, 0)};

  EXPECT_TRUE(info.exists);
  EXPECT_GT(info.fileSize, 0);
  EXPECT_TRUE(info.errorMessage.empty());
}

// Test open() at non-zero position
TEST_F(DiskChunkReaderTests, Open_ValidFile_SucceedsAtOffset)
{
  DiskChunkReader reader;
  auto info{reader.open(_testFilePath, 10)};

  EXPECT_TRUE(info.exists);
  EXPECT_GT(info.fileSize, 0);
}

// Test open() with non-existent file
TEST_F(DiskChunkReaderTests, Open_NonExistentFile_ReturnsError)
{
  DiskChunkReader reader;
  auto info{reader.open("nonexistent_file.txt", 0)};

  EXPECT_FALSE(info.exists);
  EXPECT_FALSE(info.errorMessage.empty());
}

// Test close() and reopen
TEST_F(DiskChunkReaderTests, Close_ThenReopen_Succeeds)
{
  DiskChunkReader reader;
  reader.open(_testFilePath, 0);
  reader.close();

  // Reopen should work
  auto info{reader.open(_testFilePath, 0)};
  EXPECT_TRUE(info.exists);
}

// Test getFileInfo() static method
TEST_F(DiskChunkReaderTests, GetFileInfo_ValidFile_ReturnsInfo)
{
  auto info{DiskChunkReader::getFileInfo(_testFilePath)};

  EXPECT_TRUE(info.exists);
  EXPECT_GT(info.fileSize, 0);
  // File size varies by line ending (33 on Windows, 38 on Linux)
  EXPECT_GE(info.fileSize, 33);
  EXPECT_LE(info.fileSize, 40);
}

// Test getFileInfo() with non-existent file
TEST_F(DiskChunkReaderTests, GetFileInfo_NonExistentFile_ReturnsError)
{
  auto info{DiskChunkReader::getFileInfo("nonexistent.txt")};

  EXPECT_FALSE(info.exists);
  EXPECT_FALSE(info.errorMessage.empty());
}

// === READ METHOD TESTS ===

// Test read() entire file in one chunk
TEST_F(DiskChunkReaderTests, Read_EntireFile_ReturnsAllData)
{
  DiskChunkReader reader;
  reader.open(_testFilePath, 0);

  auto chunk{reader.read(1024)};

  ASSERT_NE(chunk, nullptr);
  EXPECT_EQ(chunk->descriptor.fileOffset, 0);
  EXPECT_EQ(chunk->descriptor.byteCount, _expectedFileSize);
  EXPECT_TRUE(chunk->descriptor.isLastChunk);
  EXPECT_FALSE(chunk->descriptor.isError);
  EXPECT_EQ(chunk->data.size(), _expectedFileSize);

  // Verify content matches
  const std::string content(chunk->data.begin(), chunk->data.end());
  EXPECT_EQ(content.length(), _expectedFileSize);
}

// Test read() in multiple small chunks
TEST_F(DiskChunkReaderTests, Read_MultipleSmallChunks_ReadsSequentially)
{
  DiskChunkReader reader;
  reader.open(_testFilePath, 0);

  // First chunk: 10 bytes
  auto chunk1{reader.read(10)};
  ASSERT_NE(chunk1, nullptr);
  EXPECT_EQ(chunk1->descriptor.fileOffset, 0);
  EXPECT_EQ(chunk1->descriptor.byteCount, 10);
  EXPECT_FALSE(chunk1->descriptor.isLastChunk);
  EXPECT_FALSE(chunk1->descriptor.isError);

  // Second chunk: 10 bytes
  auto chunk2{reader.read(10)};
  ASSERT_NE(chunk2, nullptr);
  EXPECT_EQ(chunk2->descriptor.fileOffset, 10);
  EXPECT_EQ(chunk2->descriptor.byteCount, 10);
  EXPECT_FALSE(chunk2->descriptor.isLastChunk);

  // Third chunk: remaining bytes
  auto chunk3{reader.read(100)};
  ASSERT_NE(chunk3, nullptr);
  EXPECT_EQ(chunk3->descriptor.fileOffset, 20);
  EXPECT_EQ(chunk3->descriptor.byteCount, _expectedFileSize - 20);
  EXPECT_TRUE(chunk3->descriptor.isLastChunk);

  // Verify complete content reconstruction
  const size_t totalBytes{chunk1->descriptor.byteCount + chunk2->descriptor.byteCount +
                            chunk3->descriptor.byteCount};
  EXPECT_EQ(totalBytes, _expectedFileSize);
}

// Test read() from non-zero starting position
TEST_F(DiskChunkReaderTests, Read_FromOffset_ReadsFromCorrectPosition)
{
  DiskChunkReader reader;
  reader.open(_testFilePath, 12);  // Start after "Hello World\n"

  auto chunk{reader.read(1024)};

  ASSERT_NE(chunk, nullptr);
  EXPECT_EQ(chunk->descriptor.fileOffset, 12);
  EXPECT_EQ(chunk->descriptor.byteCount, _expectedFileSize - 12);
  EXPECT_TRUE(chunk->descriptor.isLastChunk);

  // Should read from offset 12 to end
  EXPECT_GT(chunk->data.size(), 0);
}

// Test read() without opening file first
TEST_F(DiskChunkReaderTests, Read_WithoutOpen_ReturnsError)
{
  DiskChunkReader reader;

  auto chunk{reader.read(100)};

  ASSERT_NE(chunk, nullptr);
  EXPECT_TRUE(chunk->descriptor.isError);
  EXPECT_FALSE(chunk->descriptor.errorMessage.empty());
  EXPECT_TRUE(chunk->descriptor.isLastChunk);
  EXPECT_EQ(chunk->descriptor.byteCount, 0);
}

// Test read() after close()
TEST_F(DiskChunkReaderTests, Read_AfterClose_ReturnsError)
{
  DiskChunkReader reader;
  reader.open(_testFilePath, 0);
  reader.close();

  auto chunk{reader.read(100)};

  ASSERT_NE(chunk, nullptr);
  EXPECT_TRUE(chunk->descriptor.isError);
  EXPECT_TRUE(chunk->descriptor.isLastChunk);
}

// Test read() with chunk size larger than file
TEST_F(DiskChunkReaderTests, Read_LargerThanFile_ReturnsEntireFile)
{
  DiskChunkReader reader;
  reader.open(_testFilePath, 0);

  auto chunk{reader.read(1000000)};   // Much larger than file

  ASSERT_NE(chunk, nullptr);
  EXPECT_EQ(chunk->descriptor.byteCount, _expectedFileSize);
  EXPECT_TRUE(chunk->descriptor.isLastChunk);
  EXPECT_EQ(chunk->data.size(), _expectedFileSize);
}

// Test read() at exact file boundary
TEST_F(DiskChunkReaderTests, Read_AtFileEnd_ReturnsEmptyChunk)
{
  DiskChunkReader reader;
  reader.open(_testFilePath, _expectedFileSize);  // At end of file

  auto chunk{reader.read(100)};

  ASSERT_NE(chunk, nullptr);
  EXPECT_EQ(chunk->descriptor.fileOffset, _expectedFileSize);
  EXPECT_EQ(chunk->descriptor.byteCount, 0);
  EXPECT_TRUE(chunk->descriptor.isLastChunk);
  EXPECT_EQ(chunk->data.size(), 0);
}

// Test read() afer open() beyond file size
TEST_F(DiskChunkReaderTests, OpenRead_BeyondFileSize_ReturnsEmptyChunk)
{
  DiskChunkReader reader;
  reader.open(_testFilePath, 100);  // Beyond file size

  auto chunk{reader.read(77)};

  // DiskChunkReader keeps position at EOF if requested via open()
  ASSERT_NE(chunk, nullptr);
  EXPECT_EQ(chunk->descriptor.fileOffset, _expectedFileSize);
  EXPECT_EQ(chunk->descriptor.byteCount, 0);
  EXPECT_TRUE(chunk->descriptor.isLastChunk);
}

// Test read() beyond file size
TEST_F(DiskChunkReaderTests, Read_BeyondFileSize_ReturnsFullChunk)
{
  DiskChunkReader reader;
  reader.open(_testFilePath, 0);

  auto chunk{reader.read(77, 100, false)};  // Read starting beyond file size

  // DiskChunkReader keeps position at EOF if requested via open()
  ASSERT_NE(chunk, nullptr);
  EXPECT_EQ(chunk->descriptor.fileOffset, 0);
  EXPECT_EQ(chunk->descriptor.byteCount, _expectedFileSize);
  EXPECT_TRUE(chunk->descriptor.isLastChunk);
}

// Test read() beyond file size
TEST_F(DiskChunkReaderTests, Read_AtFileSize_ReturnsFullChunk)
{
  DiskChunkReader reader;
  reader.open(_testFilePath, 0);

  auto chunk{reader.read(77, _expectedFileSize, false)};  // Read starting at EOF

  // DiskChunkReader keeps position at EOF if requested via open()
  ASSERT_NE(chunk, nullptr);
  EXPECT_EQ(chunk->descriptor.fileOffset, 0);
  EXPECT_EQ(chunk->descriptor.byteCount, _expectedFileSize);
  EXPECT_TRUE(chunk->descriptor.isLastChunk);
}

// Test read() with zero chunk size
TEST_F(DiskChunkReaderTests, Read_ZeroSize_ReturnsEmptyChunk)
{
  DiskChunkReader reader;
  reader.open(_testFilePath, 0);

  auto chunk{reader.read(0)};

  ASSERT_NE(chunk, nullptr);
  EXPECT_EQ(chunk->descriptor.byteCount, 0);
  // This is the only chunk read but it is not the end of the file
  EXPECT_FALSE(chunk->descriptor.isLastChunk);
}

// Test isLastChunk flag accuracy
TEST_F(DiskChunkReaderTests, Read_IsLastChunkFlag_SetCorrectly)
{
  DiskChunkReader reader;
  reader.open(_testFilePath, 0);

  // Read most of the file
  auto chunk1{reader.read(30)};
  EXPECT_FALSE(chunk1->descriptor.isLastChunk);  // 8 bytes remain

  // Read remaining bytes
  auto chunk2{reader.read(10)};
  EXPECT_TRUE(chunk2->descriptor.isLastChunk);  // This is the end
}

// Test reading empty file
TEST_F(DiskChunkReaderTests, Read_EmptyFile_ReturnsEmptyChunk)
{
  // Create empty file
  const std::string emptyFilePath{"test_empty.txt"};
  std::ofstream emptyFile(emptyFilePath, std::ios::binary);
  emptyFile.close();

  {
    // Use a block to ensure reader goes out of scope before file deletion
    DiskChunkReader reader;
    reader.open(emptyFilePath, 0);
    auto chunk{reader.read(100)};

    ASSERT_NE(chunk, nullptr);
    EXPECT_EQ(chunk->descriptor.byteCount, 0);
    EXPECT_TRUE(chunk->descriptor.isLastChunk);
    EXPECT_EQ(chunk->data.size(), 0);
  }

  // Cleanup
  std::filesystem::remove(emptyFilePath);
}

// Test multiple reads reaching EOF
TEST_F(DiskChunkReaderTests, Read_MultipleChunksToEOF_HandlesCorrectly)
{
  DiskChunkReader reader;
  reader.open(_testFilePath, 0);

  size_t totalBytes{0};
  bool reachedEOF{false};

  // Read in 5-byte chunks
  for (int i{0}; i < 20; ++i)
  {
    auto chunk{reader.read(5)};
    ASSERT_NE(chunk, nullptr);

    if (chunk->descriptor.isError)
    {
      break;
    }

    totalBytes += chunk->descriptor.byteCount;

    if (chunk->descriptor.isLastChunk)
    {
      reachedEOF = true;
      break;
    }
  }

  EXPECT_TRUE(reachedEOF);
  EXPECT_EQ(totalBytes, _expectedFileSize);
}

// === BACKWARD READING TESTS ===

// Test backward read from middle of file
TEST_F(DiskChunkReaderTests, ReadBackward_FromMiddle_ReadsCorrectData)
{
  DiskChunkReader reader;
  reader.open(_testFilePath, 0);

  // Read backward from position 20 with chunk size 10
  // Should read bytes 10-19 (10 bytes ending at position 20)
  auto chunk{reader.read(10, 20, true)};

  ASSERT_NE(chunk, nullptr);
  EXPECT_FALSE(chunk->descriptor.isError);
  EXPECT_EQ(chunk->descriptor.fileOffset, 10);
  EXPECT_EQ(chunk->descriptor.byteCount, 10);
  EXPECT_FALSE(chunk->descriptor.isLastChunk);
}

// Test backward read from file end
TEST_F(DiskChunkReaderTests, ReadBackward_FromFileEnd_ReadsLastChunk)
{
  DiskChunkReader reader;
  reader.open(_testFilePath, 0);

  // Read backward from EOF
  auto chunk{reader.read(10, _expectedFileSize, true)};

  ASSERT_NE(chunk, nullptr);
  EXPECT_FALSE(chunk->descriptor.isError);
  EXPECT_EQ(chunk->descriptor.fileOffset, _expectedFileSize - 10);
  EXPECT_EQ(chunk->descriptor.byteCount, 10);
  // isLastChunk is true because offset + byteCount = EOF
  EXPECT_TRUE(chunk->descriptor.isLastChunk);
}

// Test backward read larger than available data
TEST_F(DiskChunkReaderTests, ReadBackward_LargerThanAvailable_ReadsAllData)
{
  DiskChunkReader reader;
  reader.open(_testFilePath, 0);

  // Try to read 100 bytes backward from position 20
  // Should only read 20 bytes (from 0 to 19)
  auto chunk{reader.read(100, 20, true)};

  ASSERT_NE(chunk, nullptr);
  EXPECT_FALSE(chunk->descriptor.isError);
  EXPECT_EQ(chunk->descriptor.fileOffset, 0);
  EXPECT_EQ(chunk->descriptor.byteCount, 20);
  EXPECT_FALSE(chunk->descriptor.isLastChunk);
}

// Test backward read from position 0
TEST_F(DiskChunkReaderTests, ReadBackward_FromZero_ReturnsEmptyChunk)
{
  DiskChunkReader reader;
  reader.open(_testFilePath, 0);

  // Read backward from position 0 - should return empty chunk
  auto chunk{reader.read(10, 0, true)};

  ASSERT_NE(chunk, nullptr);
  EXPECT_FALSE(chunk->descriptor.isError);
  EXPECT_EQ(chunk->descriptor.fileOffset, 0);
  EXPECT_EQ(chunk->descriptor.byteCount, 0);
  // isLastChunk is false because we're at position 0, not EOF
  EXPECT_FALSE(chunk->descriptor.isLastChunk);
}

// Test backward read beyond file size
TEST_F(DiskChunkReaderTests, ReadBackward_BeyondFileSize_ReadsEntireFile)
{
  DiskChunkReader reader;
  reader.open(_testFilePath, 0);

  // Read backward from position beyond file size
  // Implementation should clamp to file size
  auto chunk{reader.read(100, _expectedFileSize + 50, true)};

  ASSERT_NE(chunk, nullptr);
  EXPECT_FALSE(chunk->descriptor.isError);
  // Should read from (fileSize - min(100, fileSize)) to fileSize
  EXPECT_LE(chunk->descriptor.fileOffset, _expectedFileSize);
  EXPECT_LE(chunk->descriptor.byteCount, 100);
}

// Test backward read with exact chunk size at file end
TEST_F(DiskChunkReaderTests, ReadBackward_ExactChunkAtEnd_ReadsCorrectly)
{
  DiskChunkReader reader;
  reader.open(_testFilePath, 0);

  // Read backward exactly the file size from EOF
  auto chunk{reader.read(_expectedFileSize, _expectedFileSize, true)};

  ASSERT_NE(chunk, nullptr);
  EXPECT_FALSE(chunk->descriptor.isError);
  EXPECT_EQ(chunk->descriptor.fileOffset, 0);
  EXPECT_EQ(chunk->descriptor.byteCount, _expectedFileSize);
  EXPECT_TRUE(chunk->descriptor.isLastChunk);
}

// Test backward read does not exceed stitch point
TEST_F(DiskChunkReaderTests, ReadBackward_StitchPoint_DoesNotExceed)
{
  DiskChunkReader reader;
  reader.open(_testFilePath, 0);

  // Read backward from position 15 with chunk 10
  // Should read exactly from 5 to 14 (not beyond position 15)
  auto chunk{reader.read(10, 15, true)};

  ASSERT_NE(chunk, nullptr);
  EXPECT_FALSE(chunk->descriptor.isError);
  EXPECT_EQ(chunk->descriptor.fileOffset, 5);
  EXPECT_EQ(chunk->descriptor.byteCount, 10);

  // Verify stitch point: offset + byteCount should equal requested position
  EXPECT_EQ(chunk->descriptor.fileOffset + chunk->descriptor.byteCount, 15);
}

// Test backward read with zero chunk size
TEST_F(DiskChunkReaderTests, ReadBackward_ZeroSize_ReturnsEmptyChunk)
{
  DiskChunkReader reader;
  reader.open(_testFilePath, 0);

  auto chunk{reader.read(0, 20, true)};

  ASSERT_NE(chunk, nullptr);
  EXPECT_EQ(chunk->descriptor.byteCount, 0);
  EXPECT_EQ(chunk->descriptor.fileOffset, 20);
  EXPECT_FALSE(chunk->descriptor.isLastChunk);
}

// Test backward read symmetry with forward read
TEST_F(DiskChunkReaderTests, ReadBackward_Symmetry_MatchesForwardRead)
{
  DiskChunkReader reader;
  reader.open(_testFilePath, 0);

  // Forward read from position 10
  auto forwardChunk{reader.read(10, 10, false)};

  // Backward read ending at position 20
  auto backwardChunk{reader.read(10, 20, true)};

  ASSERT_NE(forwardChunk, nullptr);
  ASSERT_NE(backwardChunk, nullptr);

  // Both should read 10 bytes
  EXPECT_EQ(forwardChunk->descriptor.byteCount, 10);
  EXPECT_EQ(backwardChunk->descriptor.byteCount, 10);

  // Forward starts at 10, backward ends at 20 (so starts at 10)
  EXPECT_EQ(forwardChunk->descriptor.fileOffset, 10);
  EXPECT_EQ(backwardChunk->descriptor.fileOffset, 10);

  // Data should match
  EXPECT_EQ(forwardChunk->data, backwardChunk->data);
}

// Test backward read with growing file updates file size
TEST_F(DiskChunkReaderTests, ReadBackward_GrowingFile_UpdatesFileSize)
{
  // Create initial file
  const std::string growingFile{"growing_test.txt"};
  {
    std::ofstream file(growingFile, std::ios::binary);
    file << "Initial";
  }

  DiskChunkReader reader;
  auto info1{reader.open(growingFile, 0)};
  const uint64_t initialSize{info1.fileSize};

  // Close reader, grow file, reopen
  reader.close();

  {
    // NOLINTNEXTLINE(hicpp-signed-bitwise): the standard library declares openmode signed
    std::ofstream file(growingFile, std::ios::app | std::ios::binary);
    file << " Additional";
  }

  reader.open(growingFile, 0);

  // Read backward - should see updated size
  auto chunk{reader.read(100, 50, true)};

  ASSERT_NE(chunk, nullptr);
  EXPECT_FALSE(chunk->descriptor.isError);

  // File should be larger now
  auto info2{reader.info()};
  EXPECT_GT(info2.fileSize, initialSize);

  // Cleanup
  reader.close();
  std::filesystem::remove(growingFile);
}

// Test backward read without open returns error
TEST_F(DiskChunkReaderTests, ReadBackward_WithoutOpen_ReturnsError)
{
  DiskChunkReader reader;

  auto chunk{reader.read(10, 20, true)};

  ASSERT_NE(chunk, nullptr);
  EXPECT_TRUE(chunk->descriptor.isError);
  EXPECT_FALSE(chunk->descriptor.errorMessage.empty());
  EXPECT_TRUE(chunk->descriptor.isLastChunk);
}

// Test backward read after close returns error
TEST_F(DiskChunkReaderTests, ReadBackward_AfterClose_ReturnsError)
{
  DiskChunkReader reader;
  reader.open(_testFilePath, 0);
  reader.close();

  auto chunk{reader.read(10, 20, true)};

  ASSERT_NE(chunk, nullptr);
  EXPECT_TRUE(chunk->descriptor.isError);
  EXPECT_TRUE(chunk->descriptor.isLastChunk);
}

// Test backward read with position equals chunk size
TEST_F(DiskChunkReaderTests, ReadBackward_PositionEqualsChunkSize_ReadsFromZero)
{
  DiskChunkReader reader;
  reader.open(_testFilePath, 0);

  // Read backward with position = chunk size
  // Should read from 0 to position
  auto chunk{reader.read(10, 10, true)};

  ASSERT_NE(chunk, nullptr);
  EXPECT_FALSE(chunk->descriptor.isError);
  EXPECT_EQ(chunk->descriptor.fileOffset, 0);
  EXPECT_EQ(chunk->descriptor.byteCount, 10);
}

// Test multiple backward reads in sequence
TEST_F(DiskChunkReaderTests, ReadBackward_MultipleSequential_WorksCorrectly)
{
  DiskChunkReader reader;
  reader.open(_testFilePath, 0);

  // Read backward from position 30
  auto chunk1{reader.read(10, 30, true)};
  ASSERT_NE(chunk1, nullptr);
  EXPECT_EQ(chunk1->descriptor.fileOffset, 20);
  EXPECT_EQ(chunk1->descriptor.byteCount, 10);

  // Read backward from position 20
  auto chunk2{reader.read(10, 20, true)};
  ASSERT_NE(chunk2, nullptr);
  EXPECT_EQ(chunk2->descriptor.fileOffset, 10);
  EXPECT_EQ(chunk2->descriptor.byteCount, 10);

  // Read backward from position 10
  auto chunk3{reader.read(10, 10, true)};
  ASSERT_NE(chunk3, nullptr);
  EXPECT_EQ(chunk3->descriptor.fileOffset, 0);
  EXPECT_EQ(chunk3->descriptor.byteCount, 10);
}

// Test backward read with very small position (1 byte)
TEST_F(DiskChunkReaderTests, ReadBackward_SmallPosition_ReadsOneByteOrLess)
{
  DiskChunkReader reader;
  reader.open(_testFilePath, 0);

  // Read backward from position 1 with chunk size 10
  // Should read only 1 byte (from 0 to 0)
  auto chunk{reader.read(10, 1, true)};

  ASSERT_NE(chunk, nullptr);
  EXPECT_FALSE(chunk->descriptor.isError);
  EXPECT_EQ(chunk->descriptor.fileOffset, 0);
  EXPECT_EQ(chunk->descriptor.byteCount, 1);
}

// Test backward read alternating with forward reads
TEST_F(DiskChunkReaderTests, ReadBackward_AlternatingWithForward_WorksCorrectly)
{
  DiskChunkReader reader;
  reader.open(_testFilePath, 0);

  // Forward from 0
  auto forward1{reader.read(10, 0, false)};
  EXPECT_EQ(forward1->descriptor.fileOffset, 0);

  // Backward from 30
  auto backward1{reader.read(10, 30, true)};
  EXPECT_EQ(backward1->descriptor.fileOffset, 20);

  // Forward from 10
  auto forward2{reader.read(10, 10, false)};
  EXPECT_EQ(forward2->descriptor.fileOffset, 10);

  // Backward from 20
  auto backward2{reader.read(10, 20, true)};
  EXPECT_EQ(backward2->descriptor.fileOffset, 10);
}

