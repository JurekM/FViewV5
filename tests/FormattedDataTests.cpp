#include <gtest/gtest.h>
#include "FormattedData.h"

using namespace fview;
// The `s` suffix keeps the embedded NUL: assigning a const char* truncates at the first
// one, so `textBuffer = "Test\0"` silently produced a 4-character buffer, unlike the
// real thing, where every line in textBuffer is nul-terminated.
using namespace std::string_literals;

// Test FormattedBlock::getLine with valid data
TEST(FormattedDataTests, GetLine_ValidIndex_ReturnsCorrectLine)
{
  auto block = std::make_shared<FormattedBlock>();

  // Build textBuffer with null-terminated lines
  LineDescriptor line1{};
  line1.fileOffset = 0;
  line1.fileBytes = 6;
  line1.bufferOffset = block->textBuffer.size();
  block->textBuffer.append("Hello");
  line1.lineLength = 5;
  line1.isEndOfFile = false;
  block->textBuffer.push_back('\0');
  block->lines.push_back(line1);

  LineDescriptor line2{};
  line2.fileOffset = line1.fileOffset+line1.fileBytes;
  line2.fileBytes = 6;
  line2.bufferOffset = block->textBuffer.size();
  block->textBuffer.append("World");
  line2.lineLength = 5;
  line2.isEndOfFile = false;
  block->textBuffer.push_back('\0');
  block->lines.push_back(line2);

  LineDescriptor line3{};
  line3.fileOffset = line2.fileOffset+line2.fileBytes;
  line3.fileBytes = 4;
  line3.bufferOffset = block->textBuffer.size();
  block->textBuffer.append("Test");
  line3.lineLength = 4;
  line3.isEndOfFile = true;
  block->lines.push_back(line3);

  // Test getLine
  auto result1 = block->getLine(0);
  EXPECT_EQ(result1.text, "Hello");
  EXPECT_EQ(result1.information.fileOffset, 0);
  EXPECT_EQ(result1.information.fileBytes, 6);
  EXPECT_FALSE(result1.information.isLastLine);
  EXPECT_FALSE(result1.information.isEndOfFile);

  auto result2 = block->getLine(1);
  EXPECT_EQ(result2.text, "World");
  EXPECT_EQ(result2.information.fileOffset, 6);
  EXPECT_FALSE(result2.information.isLastLine);

  auto result3 = block->getLine(2);
  EXPECT_EQ(result3.text, "Test");
  EXPECT_EQ(result3.information.fileOffset, 12);
  EXPECT_TRUE(result3.information.isLastLine);
  EXPECT_TRUE(result3.information.isEndOfFile);
}

// Test getLine with invalid index
TEST(FormattedDataTests, GetLine_InvalidIndex_ReturnsError)
{
  auto block = std::make_shared<FormattedBlock>();
  block->textBuffer = "Test\0"s;

  LineDescriptor line{};
  line.bufferOffset = 0;
  line.lineLength = 4;
  block->lines.push_back(line);

  // Request out-of-bounds index
  auto result = block->getLine(1);
  EXPECT_TRUE(result.information.isErrorMessage);
  EXPECT_TRUE(result.text.find("ERROR") != std::string_view::npos);
}

// Test getLine with corrupted buffer offset
TEST(FormattedDataTests, GetLine_CorruptedOffset_ReturnsError)
{
  auto block = std::make_shared<FormattedBlock>();
  block->textBuffer = "Test\0"s;

  LineDescriptor line{};
  line.bufferOffset = 100;  // Beyond buffer size
  line.lineLength = 4;
  block->lines.push_back(line);

  auto result = block->getLine(0);
  EXPECT_TRUE(result.information.isErrorMessage);
  EXPECT_TRUE(result.text.find("ERROR") != std::string_view::npos);
}

// Test errorBlock factory function
TEST(FormattedDataTests, ErrorBlock_CreatesBlockWithErrorMessage)
{
  auto block = FormattedBlock::errorBlock("Test error message");

  ASSERT_EQ(block->lines.size(), 1);
  EXPECT_TRUE(block->lines[0].isErrorMessage);
  EXPECT_EQ(block->lines[0].lineLength, 18);  // "Test error message" length

  auto line = block->getLine(0);
  EXPECT_EQ(line.text, "Test error message");
  EXPECT_TRUE(line.information.isErrorMessage);
}

// Test errorLine static function
TEST(FormattedDataTests, ErrorLine_CreatesLineWithMessage)
{
  auto line = FormattedBlock::errorLine("Error text");

  EXPECT_TRUE(line.information.isErrorMessage);
  EXPECT_EQ(line.text, "Error text");
}

// Test isIncomplete flag
TEST(FormattedDataTests, LineInformation_IsIncomplete_PropagatesCorrectly)
{
  auto block = std::make_shared<FormattedBlock>();
  block->textBuffer = "Incomplete\0"s;

  LineDescriptor line{};
  line.bufferOffset = 0;
  line.lineLength = 10;
  line.isIncomplete = true;
  block->lines.push_back(line);

  auto result = block->getLine(0);
  EXPECT_TRUE(result.information.isIncomplete);
}

// Test empty block
TEST(FormattedDataTests, EmptyBlock_HandledCorrectly)
{
  auto block = std::make_shared<FormattedBlock>();

  // No lines
  auto result = block->getLine(0);
  EXPECT_TRUE(result.information.isErrorMessage);
}

// Test multiple lines with various flags
TEST(FormattedDataTests, MultipleLines_FlagsSetCorrectly)
{
  auto block = std::make_shared<FormattedBlock>();
  block->textBuffer.append("Line1");
  block->textBuffer.push_back('\0');
  block->textBuffer.append("Line2");
  block->textBuffer.push_back('\0');

  LineDescriptor line1{};
  line1.fileOffset = 0;
  line1.fileBytes = 6;
  line1.bufferOffset = 0;
  line1.lineLength = 5;

  line1.isTruncated = false;
  line1.isWrapped = false;
  line1.isIncomplete = false;
  line1.isEndOfFile = false;
  line1.isErrorMessage = false;

  block->lines.push_back(line1);

  LineDescriptor line2{};
  line2.fileOffset = 6;
  line2.fileBytes = 6;
  line2.bufferOffset = 6;
  line2.lineLength = 5;

  line2.isTruncated = true;
  line2.isWrapped = true;
  line2.isIncomplete = true;
  line2.isEndOfFile = true;
  line2.isErrorMessage = true;

  block->lines.push_back(line2);

  auto result1 = block->getLine(0);
  EXPECT_FALSE(result1.information.isLastLine);
  EXPECT_FALSE(result1.information.isIncomplete);
  EXPECT_FALSE(result1.information.isEndOfFile);
  EXPECT_FALSE(result1.information.isErrorMessage);

  auto result2 = block->getLine(1);
  EXPECT_TRUE(result2.information.isLastLine);
  EXPECT_TRUE(result2.information.isIncomplete);
  EXPECT_TRUE(result2.information.isEndOfFile);
  EXPECT_TRUE(result2.information.isErrorMessage);
}
