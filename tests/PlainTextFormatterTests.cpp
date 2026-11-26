#include <gtest/gtest.h>
#include "PlainTextFormatter.h"
#include "Chunk.h"
#include "FormatterOptionsImpl.h"

using namespace fview;
using namespace fview::optionNames;

// Test LF line ending
TEST(PlainTextFormatterTests, FormatChunk_LFLineEnding_ParsesCorrectly)
{
  PlainTextFormatter formatter;
  ProcessingRequest request;
  request.formatType = "text";
  formatter.initialize(request);

  auto chunk = std::make_shared<Chunk>();
  chunk->descriptor.fileOffset = 0;
  chunk->descriptor.byteCount = 17;
  chunk->descriptor.isLastChunk = true;
  std::string data = "Line 1\nLine 2\nEnd";
  chunk->data.assign(data.begin(), data.end());

  auto blocks = formatter.format(chunk);

  ASSERT_EQ(blocks.size(), 1);
  const auto& block = blocks[0];
  ASSERT_EQ(block->lines.size(), 3);

  auto line1 = block->getLine(0);
  EXPECT_EQ(line1.text, "Line 1");
  EXPECT_EQ(line1.information.fileBytes, 7);  // 6 chars + LF

  auto line2 = block->getLine(1);
  EXPECT_EQ(line2.text, "Line 2");

  auto line3 = block->getLine(2);
  EXPECT_EQ(line3.text, "End");
  EXPECT_TRUE(line3.information.isEndOfFile);
}

// Test CRLF line ending
TEST(PlainTextFormatterTests, FormatChunk_CRLFLineEnding_ParsesCorrectly)
{
  PlainTextFormatter formatter;
  const ProcessingRequest request;
  formatter.initialize(request);

  auto chunk = std::make_shared<Chunk>();
  chunk->descriptor.fileOffset = 0;
  chunk->descriptor.byteCount = 19;
  chunk->descriptor.isLastChunk = true;
  std::string data = "Line 1\r\nLine 2\r\nEnd";
  chunk->data.assign(data.begin(), data.end());

  auto blocks = formatter.format(chunk);

  ASSERT_EQ(blocks.size(), 1);
  const auto& block = blocks[0];
  ASSERT_EQ(block->lines.size(), 3);

  auto line1 = block->getLine(0);
  EXPECT_EQ(line1.text, "Line 1");
  EXPECT_EQ(line1.information.fileBytes, 8);  // 6 chars + CRLF

  auto line2 = block->getLine(1);
  EXPECT_EQ(line2.text, "Line 2");
  EXPECT_EQ(line2.information.fileBytes, 8);
}

// Test backward read whose chunk starts at the true beginning of the file. The
// leading-fragment trim heuristic exists because a backward chunk's raw start usually
// isn't a line boundary - but byte 0 is *always* a valid, unambiguous line start, so the
// trim must not discard the file's real first line even when the chunk has 3+ newlines.
TEST(PlainTextFormatterTests, FormatChunk_BackwardReadAtFileStart_DoesNotTrimFirstLine)
{
  PlainTextFormatter formatter;
  ProcessingRequest request;
  request.formatType = "text";
  formatter.initialize(request);

  auto chunk = std::make_shared<Chunk>();
  chunk->descriptor.fileOffset = 0;
  chunk->descriptor.readBackward = true;
  std::string data = "Line 1\nLine 2\nLine 3\nLine 4\nLine 5\n";
  chunk->descriptor.byteCount = data.size();
  chunk->data.assign(data.begin(), data.end());

  auto blocks = formatter.format(chunk);

  ASSERT_FALSE(blocks.empty());
  ASSERT_FALSE(blocks[0]->lines.empty());

  auto line1 = blocks[0]->getLine(0);
  EXPECT_EQ(line1.text, "Line 1")
    << "The file's true first line must not be discarded by the backward-read trim heuristic";
  EXPECT_EQ(line1.information.fileOffset, 0U);
}

// Test standalone CR line ending (classic Mac)
TEST(PlainTextFormatterTests, FormatChunk_CRLineEnding_ParsesCorrectly)
{
  PlainTextFormatter formatter;
  const ProcessingRequest request;
  formatter.initialize(request);

  auto chunk = std::make_shared<Chunk>();
  chunk->descriptor.fileOffset = 0;
  chunk->descriptor.byteCount = 17;
  chunk->descriptor.isLastChunk = true;
  std::string data = "Line 1\rLine 2\rEnd";
  chunk->data.assign(data.begin(), data.end());

  auto blocks = formatter.format(chunk);

  ASSERT_EQ(blocks.size(), 1);
  const auto& block = blocks[0];
  ASSERT_EQ(block->lines.size(), 3);

  auto line1 = block->getLine(0);
  EXPECT_EQ(line1.text, "Line 1");
  EXPECT_EQ(line1.information.fileBytes, 7);  // 6 chars + CR
}

// Test isIncomplete flag for non-last chunk
TEST(PlainTextFormatterTests, FormatChunk_NotLastChunk_SetsIncompleteFlag)
{
  PlainTextFormatter formatter;
  const ProcessingRequest request;
  formatter.initialize(request);

  auto chunk = std::make_shared<Chunk>();
  chunk->descriptor.fileOffset = 0;
  chunk->descriptor.byteCount = 15;
  chunk->descriptor.isLastChunk = false;  // Not last chunk
  std::string data = "Line 1\nLine 2\n";
  chunk->data.assign(data.begin(), data.end());

  auto blocks = formatter.format(chunk);

  ASSERT_EQ(blocks.size(), 1);
  const auto& block = blocks[0];

  // Last line should be marked incomplete if chunk is not last
  auto lastLine = block->getLine(block->lines.size() - 1);
  EXPECT_FALSE(lastLine.information.isEndOfFile);
}

// Test incomplete line at chunk boundary (should be marked incomplete)
TEST(PlainTextFormatterTests, FormatChunk_PartialLineAtEnd_MarkedIncomplete)
{
  PlainTextFormatter formatter;
  const ProcessingRequest request;
  formatter.initialize(request);

  auto chunk = std::make_shared<Chunk>();
  chunk->descriptor.fileOffset = 0;
  chunk->descriptor.byteCount = 13;
  chunk->descriptor.isLastChunk = false;
  std::string data = "Line 1\nPartial";  // No newline at end, continues in next chunk
  chunk->data.assign(data.begin(), data.end());

  auto blocks = formatter.format(chunk);

  ASSERT_EQ(blocks.size(), 1);
  const auto& block = blocks[0];
  ASSERT_EQ(block->lines.size(), 2);

  auto line1 = block->getLine(0);
  EXPECT_EQ(line1.text, "Line 1");
  EXPECT_FALSE(line1.information.isIncomplete);  // Has newline

  auto line2 = block->getLine(1);
  EXPECT_EQ(line2.text, "Partial");
  EXPECT_TRUE(line2.information.isIncomplete);  // No newline, not last chunk - INCOMPLETE
}

// Test last line without newline at EOF (should NOT be marked incomplete)
TEST(PlainTextFormatterTests, FormatChunk_LastLineNoNewline_NotIncomplete)
{
  PlainTextFormatter formatter;
  const ProcessingRequest request;
  formatter.initialize(request);

  auto chunk = std::make_shared<Chunk>();
  chunk->descriptor.fileOffset = 0;
  chunk->descriptor.byteCount = 15;
  chunk->descriptor.isLastChunk = true;  // Last chunk in file
  std::string data = "Line 1\nLast line";  // No newline at end
  chunk->data.assign(data.begin(), data.end());

  auto blocks = formatter.format(chunk);

  ASSERT_EQ(blocks.size(), 1);
  const auto& block = blocks[0];
  ASSERT_EQ(block->lines.size(), 2);

  auto line1 = block->getLine(0);
  EXPECT_EQ(line1.text, "Line 1");
  EXPECT_FALSE(line1.information.isIncomplete);  // Has newline

  auto line2 = block->getLine(1);
  EXPECT_EQ(line2.text, "Last line");
  EXPECT_FALSE(line2.information.isIncomplete);  // No newline but is EOF - NOT incomplete
  EXPECT_TRUE(line2.information.isEndOfFile);    // Should be marked as EOF
}

// Test UTF-8 validation
TEST(PlainTextFormatterTests, FormatChunk_ValidUTF8_PreservedCorrectly)
{
  PlainTextFormatter formatter;
  const ProcessingRequest request;
  formatter.initialize(request);

  auto chunk = std::make_shared<Chunk>();
  chunk->descriptor.fileOffset = 0;
  chunk->descriptor.isLastChunk = true;
  // UTF-8: "Hello" + Greek alpha + newline
  std::string data = "Hello\xCE\xB1\n";
  chunk->descriptor.byteCount = data.size();
  chunk->data.assign(data.begin(), data.end());

  auto blocks = formatter.format(chunk);

  ASSERT_EQ(blocks.size(), 1);
  const auto& block = blocks[0];
  ASSERT_GE(block->lines.size(), 1);

  auto line = block->getLine(0);
  // Should contain the UTF-8 character
  EXPECT_EQ(line.text.size(), 7);  // "Hello" + 2-byte UTF-8
}

// Test invalid UTF-8 replaced
TEST(PlainTextFormatterTests, FormatChunk_InvalidUTF8_ReplacedWithDot)
{
  PlainTextFormatter formatter;
  const ProcessingRequest request;
  formatter.initialize(request);

  auto chunk = std::make_shared<Chunk>();
  chunk->descriptor.fileOffset = 0;
  chunk->descriptor.isLastChunk = true;
  // Invalid UTF-8 sequence
  std::string data = "Test\xFF\xFF\n";
  chunk->descriptor.byteCount = data.size();
  chunk->data.assign(data.begin(), data.end());

  auto blocks = formatter.format(chunk);

  ASSERT_EQ(blocks.size(), 1);
  const auto& block = blocks[0];
  auto line = block->getLine(0);

  // Invalid bytes should be replaced with '.'
  EXPECT_TRUE(line.text.find('.') != std::string_view::npos);
}

// Test empty chunk
TEST(PlainTextFormatterTests, FormatChunk_EmptyData_CreatesEmptyLine)
{
  PlainTextFormatter formatter;
  const ProcessingRequest request;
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
  EXPECT_EQ(line.text.size(), 0);
}

// Test null chunk returns error
TEST(PlainTextFormatterTests, FormatChunk_NullChunk_ReturnsErrorBlock)
{
  PlainTextFormatter formatter;
  const ProcessingRequest request;
  formatter.initialize(request);

  auto blocks = formatter.format(nullptr);

  ASSERT_EQ(blocks.size(), 1);
  const auto& block = blocks[0];
  ASSERT_EQ(block->lines.size(), 1);

  auto line = block->getLine(0);
  EXPECT_TRUE(line.information.isErrorMessage);
}

// Test error chunk returns error block
TEST(PlainTextFormatterTests, FormatChunk_ErrorChunk_ReturnsErrorBlock)
{
  PlainTextFormatter formatter;
  const ProcessingRequest request;
  formatter.initialize(request);

  auto chunk = std::make_shared<Chunk>();
  chunk->descriptor.isError = true;
  chunk->descriptor.errorMessage = "Read failed";

  auto blocks = formatter.format(chunk);

  ASSERT_EQ(blocks.size(), 1);
  const auto& block = blocks[0];
  auto line = block->getLine(0);

  EXPECT_TRUE(line.information.isErrorMessage);
  EXPECT_TRUE(line.text.find("Read failed") != std::string_view::npos);
}

// Test fileOffset tracking
TEST(PlainTextFormatterTests, FormatChunk_FileOffsetTracking_Correct)
{
  PlainTextFormatter formatter;
  const ProcessingRequest request;
  formatter.initialize(request);

  auto chunk = std::make_shared<Chunk>();
  chunk->descriptor.fileOffset = 100;  // Start at offset 100
  chunk->descriptor.byteCount = 14;
  chunk->descriptor.isLastChunk = true;
  std::string data = "Line 1\nLine 2";
  chunk->data.assign(data.begin(), data.end());

  auto blocks{formatter.format(chunk)};
  ASSERT_EQ(blocks.size(), 1);

  auto& block{blocks[0]};
  auto line1 = block->getLine(0);
  EXPECT_EQ(line1.information.fileOffset, 100);

  auto line2 = block->getLine(1);
  EXPECT_EQ(line2.information.fileOffset, 107);  // 100 + 7 bytes (Line 1\n)
}

// Test non-printable ASCII replaced
TEST(PlainTextFormatterTests, FormatChunk_NonPrintableASCII_ReplacedWithDot)
{
  PlainTextFormatter formatter;
  const ProcessingRequest request;
  formatter.initialize(request);

  auto chunk = std::make_shared<Chunk>();
  chunk->descriptor.fileOffset = 0;
  chunk->descriptor.isLastChunk = true;
  std::string data = "Test\x01\x02\x03\n";  // Control characters
  chunk->descriptor.byteCount = data.size();
  chunk->data.assign(data.begin(), data.end());

  auto blocks = formatter.format(chunk);

  const auto& block = blocks[0];
  auto line = block->getLine(0);

  // Control characters should be replaced
  EXPECT_TRUE(line.text.find('.') != std::string_view::npos);
  EXPECT_TRUE(line.text.find("Test") != std::string_view::npos);
}

// Test autowrap with ASCII text
TEST(PlainTextFormatterTests, FormatChunk_AutowrapEnabled_WrapsAtWidth)
{
  PlainTextFormatter formatter;
  const ProcessingRequest request;
  formatter.initialize(request);

  // Enable autowrap with width of 10 characters
  FormatterOptions options;
  options[AUTOWRAP] = "true";
  options[AUTOWIDTH] = "10";
  formatter.setOptions(options);

  auto chunk = std::make_shared<Chunk>();
  chunk->descriptor.fileOffset = 0;
  chunk->descriptor.isLastChunk = true;
  std::string data = "This is a very long line that should wrap";
  chunk->descriptor.byteCount = data.size();
  chunk->data.assign(data.begin(), data.end());

  auto blocks = formatter.format(chunk);

  ASSERT_EQ(blocks.size(), 1);
  const auto& block = blocks[0];

  // Should be wrapped into multiple lines
  ASSERT_GT(block->lines.size(), 1);

  // Check first line
  auto line1 = block->getLine(0);
  EXPECT_EQ(line1.text, "This is a ");
  EXPECT_EQ(line1.information.fileBytes, 10);

  // First line should have isWrapped flag set
  EXPECT_TRUE(block->lines[0].isWrapped);

  // Last line should NOT have isWrapped flag set
  EXPECT_FALSE(block->lines[block->lines.size() - 1].isWrapped);
}

// An autowrap width of 0 means the window has not been measured yet -- a file opened before
// the first paint. It used to be clamped to 1 and wrapped after every character: a 4 MB
// chunk became 4,116,494 lines. Until a width arrives, no wrap.
TEST(PlainTextFormatterTests, FormatChunk_AutowrapWidthZero_DoesNotWrap)
{
  PlainTextFormatter formatter;
  const ProcessingRequest request;
  formatter.initialize(request);

  FormatterOptions options;
  options[AUTOWRAP] = "true";
  options[AUTOWIDTH] = "0";
  formatter.setOptions(options);

  auto chunk = std::make_shared<Chunk>();
  chunk->descriptor.fileOffset = 0;
  chunk->descriptor.isLastChunk = true;
  const std::string data{"This is a very long line that should not wrap"};
  chunk->descriptor.byteCount = data.size();
  chunk->data.assign(data.begin(), data.end());

  const auto blocks{formatter.format(chunk)};
  ASSERT_EQ(blocks.size(), 1U);
  ASSERT_EQ(blocks[0]->lines.size(), 1U);
  EXPECT_EQ(blocks[0]->getLine(0).text, data);
}

// Test autowrap with UTF-8 multibyte characters
TEST(PlainTextFormatterTests, FormatChunk_AutowrapUTF8_CountsCharactersNotBytes)
{
  PlainTextFormatter formatter;
  const ProcessingRequest request;
  formatter.initialize(request);

  // Enable autowrap with width of 8 characters
  FormatterOptions options;
  options[AUTOWRAP] = "true";
  options[AUTOWIDTH] = "8";
  formatter.setOptions(options);

  auto chunk = std::make_shared<Chunk>();
  chunk->descriptor.fileOffset = 0;
  chunk->descriptor.isLastChunk = true;
  // Greek alpha (2 bytes) should count as 1 character
  std::string data = "Hello\xCE\xB1\xCE\xB2\xCE\xB3";  // Hello + 3 Greek letters = 8 chars
  chunk->descriptor.byteCount = data.size();
  chunk->data.assign(data.begin(), data.end());

  auto blocks = formatter.format(chunk);

  ASSERT_EQ(blocks.size(), 1);
  auto block = blocks[0];

  // Should NOT wrap because we have exactly 8 characters
  ASSERT_EQ(block->lines.size(), 1);
  EXPECT_FALSE(block->lines[0].isWrapped);

  // Add one more character to trigger wrap
  data = "Hello\xCE\xB1\xCE\xB2\xCE\xB3X";  // 9 chars
  chunk->data.assign(data.begin(), data.end());
  chunk->descriptor.byteCount = data.size();

  blocks = formatter.format(chunk);
  block = blocks[0];

  // Should wrap into 2 lines
  ASSERT_EQ(block->lines.size(), 2);
  EXPECT_TRUE(block->lines[0].isWrapped);
  EXPECT_FALSE(block->lines[1].isWrapped);
}

// Test autowrap with natural line endings
TEST(PlainTextFormatterTests, FormatChunk_AutowrapWithNewlines_RespectsNaturalEndings)
{
  PlainTextFormatter formatter;
  const ProcessingRequest request;
  formatter.initialize(request);

  // Enable autowrap with width of 10 characters
  FormatterOptions options;
  options[AUTOWRAP] = "true";
  options[AUTOWIDTH] = "10";
  formatter.setOptions(options);

  auto chunk = std::make_shared<Chunk>();
  chunk->descriptor.fileOffset = 0;
  chunk->descriptor.isLastChunk = true;
  // Line with 8 chars + newline should not wrap
  std::string data = "Short\nVery long line that wraps";
  chunk->descriptor.byteCount = data.size();
  chunk->data.assign(data.begin(), data.end());

  auto blocks = formatter.format(chunk);

  ASSERT_EQ(blocks.size(), 1);
  const auto& block = blocks[0];

  // First line: "Short" with newline - should NOT be wrapped
  auto line1 = block->getLine(0);
  EXPECT_EQ(line1.text, "Short");
  EXPECT_FALSE(block->lines[0].isWrapped);

  // Subsequent lines: wrapped from "Very long line that wraps"
  ASSERT_GT(block->lines.size(), 2);
  // First wrapped segment should have isWrapped=true
  EXPECT_TRUE(block->lines[1].isWrapped);
}

// Test file offset tracking with wrapped lines
TEST(PlainTextFormatterTests, FormatChunk_AutowrapFileOffsets_TrackedCorrectly)
{
  PlainTextFormatter formatter;
  const ProcessingRequest request;
  formatter.initialize(request);

  // Enable autowrap with width of 5 characters
  FormatterOptions options;
  options[AUTOWRAP] = "true";
  options[AUTOWIDTH] = "5";
  formatter.setOptions(options);

  auto chunk = std::make_shared<Chunk>();
  chunk->descriptor.fileOffset = 100;
  chunk->descriptor.isLastChunk = true;
  std::string data = "1234567890";  // 10 chars, should wrap into 2 lines
  chunk->descriptor.byteCount = data.size();
  chunk->data.assign(data.begin(), data.end());

  auto blocks = formatter.format(chunk);

  ASSERT_EQ(blocks.size(), 1);
  const auto& block = blocks[0];
  ASSERT_EQ(block->lines.size(), 2);

  // First wrapped line
  auto line1 = block->getLine(0);
  EXPECT_EQ(line1.information.fileOffset, 100);
  EXPECT_EQ(line1.information.fileBytes, 5);
  EXPECT_TRUE(block->lines[0].isWrapped);

  // Second wrapped line
  auto line2 = block->getLine(1);
  EXPECT_EQ(line2.information.fileOffset, 105);
  EXPECT_EQ(line2.information.fileBytes, 5);
  EXPECT_FALSE(block->lines[1].isWrapped);
}

// Test standard wrap option (persistent setting)
TEST(PlainTextFormatterTests, FormatChunk_StandardWrapOption_WorksCorrectly)
{
  PlainTextFormatter formatter;
  const ProcessingRequest request;
  formatter.initialize(request);

  // Enable wrap using standard option (not runtime override)
  FormatterOptions options;
  options["wrap:bool"] = "true";
  options["width:int"] = "6";
  formatter.setOptions(options);

  auto chunk = std::make_shared<Chunk>();
  chunk->descriptor.fileOffset = 0;
  chunk->descriptor.isLastChunk = true;
  std::string data = "HelloWorld";  // 10 chars
  chunk->descriptor.byteCount = data.size();
  chunk->data.assign(data.begin(), data.end());

  auto blocks = formatter.format(chunk);

  ASSERT_EQ(blocks.size(), 1);
  const auto& block = blocks[0];

  // Should wrap into 2 lines (6 chars + 4 chars)
  ASSERT_EQ(block->lines.size(), 2);

  auto line1 = block->getLine(0);
  EXPECT_EQ(line1.text, "HelloW");
  EXPECT_TRUE(block->lines[0].isWrapped);

  auto line2 = block->getLine(1);
  EXPECT_EQ(line2.text, "orld");
  EXPECT_FALSE(block->lines[1].isWrapped);
}

//=============================================================================
// Edge case tests for line endings and buffer boundaries
//=============================================================================

// Test LFCR (two separate line endings - should produce two lines)
TEST(PlainTextFormatterTests, FormatChunk_LFCRLineEnding_TwoSeparateLines)
{
  PlainTextFormatter formatter;
  const ProcessingRequest request;
  formatter.initialize(request);

  auto chunk = std::make_shared<Chunk>();
  chunk->descriptor.fileOffset = 0;
  chunk->descriptor.isLastChunk = true;
  std::string data = "Line1\n\rLine2";
  chunk->descriptor.byteCount = data.size();
  chunk->data.assign(data.begin(), data.end());

  auto blocks = formatter.format(chunk);

  ASSERT_EQ(blocks.size(), 1);
  const auto& block = blocks[0];
  ASSERT_EQ(block->lines.size(), 3);

  auto line1 = block->getLine(0);
  EXPECT_EQ(line1.text, "Line1");
  EXPECT_EQ(line1.information.fileBytes, 6);  // "Line1\n"

  auto line2 = block->getLine(1);
  EXPECT_EQ(line2.text, "");  // Empty line from CR
  EXPECT_EQ(line2.information.fileBytes, 1);  // Just CR

  auto line3 = block->getLine(2);
  EXPECT_EQ(line3.text, "Line2");
}

// Test CR at chunk boundary
TEST(PlainTextFormatterTests, FormatChunk_CRAtChunkBoundary_HandledCorrectly)
{
  PlainTextFormatter formatter;
  const ProcessingRequest request;
  formatter.initialize(request);

  auto chunk = std::make_shared<Chunk>();
  chunk->descriptor.fileOffset = 0;
  chunk->descriptor.isLastChunk = false;
  std::string data = "Line1\r";
  chunk->descriptor.byteCount = data.size();
  chunk->data.assign(data.begin(), data.end());

  auto blocks = formatter.format(chunk);

  ASSERT_EQ(blocks.size(), 1);
  const auto& block = blocks[0];
  ASSERT_EQ(block->lines.size(), 1);

  auto line1 = block->getLine(0);
  EXPECT_EQ(line1.text, "Line1");
  EXPECT_EQ(line1.information.fileBytes, 6);  // "Line1\r"
  EXPECT_FALSE(line1.information.isIncomplete);
}

// Test LF at chunk boundary
TEST(PlainTextFormatterTests, FormatChunk_LFAtChunkBoundary_HandledCorrectly)
{
  PlainTextFormatter formatter;
  const ProcessingRequest request;
  formatter.initialize(request);

  auto chunk = std::make_shared<Chunk>();
  chunk->descriptor.fileOffset = 0;
  chunk->descriptor.isLastChunk = false;
  std::string data = "Line1\n";
  chunk->descriptor.byteCount = data.size();
  chunk->data.assign(data.begin(), data.end());

  auto blocks = formatter.format(chunk);

  ASSERT_EQ(blocks.size(), 1);
  const auto& block = blocks[0];
  ASSERT_EQ(block->lines.size(), 1);

  auto line1 = block->getLine(0);
  EXPECT_EQ(line1.text, "Line1");
  EXPECT_EQ(line1.information.fileBytes, 6);  // "Line1\n"
  EXPECT_FALSE(line1.information.isIncomplete);
}

// Test CRLF at chunk boundary
TEST(PlainTextFormatterTests, FormatChunk_CRLFAtChunkBoundary_HandledCorrectly)
{
  PlainTextFormatter formatter;
  const ProcessingRequest request;
  formatter.initialize(request);

  auto chunk = std::make_shared<Chunk>();
  chunk->descriptor.fileOffset = 0;
  chunk->descriptor.isLastChunk = false;
  std::string data = "Line1\r\n";
  chunk->descriptor.byteCount = data.size();
  chunk->data.assign(data.begin(), data.end());

  auto blocks = formatter.format(chunk);

  ASSERT_EQ(blocks.size(), 1);
  const auto& block = blocks[0];
  ASSERT_EQ(block->lines.size(), 1);

  auto line1 = block->getLine(0);
  EXPECT_EQ(line1.text, "Line1");
  EXPECT_EQ(line1.information.fileBytes, 7);  // "Line1\r\n"
  EXPECT_FALSE(line1.information.isIncomplete);
}

//=============================================================================
// Buffer boundary tests
// Test text buffer with exactly 4 characters left
//=============================================================================

// Test "1234" fits in buffer with 4 chars left
TEST(PlainTextFormatterTests, BufferBoundary_4CharsExactFit)
{
  PlainTextFormatter formatter;
  const ProcessingRequest request;
  formatter.initialize(request);

  // Configure to have very small buffer
  formatter.configureSizes(10, 5, 1024);  // 10 byte buffer, room for "1234" + null

  auto chunk = std::make_shared<Chunk>();
  chunk->descriptor.fileOffset = 0;
  chunk->descriptor.isLastChunk = true;
  std::string data = "AB1234";  // "AB" will fill first, then "1234" should fit
  chunk->descriptor.byteCount = data.size();
  chunk->data.assign(data.begin(), data.end());

  auto blocks = formatter.format(chunk);

  ASSERT_GE(blocks.size(), 1);

  // Should successfully process all data
  bool foundAll = false;
  for (const auto& block : blocks)
  {
    for (size_t i = 0; i < block->lines.size(); ++i)
    {
      auto line = block->getLine(i);
      if (line.text.find("1234") != std::string_view::npos)
      {
        foundAll = true;
      }
    }
  }
  EXPECT_TRUE(foundAll);
}

// Test "1234\r" fits in buffer with 5 chars left (4 + CR terminator)
TEST(PlainTextFormatterTests, BufferBoundary_4CharsPlus_CR_Fits)
{
  PlainTextFormatter formatter;
  const ProcessingRequest request;
  formatter.initialize(request);

  // Configure to have small buffer
  formatter.configureSizes(12, 5, 1024);  // Buffer for "1234\r" + null

  auto chunk = std::make_shared<Chunk>();
  chunk->descriptor.fileOffset = 0;
  chunk->descriptor.isLastChunk = true;
  std::string data = "1234\r";
  chunk->descriptor.byteCount = data.size();
  chunk->data.assign(data.begin(), data.end());

  auto blocks = formatter.format(chunk);

  ASSERT_GE(blocks.size(), 1);

  // Should successfully process "1234" on its own line
  bool found1234 = false;
  for (const auto& block : blocks)
  {
    for (size_t i = 0; i < block->lines.size(); ++i)
    {
      auto line = block->getLine(i);
      if (line.text == "1234")
      {
        found1234 = true;
        EXPECT_EQ(line.information.fileBytes, 5);  // "1234\r"
      }
    }
  }
  EXPECT_TRUE(found1234);
}

// Test "1234\n" fits in buffer with 5 chars left (4 + LF terminator)
TEST(PlainTextFormatterTests, BufferBoundary_4CharsPlus_LF_Fits)
{
  PlainTextFormatter formatter;
  const ProcessingRequest request;
  formatter.initialize(request);

  formatter.configureSizes(12, 5, 1024);

  auto chunk = std::make_shared<Chunk>();
  chunk->descriptor.fileOffset = 0;
  chunk->descriptor.isLastChunk = true;
  std::string data = "1234\n";
  chunk->descriptor.byteCount = data.size();
  chunk->data.assign(data.begin(), data.end());

  auto blocks = formatter.format(chunk);

  ASSERT_GE(blocks.size(), 1);

  bool found1234 = false;
  for (const auto& block : blocks)
  {
    for (size_t i = 0; i < block->lines.size(); ++i)
    {
      auto line = block->getLine(i);
      if (line.text == "1234")
      {
        found1234 = true;
        EXPECT_EQ(line.information.fileBytes, 5);  // "1234\n"
      }
    }
  }
  EXPECT_TRUE(found1234);
}

// Test "1234\r\n" fits in buffer with 6 chars left (4 + CRLF terminator)
TEST(PlainTextFormatterTests, BufferBoundary_4CharsPlus_CRLF_Fits)
{
  PlainTextFormatter formatter;
  const ProcessingRequest request;
  formatter.initialize(request);

  formatter.configureSizes(13, 5, 1024);

  auto chunk = std::make_shared<Chunk>();
  chunk->descriptor.fileOffset = 0;
  chunk->descriptor.isLastChunk = true;
  std::string data = "1234\r\n";
  chunk->descriptor.byteCount = data.size();
  chunk->data.assign(data.begin(), data.end());

  auto blocks = formatter.format(chunk);

  ASSERT_GE(blocks.size(), 1);

  bool found1234 = false;
  for (const auto& block : blocks)
  {
    for (size_t i = 0; i < block->lines.size(); ++i)
    {
      auto line = block->getLine(i);
      if (line.text == "1234")
      {
        found1234 = true;
        EXPECT_EQ(line.information.fileBytes, 6);  // "1234\r\n"
      }
    }
  }
  EXPECT_TRUE(found1234);
}

// Test "1234\n\r" does NOT fit in buffer with only 6 chars left
// This should create two lines: "1234\n" and "\r"
TEST(PlainTextFormatterTests, BufferBoundary_4CharsPlus_LFCR_TwoLines)
{
  PlainTextFormatter formatter;
  const ProcessingRequest request;
  formatter.initialize(request);

  // Small buffer that can hold "1234" but forces LFCR to split
  formatter.configureSizes(20, 10, 1024);

  auto chunk = std::make_shared<Chunk>();
  chunk->descriptor.fileOffset = 0;
  chunk->descriptor.isLastChunk = true;
  std::string data = "1234\n\rNext";
  chunk->descriptor.byteCount = data.size();
  chunk->data.assign(data.begin(), data.end());

  auto blocks = formatter.format(chunk);

  ASSERT_GE(blocks.size(), 1);

  // Should have at least 3 lines: "1234", empty from CR, "Next"
  size_t totalLines = 0;
  for (const auto& block : blocks)
  {
    totalLines += block->lines.size();
  }
  EXPECT_GE(totalLines, 3);

  // Verify first line is "1234"
  auto line1 = blocks[0]->getLine(0);
  EXPECT_EQ(line1.text, "1234");
  EXPECT_EQ(line1.information.fileBytes, 5);  // "1234\n"
}

// Test mixed line endings in sequence
TEST(PlainTextFormatterTests, FormatChunk_MixedLineEndings_AllHandledCorrectly)
{
  PlainTextFormatter formatter;
  const ProcessingRequest request;
  formatter.initialize(request);

  auto chunk = std::make_shared<Chunk>();
  chunk->descriptor.fileOffset = 0;
  chunk->descriptor.isLastChunk = true;
  std::string data = "LF\nCR\rCRLF\r\nLFCR\n\rEnd";
  chunk->descriptor.byteCount = data.size();
  chunk->data.assign(data.begin(), data.end());

  auto blocks = formatter.format(chunk);

  ASSERT_EQ(blocks.size(), 1);
  const auto& block = blocks[0];

  // Should have: "LF", "CR", "CRLF", "LFCR", "", "End" = 6 lines
  ASSERT_EQ(block->lines.size(), 6);

  EXPECT_EQ(block->getLine(0).text, "LF");
  EXPECT_EQ(block->getLine(0).information.fileBytes, 3);  // "LF\n"

  EXPECT_EQ(block->getLine(1).text, "CR");
  EXPECT_EQ(block->getLine(1).information.fileBytes, 3);  // "CR\r"

  EXPECT_EQ(block->getLine(2).text, "CRLF");
  EXPECT_EQ(block->getLine(2).information.fileBytes, 6);  // "CRLF\r\n"

  EXPECT_EQ(block->getLine(3).text, "LFCR");
  EXPECT_EQ(block->getLine(3).information.fileBytes, 5);  // "LFCR\n"

  EXPECT_EQ(block->getLine(4).text, "");
  EXPECT_EQ(block->getLine(4).information.fileBytes, 1);  // "\r"

  EXPECT_EQ(block->getLine(5).text, "End");
}

// Test CR followed by non-LF character
TEST(PlainTextFormatterTests, FormatChunk_CR_FollowedByNonLF_TwoLines)
{
  PlainTextFormatter formatter;
  const ProcessingRequest request;
  formatter.initialize(request);

  auto chunk = std::make_shared<Chunk>();
  chunk->descriptor.fileOffset = 0;
  chunk->descriptor.isLastChunk = true;
  std::string data = "Line1\rALine2";
  chunk->descriptor.byteCount = data.size();
  chunk->data.assign(data.begin(), data.end());

  auto blocks = formatter.format(chunk);

  ASSERT_EQ(blocks.size(), 1);
  const auto& block = blocks[0];
  ASSERT_EQ(block->lines.size(), 2);

  auto line1 = block->getLine(0);
  EXPECT_EQ(line1.text, "Line1");
  EXPECT_EQ(line1.information.fileBytes, 6);  // "Line1\r"

  auto line2 = block->getLine(1);
  EXPECT_EQ(line2.text, "ALine2");
}

//=============================================================================
// Tab expansion tests
//=============================================================================

namespace
{
std::shared_ptr<fview::Chunk> makeTabChunk(const std::string& data)
{
  auto chunk = std::make_shared<fview::Chunk>();
  chunk->descriptor.fileOffset  = 0;
  chunk->descriptor.isLastChunk = true;
  chunk->descriptor.byteCount   = data.size();
  chunk->data.assign(data.begin(), data.end());
  return chunk;
}
}  // namespace

TEST(PlainTextFormatterTests, Tab_BasicExpansion)
{
  // "A\tB" with tab-width=4: tab at col 1 advances to col 4 (3 spaces)
  PlainTextFormatter formatter;
  const ProcessingRequest request;
  formatter.initialize(request);
  formatter.setOptions({{"tab-width:int", "4"}});

  auto blocks = formatter.format(makeTabChunk("A\tB\n"));

  ASSERT_EQ(blocks[0]->lines.size(), 1U);
  EXPECT_EQ(blocks[0]->getLine(0).text, "A   B");
}

TEST(PlainTextFormatterTests, Tab_AtColumnZero)
{
  // Tab at col 0 expands to a full tab stop (4 spaces)
  PlainTextFormatter formatter;
  const ProcessingRequest request;
  formatter.initialize(request);
  formatter.setOptions({{"tab-width:int", "4"}});

  auto blocks = formatter.format(makeTabChunk("\tA\n"));

  ASSERT_EQ(blocks[0]->lines.size(), 1U);
  EXPECT_EQ(blocks[0]->getLine(0).text, "    A");
}

TEST(PlainTextFormatterTests, Tab_AlreadyOnTabStop)
{
  // "ABCD\tE" — tab at col 4 with tab-width=4 advances to col 8 (4 spaces)
  PlainTextFormatter formatter;
  const ProcessingRequest request;
  formatter.initialize(request);
  formatter.setOptions({{"tab-width:int", "4"}});

  auto blocks = formatter.format(makeTabChunk("ABCD\tE\n"));

  ASSERT_EQ(blocks[0]->lines.size(), 1U);
  EXPECT_EQ(blocks[0]->getLine(0).text, "ABCD    E");
}

TEST(PlainTextFormatterTests, Tab_MultipleConsecutive)
{
  // Two tabs at col 0 and col 4, each expanding to 4 spaces → 8 spaces total
  PlainTextFormatter formatter;
  const ProcessingRequest request;
  formatter.initialize(request);
  formatter.setOptions({{"tab-width:int", "4"}});

  auto blocks = formatter.format(makeTabChunk("\t\t\n"));

  ASSERT_EQ(blocks[0]->lines.size(), 1U);
  EXPECT_EQ(blocks[0]->getLine(0).text, "        ");
}

TEST(PlainTextFormatterTests, Tab_Width8)
{
  // "AB\tC" with tab-width=8: tab at col 2 advances to col 8 (6 spaces)
  PlainTextFormatter formatter;
  const ProcessingRequest request;
  formatter.initialize(request);
  formatter.setOptions({{"tab-width:int", "8"}});

  auto blocks = formatter.format(makeTabChunk("AB\tC\n"));

  ASSERT_EQ(blocks[0]->lines.size(), 1U);
  EXPECT_EQ(blocks[0]->getLine(0).text, "AB      C");
}

TEST(PlainTextFormatterTests, Tab_WrapBeforeTab)
{
  // "ABCD\tEFGH" with tab-width=4, wrap=8:
  // Tab at col 4 would reach col 8 (the wrap boundary) → wrap before it.
  // Continuation line starts with tab at col 0 → expands to 4 spaces.
  PlainTextFormatter formatter;
  const ProcessingRequest request;
  formatter.initialize(request);
  formatter.setOptions({{"tab-width:int", "4"}, {"wrap:bool", "true"}, {"width:int", "8"}});

  auto blocks = formatter.format(makeTabChunk("ABCD\tEFGH\n"));

  ASSERT_EQ(blocks[0]->lines.size(), 2U);
  EXPECT_EQ(blocks[0]->getLine(0).text, "ABCD");
  EXPECT_TRUE(blocks[0]->lines[0].isWrapped);
  EXPECT_EQ(blocks[0]->getLine(1).text, "    EFGH");
}

TEST(PlainTextFormatterTests, Tab_WidthZero_RenderedAsUnprintable)
{
  // tab-width=0 means "treat tab as an unprintable character" → rendered as '.'.
  PlainTextFormatter formatter;
  const ProcessingRequest request;
  formatter.initialize(request);
  formatter.setOptions({{"tab-width:int", "0"}});
  EXPECT_EQ(formatter.getOptions().at("tab-width:int"), "0");

  auto blocks = formatter.format(makeTabChunk("A\tB\n"));

  ASSERT_EQ(blocks[0]->lines.size(), 1U);
  EXPECT_EQ(blocks[0]->getLine(0).text, "A.B");
}

TEST(PlainTextFormatterTests, Tab_WidthOne_EachTabBecomesOneSpace)
{
  // With tab-width=1, spaces = 1 - (col % 1) = 1 for every column.
  // Every tab expands to exactly one space regardless of position.
  PlainTextFormatter formatter;
  const ProcessingRequest request;
  formatter.initialize(request);
  formatter.setOptions({{"tab-width:int", "1"}});

  auto blocks = formatter.format(makeTabChunk("A\tBC\tD\n"));

  ASSERT_EQ(blocks[0]->lines.size(), 1U);
  EXPECT_EQ(blocks[0]->getLine(0).text, "A BC D");
}

// When a chunk ends with a lone CR (the matching LF is in the next chunk), the last
// line must be marked incomplete so Manager restarts at that line's offset rather than
// advancing past the CR — which would produce a spurious empty line from the leading LF.
TEST(PlainTextFormatterTests, FormatChunk_CRLFSplitAtChunkBoundary_LastLineMarkedIncomplete)
{
  PlainTextFormatter formatter;
  ProcessingRequest request;
  request.formatType = "text";
  formatter.initialize(request);

  // "Line1\r\n" is a complete CRLF line; "Line2\r" ends with a lone CR (LF in next chunk).
  auto chunk{std::make_shared<Chunk>()};
  chunk->descriptor.fileOffset = 0;
  chunk->descriptor.isLastChunk = false;
  const std::string data{"Line1\r\nLine2\r"};
  chunk->descriptor.byteCount = data.size();
  chunk->data.assign(data.begin(), data.end());

  const auto blocks{formatter.format(chunk)};

  ASSERT_EQ(blocks.size(), 1U);
  const auto& block{blocks[0]};
  ASSERT_EQ(block->lines.size(), 2U);

  const auto line1{block->getLine(0)};
  EXPECT_EQ(line1.text, "Line1");
  EXPECT_EQ(line1.information.fileBytes, 7U);  // "Line1\r\n"
  EXPECT_FALSE(line1.information.isIncomplete);

  const auto line2{block->getLine(1)};
  EXPECT_EQ(line2.text, "Line2");
  EXPECT_EQ(line2.information.fileOffset, 7U);
  EXPECT_TRUE(line2.information.isIncomplete);  // CR-only split — Manager must restart here
}

// After Manager restarts at the incomplete line's fileOffset, the formatter receives a
// chunk that starts at that line's beginning and now contains the full CRLF. It must
// produce exactly one complete line with no spurious empty line from the leading LF.
TEST(PlainTextFormatterTests, FormatChunk_CRLFSplitRestart_NoSpuriousEmptyLine)
{
  PlainTextFormatter formatter;
  ProcessingRequest request;
  request.formatType = "text";
  formatter.initialize(request);

  // Simulates the restart chunk: begins at the fileOffset of the incomplete line (7),
  // now with the full CRLF available in a single chunk.
  auto chunk{std::make_shared<Chunk>()};
  chunk->descriptor.fileOffset = 7;
  chunk->descriptor.isLastChunk = true;
  const std::string data{"Line2\r\n"};
  chunk->descriptor.byteCount = data.size();
  chunk->data.assign(data.begin(), data.end());

  const auto blocks{formatter.format(chunk)};

  ASSERT_EQ(blocks.size(), 1U);
  const auto& block{blocks[0]};
  ASSERT_EQ(block->lines.size(), 1U);  // Exactly one line — no spurious empty line

  const auto line{block->getLine(0)};
  EXPECT_EQ(line.text, "Line2");
  EXPECT_EQ(line.information.fileBytes, 7U);   // "Line2\r\n"
  EXPECT_FALSE(line.information.isIncomplete);
  EXPECT_TRUE(line.information.isEndOfFile);
}
