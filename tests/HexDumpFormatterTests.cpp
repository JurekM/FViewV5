#include <gtest/gtest.h>
#include "HexDumpFormatter.h"
#include "Chunk.h"
#include "FormatterOptionsImpl.h"

using namespace fview;

// Test basic hex dump format
TEST(HexDumpFormatterTests, FormatChunk_BasicData_FormatsCorrectly)
{
  HexDumpFormatter formatter;
  ProcessingRequest request;
  request.formatType = "hex";
  formatter.initialize(request);

  auto chunk = std::make_shared<Chunk>();
  chunk->descriptor.fileOffset = 0;
  chunk->descriptor.byteCount = 16;
  chunk->descriptor.isLastChunk = true;
  std::string data = "Hello World12345";
  chunk->data.assign(data.begin(), data.end());

  auto blocks = formatter.format(chunk);

  ASSERT_EQ(blocks.size(), 1);
  const auto& block = blocks[0];
  ASSERT_EQ(block->lines.size(), 1);  // 16 bytes = 1 line (32 bytes per line)

  auto line = block->getLine(0);
  // Should start with offset
  EXPECT_TRUE(line.text.find("00000000:") != std::string_view::npos);
  // Should contain hex values
  EXPECT_TRUE(line.text.find("48") != std::string_view::npos);  // 'H' = 0x48
  EXPECT_TRUE(line.text.find("65") != std::string_view::npos);  // 'e' = 0x65
  // Should contain ASCII representation
  EXPECT_TRUE(line.text.find("|Hello World12345") != std::string_view::npos);
}

// Test 32 bytes per line
TEST(HexDumpFormatterTests, FormatChunk_32Bytes_SingleLine)
{
  HexDumpFormatter formatter;
  ProcessingRequest request;
  request.formatType = "hex";
  formatter.initialize(request);

  auto chunk = std::make_shared<Chunk>();
  chunk->descriptor.fileOffset = 0;
  chunk->descriptor.byteCount = 32;
  chunk->descriptor.isLastChunk = true;
  std::string data = "12345678901234567890123456789012";
  chunk->data.assign(data.begin(), data.end());

  auto blocks = formatter.format(chunk);

  const auto& block = blocks[0];
  ASSERT_EQ(block->lines.size(), 1);  // Exactly 32 bytes = 1 line
}

// Test multiple lines
TEST(HexDumpFormatterTests, FormatChunk_64Bytes_TwoLines)
{
  HexDumpFormatter formatter;
  ProcessingRequest request;
  request.formatType = "hex";
  formatter.initialize(request);

  auto chunk = std::make_shared<Chunk>();
  chunk->descriptor.fileOffset = 0;
  chunk->descriptor.byteCount = 64;
  chunk->descriptor.isLastChunk = true;
  std::string data(64, 'A');
  chunk->data.assign(data.begin(), data.end());

  auto blocks = formatter.format(chunk);

  const auto& block = blocks[0];
  ASSERT_EQ(block->lines.size(), 2);  // 64 bytes = 2 lines

  auto line1 = block->getLine(0);
  EXPECT_TRUE(line1.text.find("00000000:") != std::string_view::npos);

  auto line2 = block->getLine(1);
  EXPECT_TRUE(line2.text.find("00000020:") != std::string_view::npos);  // Offset 32 (0x20)
}

// Test non-printable characters shown as dots
TEST(HexDumpFormatterTests, FormatChunk_NonPrintable_ShowsAsDots)
{
  HexDumpFormatter formatter;
  ProcessingRequest request;
  request.formatType = "hex";
  formatter.initialize(request);

  auto chunk = std::make_shared<Chunk>();
  chunk->descriptor.fileOffset = 0;
  chunk->descriptor.byteCount = 8;
  chunk->descriptor.isLastChunk = true;
  chunk->data = {0x00, 0x01, 0x02, 0x03, 0x41, 0x42, 0x43, 0x44};  // Control chars + "ABCD"

  auto blocks = formatter.format(chunk);

  const auto& block = blocks[0];
  auto line = block->getLine(0);

  // Control characters should be dots, printable should be letters
  const std::string text(line.text);
  EXPECT_TRUE(text.find("....ABCD") != std::string::npos);
}

// Test empty data
TEST(HexDumpFormatterTests, FormatChunk_EmptyData_CreatesEmptyLine)
{
  HexDumpFormatter formatter;
  ProcessingRequest request;
  request.formatType = "hex";
  formatter.initialize(request);

  auto chunk = std::make_shared<Chunk>();
  chunk->descriptor.fileOffset = 0;
  chunk->descriptor.byteCount = 0;
  chunk->descriptor.isLastChunk = true;

  auto blocks = formatter.format(chunk);

  ASSERT_EQ(blocks.size(), 1);
  const auto& block = blocks[0];
  ASSERT_EQ(block->lines.size(), 1);

  auto line = block->getLine(0);
  EXPECT_TRUE(line.information.isEndOfFile);
}

// Test fileOffset tracking
TEST(HexDumpFormatterTests, FormatChunk_FileOffset_DisplayedCorrectly)
{
  HexDumpFormatter formatter;
  ProcessingRequest request;
  request.formatType = "hex";
  formatter.initialize(request);

  auto chunk = std::make_shared<Chunk>();
  chunk->descriptor.fileOffset = 0x1000;  // Start at offset 4096
  chunk->descriptor.byteCount = 64;
  chunk->descriptor.isLastChunk = true;
  std::string data(64, 'X');
  chunk->data.assign(data.begin(), data.end());

  auto blocks = formatter.format(chunk);

  const auto& block = blocks[0];
  auto line1 = block->getLine(0);
  EXPECT_TRUE(line1.text.find("00001000:") != std::string_view::npos);

  auto line2 = block->getLine(1);
  EXPECT_TRUE(line2.text.find("00001020:") != std::string_view::npos);  // 0x1000 + 0x20
}

// Test isEndOfFile flag
TEST(HexDumpFormatterTests, FormatChunk_LastChunk_SetsEndOfFileFlag)
{
  HexDumpFormatter formatter;
  ProcessingRequest request;
  request.formatType = "hex";
  formatter.initialize(request);

  auto chunk = std::make_shared<Chunk>();
  chunk->descriptor.fileOffset = 0;
  chunk->descriptor.byteCount = 16;
  chunk->descriptor.isLastChunk = true;
  std::string data(16, 'A');
  chunk->data.assign(data.begin(), data.end());

  auto blocks = formatter.format(chunk);

  const auto& block = blocks[0];
  auto lastLine = block->getLine(block->lines.size() - 1);
  EXPECT_TRUE(lastLine.information.isEndOfFile);
}

// Test not last chunk
TEST(HexDumpFormatterTests, FormatChunk_NotLastChunk_DoesNotSetEndOfFile)
{
  HexDumpFormatter formatter;
  ProcessingRequest request;
  request.formatType = "hex";
  formatter.initialize(request);

  auto chunk = std::make_shared<Chunk>();
  chunk->descriptor.fileOffset = 0;
  chunk->descriptor.byteCount = 32;
  chunk->descriptor.isLastChunk = false;
  std::string data(32, 'B');
  chunk->data.assign(data.begin(), data.end());

  auto blocks = formatter.format(chunk);

  const auto& block = blocks[0];
  auto lastLine = block->getLine(block->lines.size() - 1);
  EXPECT_FALSE(lastLine.information.isEndOfFile);
}

// Test null chunk returns error
TEST(HexDumpFormatterTests, FormatChunk_NullChunk_ReturnsErrorBlock)
{
  HexDumpFormatter formatter;
  ProcessingRequest request;
  request.formatType = "hex";
  formatter.initialize(request);

  auto blocks = formatter.format(nullptr);

  ASSERT_EQ(blocks.size(), 1);
  const auto& block = blocks[0];
  auto line = block->getLine(0);
  EXPECT_TRUE(line.information.isErrorMessage);
}

// Test error chunk returns error block
TEST(HexDumpFormatterTests, FormatChunk_ErrorChunk_ReturnsErrorBlock)
{
  HexDumpFormatter formatter;
  ProcessingRequest request;
  request.formatType = "hex";
  formatter.initialize(request);

  auto chunk = std::make_shared<Chunk>();
  chunk->descriptor.isError = true;
  chunk->descriptor.errorMessage = "Read error";

  auto blocks = formatter.format(chunk);

  const auto& block = blocks[0];
  auto line = block->getLine(0);
  EXPECT_TRUE(line.information.isErrorMessage);
  EXPECT_TRUE(line.text.find("Read error") != std::string_view::npos);
}

// Test partial line (less than 32 bytes)
TEST(HexDumpFormatterTests, FormatChunk_PartialLine_PaddedCorrectly)
{
  HexDumpFormatter formatter;
  ProcessingRequest request;
  request.formatType = "hex";
  formatter.initialize(request);

  auto chunk = std::make_shared<Chunk>();
  chunk->descriptor.fileOffset = 0;
  chunk->descriptor.byteCount = 5;
  chunk->descriptor.isLastChunk = true;
  std::string data = "Hello";
  chunk->data.assign(data.begin(), data.end());

  auto blocks = formatter.format(chunk);

  const auto& block = blocks[0];
  auto line = block->getLine(0);

  // Line should have padding spaces for missing bytes
  // Format: "00000000: 48 65 6C 6C 6F   ... |Hello                           |"
  EXPECT_GT(line.text.size(), 50);  // Should have padding
}

// Test fileBytes tracking
TEST(HexDumpFormatterTests, FormatChunk_FileBytes_TrackCorrectly)
{
  HexDumpFormatter formatter;
  ProcessingRequest request;
  request.formatType = "hex";
  formatter.initialize(request);

  auto chunk = std::make_shared<Chunk>();
  chunk->descriptor.fileOffset = 0;
  chunk->descriptor.byteCount = 64;
  chunk->descriptor.isLastChunk = true;
  std::string data(64, 'Y');
  chunk->data.assign(data.begin(), data.end());

  auto blocks = formatter.format(chunk);

  const auto& block = blocks[0];

  auto line1 = block->getLine(0);
  EXPECT_EQ(line1.information.fileBytes, 32);

  auto line2 = block->getLine(1);
  EXPECT_EQ(line2.information.fileBytes, 32);
}

// Test initialize with wrong format type
TEST(HexDumpFormatterTests, Initialize_WrongFormatType_ReturnsTrue)
{
  HexDumpFormatter formatter;
  ProcessingRequest request;
  request.formatType = "text";

  const bool result = formatter.initialize(request);
  EXPECT_FALSE(result);
}

// Test initialize with correct format type
TEST(HexDumpFormatterTests, Initialize_CorrectFormatType_ReturnsTrue)
{
  HexDumpFormatter formatter;
  ProcessingRequest request;
  request.formatType = "hex";

  const bool result = formatter.initialize(request);
  EXPECT_TRUE(result);
}

// Regression: empty data with isLastChunk=false must NOT set isEndOfFile (was hardcoded true)
TEST(HexDumpFormatterTests, EmptyData_NotLastChunk_IsEndOfFileFalse)
{
  HexDumpFormatter formatter;
  ProcessingRequest request;
  request.formatType = "hex";
  formatter.initialize(request);

  auto chunk = std::make_shared<Chunk>();
  chunk->descriptor.fileOffset = 0;
  chunk->descriptor.byteCount = 0;
  chunk->descriptor.isLastChunk = false;

  auto blocks = formatter.format(chunk);

  ASSERT_EQ(blocks.size(), 1);
  const auto& block = blocks[0];
  ASSERT_EQ(block->lines.size(), 1);
  EXPECT_FALSE(block->lines[0].isEndOfFile);
}

// Only the last line must carry isEndOfFile; intermediate lines must not
TEST(HexDumpFormatterTests, MultiLine_OnlyLastLine_HasIsEndOfFile)
{
  HexDumpFormatter formatter;
  ProcessingRequest request;
  request.formatType = "hex";
  formatter.initialize(request);

  auto chunk = std::make_shared<Chunk>();
  chunk->descriptor.fileOffset = 0;
  chunk->descriptor.byteCount = 96;
  chunk->descriptor.isLastChunk = true;
  chunk->data.assign(96, 0xAA);

  auto blocks = formatter.format(chunk);

  ASSERT_EQ(blocks.size(), 1);
  const auto& block = blocks[0];
  ASSERT_EQ(block->lines.size(), 3);

  EXPECT_FALSE(block->lines[0].isEndOfFile);
  EXPECT_FALSE(block->lines[1].isEndOfFile);
  EXPECT_TRUE(block->lines[2].isEndOfFile);
}

// Each line's fileOffset must advance by exactly 32 bytes (DEFAULT_BYTES_PER_LINE)
TEST(HexDumpFormatterTests, LineDescriptor_FileOffset_AdvancesByBytesPerLine)
{
  HexDumpFormatter formatter;
  ProcessingRequest request;
  request.formatType = "hex";
  formatter.initialize(request);

  auto chunk = std::make_shared<Chunk>();
  chunk->descriptor.fileOffset = 0x2000;
  chunk->descriptor.byteCount = 96;
  chunk->descriptor.isLastChunk = false;
  chunk->data.assign(96, 0x00);

  auto blocks = formatter.format(chunk);

  ASSERT_EQ(blocks.size(), 1);
  const auto& block = blocks[0];
  ASSERT_EQ(block->lines.size(), 3);

  EXPECT_EQ(block->lines[0].fileOffset, 0x2000U);
  EXPECT_EQ(block->lines[1].fileOffset, 0x2020U);  // +32
  EXPECT_EQ(block->lines[2].fileOffset, 0x2040U);  // +64
}

// fileBytes must equal the actual bytes on that line (32 for full, remainder for partial)
TEST(HexDumpFormatterTests, LineDescriptor_FileBytes_FullAndPartialLines)
{
  HexDumpFormatter formatter;
  ProcessingRequest request;
  request.formatType = "hex";
  formatter.initialize(request);

  auto chunk = std::make_shared<Chunk>();
  chunk->descriptor.fileOffset = 0;
  chunk->descriptor.byteCount = 40;  // 32 full + 8 partial
  chunk->descriptor.isLastChunk = true;
  chunk->data.assign(40, 0xFF);

  auto blocks = formatter.format(chunk);

  ASSERT_EQ(blocks.size(), 1);
  const auto& block = blocks[0];
  ASSERT_EQ(block->lines.size(), 2);

  EXPECT_EQ(block->lines[0].fileBytes, 32U);
  EXPECT_EQ(block->lines[1].fileBytes, 8U);
}

// Each line in textBuffer must be null-terminated at bufferOffset + lineLength
TEST(HexDumpFormatterTests, TextBuffer_EachLine_NullTerminated)
{
  HexDumpFormatter formatter;
  ProcessingRequest request;
  request.formatType = "hex";
  formatter.initialize(request);

  auto chunk = std::make_shared<Chunk>();
  chunk->descriptor.fileOffset = 0;
  chunk->descriptor.byteCount = 64;
  chunk->descriptor.isLastChunk = true;
  chunk->data.assign(64, 0x41);  // 'A'

  auto blocks = formatter.format(chunk);

  ASSERT_EQ(blocks.size(), 1);
  const auto& block = blocks[0];

  for (size_t i = 0; i < block->lines.size(); ++i)
  {
    const auto& desc = block->lines[i];
    ASSERT_LT(desc.bufferOffset + desc.lineLength, block->textBuffer.size())
        << "Line " << i << " extends past textBuffer";
    EXPECT_EQ(block->textBuffer[desc.bufferOffset + desc.lineLength], '\0')
        << "Line " << i << " is not null-terminated";
  }
}

// Consecutive lines must be adjacent in textBuffer: next.bufferOffset == cur.bufferOffset + cur.lineLength + 1
TEST(HexDumpFormatterTests, LineDescriptor_BufferOffset_ConsecutiveLinesAdjacent)
{
  HexDumpFormatter formatter;
  ProcessingRequest request;
  request.formatType = "hex";
  formatter.initialize(request);

  auto chunk = std::make_shared<Chunk>();
  chunk->descriptor.fileOffset = 0;
  chunk->descriptor.byteCount = 96;
  chunk->descriptor.isLastChunk = false;
  chunk->data.assign(96, 0x55);

  auto blocks = formatter.format(chunk);

  ASSERT_EQ(blocks.size(), 1);
  const auto& block = blocks[0];
  ASSERT_EQ(block->lines.size(), 3);

  for (size_t i = 0; i + 1 < block->lines.size(); ++i)
  {
    const auto& cur = block->lines[i];
    const auto& next = block->lines[i + 1];
    EXPECT_EQ(next.bufferOffset, cur.bufferOffset + cur.lineLength + 1)
        << "Lines " << i << " and " << (i + 1) << " are not adjacent in buffer";
  }
}

// isIncomplete must never be set for hex format (hex has no concept of partial lines)
TEST(HexDumpFormatterTests, IsIncomplete_NeverSet)
{
  HexDumpFormatter formatter;
  ProcessingRequest request;
  request.formatType = "hex";
  formatter.initialize(request);

  auto chunk = std::make_shared<Chunk>();
  chunk->descriptor.fileOffset = 0;
  chunk->descriptor.byteCount = 40;
  chunk->descriptor.isLastChunk = false;
  chunk->data.assign(40, 0xBB);

  auto blocks = formatter.format(chunk);

  ASSERT_EQ(blocks.size(), 1);
  const auto& block = blocks[0];

  for (size_t i = 0; i < block->lines.size(); ++i)
  {
    EXPECT_FALSE(block->lines[i].isIncomplete) << "Line " << i << " should not be incomplete";
  }
}

// setOptions(bytes-per-line) must actually change how many bytes are grouped per line.
TEST(HexDumpFormatterTests, SetOptions_BytesPerLine_ChangesLineGrouping)
{
  using namespace fview::optionNames;

  HexDumpFormatter formatter;
  FormatterOptions options;
  options[BYTES_PER_LINE] = "16";
  formatter.setOptions(options);

  auto chunk = std::make_shared<Chunk>();
  chunk->descriptor.fileOffset = 0;
  chunk->descriptor.byteCount = 32;
  chunk->descriptor.isLastChunk = true;
  chunk->data.assign(32, 0x41);

  auto blocks = formatter.format(chunk);

  ASSERT_EQ(blocks.size(), 1);
  const auto& block = blocks[0];
  ASSERT_EQ(block->lines.size(), 2) << "32 bytes at 16 bytes-per-line must produce 2 lines";
  EXPECT_EQ(block->lines[0].fileBytes, 16U);
  EXPECT_EQ(block->lines[1].fileOffset, 16U);
}

// setOptions(uppercase=false) must render hex digits in lowercase.
TEST(HexDumpFormatterTests, SetOptions_UppercaseFalse_RendersLowercaseHex)
{
  using namespace fview::optionNames;

  HexDumpFormatter formatter;
  FormatterOptions options;
  options[UPPERCASE] = "false";
  formatter.setOptions(options);

  auto chunk = std::make_shared<Chunk>();
  chunk->descriptor.fileOffset = 0;
  chunk->descriptor.byteCount = 1;
  chunk->descriptor.isLastChunk = true;
  chunk->data = {0xAB};

  auto blocks = formatter.format(chunk);

  const auto& block = blocks[0];
  auto line = block->getLine(0);
  EXPECT_TRUE(line.text.find("ab") != std::string_view::npos)
      << "Expected lowercase 'ab' in: " << line.text;
  EXPECT_TRUE(line.text.find("AB") == std::string_view::npos)
      << "Should not contain uppercase 'AB' when uppercase option is false";
}

// setOptions(group-by) must change where the extra grouping space is inserted.
TEST(HexDumpFormatterTests, SetOptions_GroupBy_ChangesByteGroupingSpacing)
{
  using namespace fview::optionNames;

  HexDumpFormatter formatter;
  FormatterOptions options;
  options[BYTES_PER_LINE] = "8";
  options[GROUP_BY] = "4";
  formatter.setOptions(options);

  auto chunk = std::make_shared<Chunk>();
  chunk->descriptor.fileOffset = 0;
  chunk->descriptor.byteCount = 8;
  chunk->descriptor.isLastChunk = true;
  chunk->data.assign(8, 0x00);

  auto blocks = formatter.format(chunk);

  const auto& block = blocks[0];
  auto line = block->getLine(0);
  // With bytes-per-line=8 and group-by=4, the extra space lands after the 4th byte,
  // giving "00 00 00 00  00 00 00 00" (two spaces at the group boundary).
  EXPECT_TRUE(line.text.find("00 00 00 00  00 00 00 00") != std::string_view::npos)
      << "Expected a double space after every 4th byte, got: " << line.text;
}

// getOptions() must reflect the values actually applied via setOptions().
TEST(HexDumpFormatterTests, GetOptions_AfterSetOptions_RoundTrips)
{
  using namespace fview::optionNames;

  HexDumpFormatter formatter;
  FormatterOptions options;
  options[BYTES_PER_LINE] = "16";
  options[UPPERCASE] = "false";
  options[GROUP_BY] = "4";
  formatter.setOptions(options);

  auto result = formatter.getOptions();
  EXPECT_EQ(result[BYTES_PER_LINE], "16");
  EXPECT_EQ(result[UPPERCASE], "false");
  EXPECT_EQ(result[GROUP_BY], "4");
}

// Second chunk starting at a non-zero offset must use the provided fileOffset as the base
TEST(HexDumpFormatterTests, MultiChunk_FileOffset_ContinuesFromPreviousChunk)
{
  HexDumpFormatter formatter;
  ProcessingRequest request;
  request.formatType = "hex";
  formatter.initialize(request);

  auto chunk = std::make_shared<Chunk>();
  chunk->descriptor.fileOffset = 64;
  chunk->descriptor.byteCount = 32;
  chunk->descriptor.isLastChunk = true;
  chunk->data.assign(32, 0xCC);

  auto blocks = formatter.format(chunk);

  ASSERT_EQ(blocks.size(), 1);
  const auto& block = blocks[0];
  ASSERT_EQ(block->lines.size(), 1);

  EXPECT_EQ(block->lines[0].fileOffset, 64U);
  EXPECT_EQ(block->lines[0].fileBytes, 32U);
}
