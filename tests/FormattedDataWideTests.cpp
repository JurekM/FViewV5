#include <gtest/gtest.h>
#include "../guiwin32/rendering/FormattedDataWide.h"

using namespace fview;

// ============================================================================
// FormattedBlockWide::getLine Tests
// ============================================================================

TEST(FormattedDataWideTests, GetLine_ValidIndex_ReturnsCorrectLine)
{
  auto block{std::make_shared<FormattedBlockWide>()};

  // Build textBuffer with null-terminated lines
  LineDescriptorWide line1{};
  line1.fileOffset = 0;
  line1.fileBytes = 6;  // "Hello\n"
  line1.bufferOffset = block->textBuffer.size();
  block->textBuffer.append(L"Hello");
  line1.lineLength = 5;
  line1.isEndOfFile = false;
  block->textBuffer.push_back(L'\0');
  block->lines.push_back(line1);

  LineDescriptorWide line2{};
  line2.fileOffset = line1.fileOffset + line1.fileBytes;
  line2.fileBytes = 6;  // "World\n"
  line2.bufferOffset = block->textBuffer.size();
  block->textBuffer.append(L"World");
  line2.lineLength = 5;
  line2.isEndOfFile = false;
  block->textBuffer.push_back(L'\0');
  block->lines.push_back(line2);

  LineDescriptorWide line3{};
  line3.fileOffset = line2.fileOffset + line2.fileBytes;
  line3.fileBytes = 4;  // "Test" (no newline, EOF)
  line3.bufferOffset = block->textBuffer.size();
  block->textBuffer.append(L"Test");
  line3.lineLength = 4;
  line3.isEndOfFile = true;
  block->textBuffer.push_back(L'\0');
  block->lines.push_back(line3);

  // Test getLine
  auto result1{block->getLine(0)};
  EXPECT_EQ(result1.text, L"Hello");
  EXPECT_EQ(result1.information.fileOffset, 0);
  EXPECT_EQ(result1.information.fileBytes, 6);
  EXPECT_FALSE(result1.information.isEndOfFile);

  auto result2{block->getLine(1)};
  EXPECT_EQ(result2.text, L"World");
  EXPECT_EQ(result2.information.fileOffset, 6);
  EXPECT_EQ(result2.information.fileBytes, 6);

  auto result3{block->getLine(2)};
  EXPECT_EQ(result3.text, L"Test");
  EXPECT_EQ(result3.information.fileOffset, 12);
  EXPECT_EQ(result3.information.fileBytes, 4);
  EXPECT_TRUE(result3.information.isEndOfFile);
}

// Unified with FormattedBlock (UTF-8): out-of-bounds access returns an error-message
// line, matching the backend's behavior. (Previously the wide type silently returned
// an empty line here — a drift bug between the two hand-maintained mirror types.)
TEST(FormattedDataWideTests, GetLine_OutOfBounds_ReturnsErrorLine)
{
  auto block{std::make_shared<FormattedBlockWide>()};

  LineDescriptorWide line{};
  line.fileOffset = 0;
  line.fileBytes = 5;
  line.bufferOffset = 0;
  line.lineLength = 4;
  block->textBuffer = L"Test\0";
  block->lines.push_back(line);

  // Request out of bounds index
  auto result{block->getLine(10)};
  EXPECT_TRUE(result.information.isErrorMessage);
  EXPECT_EQ(result.text, L"[ERROR: Invalid line index]");
}

TEST(FormattedDataWideTests, GetLine_EmptyBlock_ReturnsErrorLine)
{
  auto block{std::make_shared<FormattedBlockWide>()};

  auto result{block->getLine(0)};
  EXPECT_TRUE(result.information.isErrorMessage);
  EXPECT_EQ(result.text, L"[ERROR: Invalid line index]");
}

// ============================================================================
// FormattedBlockWide::getFirstLine Tests
// ============================================================================

TEST(FormattedDataWideTests, GetFirstLine_WithLines_ReturnsFirstLine)
{
  auto block{std::make_shared<FormattedBlockWide>()};

  LineDescriptorWide line{};
  line.fileOffset = 100;
  line.fileBytes = 10;
  line.bufferOffset = 0;
  line.lineLength = 9;
  block->textBuffer = L"FirstLine\0";
  block->lines.push_back(line);

  auto result{block->getLine(0)};
  EXPECT_EQ(result.text, L"FirstLine");
  EXPECT_EQ(result.information.fileOffset, 100);
}

TEST(FormattedDataWideTests, GetFirstLine_EmptyBlock_ReturnsErrorLine)
{
  auto block{std::make_shared<FormattedBlockWide>()};

  auto result{block->getLine(0)};
  EXPECT_TRUE(result.information.isErrorMessage);
}

// ============================================================================
// FormattedBlockWide::getLastLine Tests
// ============================================================================

TEST(FormattedDataWideTests, GetLastLine_WithLines_ReturnsLastLine)
{
  auto block{std::make_shared<FormattedBlockWide>()};

  LineDescriptorWide line1{};
  line1.fileOffset = 0;
  line1.fileBytes = 6;
  line1.bufferOffset = 0;
  line1.lineLength = 5;
  block->textBuffer = L"First";
  block->textBuffer.push_back(L'\0');
  block->lines.push_back(line1);

  LineDescriptorWide line2{};
  line2.fileOffset = 6;
  line2.fileBytes = 5;
  line2.bufferOffset = 6;
  line2.lineLength = 4;
  block->textBuffer.append(L"Last");
  block->textBuffer.push_back(L'\0');
  block->lines.push_back(line2);

  auto result{block->lastLine()};
  EXPECT_EQ(result.text, L"Last");
  EXPECT_EQ(result.information.fileOffset, 6);
}

TEST(FormattedDataWideTests, GetLastLine_EmptyBlock_ReturnsEmptyLine)
{
  auto block{std::make_shared<FormattedBlockWide>()};

  auto result{block->lastLine()};
  EXPECT_TRUE(result.text.empty());
}

// ============================================================================
// FormattedBlockWide::getRange Tests
// ============================================================================

TEST(FormattedDataWideTests, GetRange_EmptyBlock_ReturnsZeros)
{
  auto block{std::make_shared<FormattedBlockWide>()};

  auto range{block->range()};
  EXPECT_EQ(range.start, 0);
  EXPECT_EQ(range.next, 0);
  EXPECT_TRUE(range.empty());
  EXPECT_TRUE(range.valid());
}

TEST(FormattedDataWideTests, GetRange_SingleLine_ReturnsCorrectRange)
{
  auto block{std::make_shared<FormattedBlockWide>()};

  LineDescriptorWide line{};
  line.fileOffset = 100;
  line.fileBytes = 10;
  line.bufferOffset = 0;
  line.lineLength = 9;
  block->textBuffer = L"TestLine\n\0";
  block->lines.push_back(line);

  auto range{block->range()};
  EXPECT_EQ(range.start, 100);
  EXPECT_EQ(range.next, 110);  // 100 + 10
  EXPECT_TRUE(range.valid());
}

TEST(FormattedDataWideTests, GetRange_MultipleLines_ReturnsCorrectRange)
{
  auto block{std::make_shared<FormattedBlockWide>()};

  LineDescriptorWide line1{};
  line1.fileOffset = 50;
  line1.fileBytes = 6;
  line1.bufferOffset = 0;
  line1.lineLength = 5;
  block->textBuffer = L"Line1\0";
  block->lines.push_back(line1);

  LineDescriptorWide line2{};
  line2.fileOffset = 56;
  line2.fileBytes = 6;
  line2.bufferOffset = 6;
  line2.lineLength = 5;
  block->textBuffer.append(L"Line2\0");
  block->lines.push_back(line2);

  LineDescriptorWide line3{};
  line3.fileOffset = 62;
  line3.fileBytes = 6;
  line3.bufferOffset = 12;
  line3.lineLength = 5;
  block->textBuffer.append(L"Line3\0");
  block->lines.push_back(line3);

  auto range{block->range()};
  EXPECT_EQ(range.start, 50);
  EXPECT_EQ(range.next, 68);  // 50 + 6 + 6 + 6
  EXPECT_TRUE(range.valid());
}

// ============================================================================
// FormattedBlockWide::errorBlock Tests
// ============================================================================

TEST(FormattedDataWideTests, ErrorBlock_CreatesBlockWithErrorMessage)
{
  auto block{FormattedBlockWide::errorBlock(L"Test error message")};

  ASSERT_FALSE(block->lines.empty());
  EXPECT_EQ(block->lines.size(), 1);

  auto line{block->getLine(0)};
  EXPECT_EQ(line.text, L"Test error message");
  EXPECT_TRUE(line.information.isErrorMessage);
}

TEST(FormattedDataWideTests, ErrorBlock_EmptyMessage_CreatesEmptyErrorBlock)
{
  auto block{FormattedBlockWide::errorBlock(L"")};

  ASSERT_FALSE(block->lines.empty());
  auto line{block->getLine(0)};
  EXPECT_TRUE(line.text.empty());
  EXPECT_TRUE(line.information.isErrorMessage);
}

// ============================================================================
// ByteRange Tests
// ============================================================================

TEST(ByteRangeTests, Constructor_InitializesCorrectly)
{
  const ByteRange range{.start = 100, .next = 200};

  EXPECT_EQ(range.start, 100);
  EXPECT_EQ(range.next, 200);
}

TEST(ByteRangeTests, DefaultConstructor_InitializesToZero)
{
  const ByteRange range;

  EXPECT_EQ(range.start, 0);
  EXPECT_EQ(range.next, 0);
}

TEST(ByteRangeTests, IsValid_EndGreaterThanStart_ReturnsTrue)
{
  const ByteRange range{.start = 10, .next = 20};
  EXPECT_TRUE(range.valid());
  EXPECT_TRUE(range.valid());
}

TEST(ByteRangeTests, IsValid_EndEqualToStart_ReturnsTrue)
{
  const ByteRange range{.start = 10, .next = 10};
  EXPECT_TRUE(range.empty());
  EXPECT_TRUE(range.valid());
}

TEST(ByteRangeTests, IsValid_EndLessThanStart_ReturnsFalse)
{
  const ByteRange range{.start = 20, .next = 10};
  EXPECT_FALSE(range.empty());
  EXPECT_FALSE(range.valid());
}

TEST(ByteRangeTests, IsValid_BothZero_ReturnsTrue)
{
  const ByteRange range{.start = 0, .next = 0};
  EXPECT_TRUE(range.empty());
  EXPECT_TRUE(range.valid());
}

// ============================================================================
// LineDescriptorWide Tests
// ============================================================================

TEST(LineDescriptorWideTests, DefaultConstruction_InitializesToZero)
{
  const LineDescriptorWide desc;

  EXPECT_EQ(desc.fileOffset, 0);
  EXPECT_EQ(desc.fileBytes, 0);
  EXPECT_EQ(desc.bufferOffset, 0);
  EXPECT_EQ(desc.lineLength, 0);
  EXPECT_FALSE(desc.isIncomplete);
  EXPECT_FALSE(desc.isEndOfFile);
  EXPECT_FALSE(desc.isErrorMessage);
  EXPECT_FALSE(desc.isTruncated);
}

TEST(LineDescriptorWideTests, SetFields_StoresCorrectly)
{
  LineDescriptorWide desc;
  desc.fileOffset = 100;
  desc.fileBytes = 50;
  desc.bufferOffset = 10;
  desc.lineLength = 48;
  desc.isIncomplete = true;
  desc.isEndOfFile = false;

  EXPECT_EQ(desc.fileOffset, 100);
  EXPECT_EQ(desc.fileBytes, 50);
  EXPECT_EQ(desc.bufferOffset, 10);
  EXPECT_EQ(desc.lineLength, 48);
  EXPECT_TRUE(desc.isIncomplete);
  EXPECT_FALSE(desc.isEndOfFile);
}

// ============================================================================
// FormattedLineWide Tests
// ============================================================================

TEST(FormattedLineWideTests, Construction_StoresDataCorrectly)
{
  LineInformationWide info;
  info.fileOffset = 42;
  info.fileBytes = 10;
  info.isEndOfFile = true;

  const std::wstring_view text{L"Test Line"};

  const FormattedLineWide line{.information = info, .text = text};

  EXPECT_EQ(line.information.fileOffset, 42);
  EXPECT_EQ(line.information.fileBytes, 10);
  EXPECT_TRUE(line.information.isEndOfFile);
  EXPECT_EQ(line.text, L"Test Line");
}

TEST(FormattedLineWideTests, DefaultConstruction_EmptyText)
{
  const FormattedLineWide line;

  EXPECT_TRUE(line.text.empty());
  EXPECT_EQ(line.information.fileOffset, 0);
}

// ============================================================================
// Stress Tests
// ============================================================================

TEST(FormattedDataWideStressTests, LargeBlock_1000Lines_AccessCorrectly)
{
  auto block{std::make_shared<FormattedBlockWide>()};

  // Add 1000 lines
  for (int i{0}; i < 1000; ++i)
  {
    const std::wstring lineText{L"Line " + std::to_wstring(i)};

    LineDescriptorWide desc{};
    desc.fileOffset = static_cast<uint64_t>(i) * 10;
    desc.fileBytes = lineText.length() + 1;
    desc.bufferOffset = block->textBuffer.size();
    desc.lineLength = lineText.length();
    desc.isEndOfFile = (i == 999);

    block->textBuffer.append(lineText);
    block->textBuffer.push_back(L'\0');
    block->lines.push_back(desc);
  }

  // Verify first line
  auto first{block->getLine(0)};
  EXPECT_EQ(first.text, L"Line 0");

  // Verify middle line
  auto middle{block->getLine(500)};
  EXPECT_EQ(middle.text, L"Line 500");

  // Verify last line
  auto last{block->lastLine()};
  EXPECT_EQ(last.text, L"Line 999");
  EXPECT_TRUE(last.information.isEndOfFile);
}

TEST(FormattedDataWideStressTests, LongLines_HandledCorrectly)
{
  auto block{std::make_shared<FormattedBlockWide>()};

  // Create line with 10000 characters
  const std::wstring longLine(10000, L'X');

  LineDescriptorWide desc{};
  desc.fileOffset = 0;
  desc.fileBytes = longLine.length() + 1;
  desc.bufferOffset = 0;
  desc.lineLength = longLine.length();

  block->textBuffer = longLine + L'\0';
  block->lines.push_back(desc);

  auto result{block->getLine(0)};
  EXPECT_EQ(result.text.length(), 10000);
  EXPECT_EQ(result.text[0], L'X');
  EXPECT_EQ(result.text[9999], L'X');
}
