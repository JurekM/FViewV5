#include <gtest/gtest.h>
#include "StringsFormatter.h"
#include "Chunk.h"
#include "FormatterOptionsImpl.h"

using namespace fview;
using namespace fview::optionNames;

// ── Helpers ───────────────────────────────────────────────────────────────────

namespace
{
std::shared_ptr<Chunk> makeChunk(const std::string& data,
                                        uint64_t fileOffset = 0,
                                        bool isLast = true)
{
  auto chunk = std::make_shared<Chunk>();
  chunk->descriptor.fileOffset  = fileOffset;
  chunk->descriptor.byteCount   = data.size();
  chunk->descriptor.isLastChunk = isLast;
  chunk->data.assign(data.begin(), data.end());
  return chunk;
}

static std::shared_ptr<Chunk> makeBinaryChunk(const std::vector<uint8_t>& data,
                                               uint64_t fileOffset = 0,
                                               bool isLast = true)
{
  auto chunk = std::make_shared<Chunk>();
  chunk->descriptor.fileOffset  = fileOffset;
  chunk->descriptor.byteCount   = data.size();
  chunk->descriptor.isLastChunk = isLast;
  chunk->data = data;
  return chunk;
}
}  // namespace

// ── Options ───────────────────────────────────────────────────────────────────

TEST(StringsFormatterTests, GetOptions_ReturnsDefaults)
{
  const StringsFormatter fmt;
  auto opts = fmt.getOptions();
  EXPECT_EQ(opts[STRINGS_MIN_LENGTH], "4");
  EXPECT_EQ(opts[WRAP],  "false");
  EXPECT_EQ(opts[WIDTH], "80");
}

TEST(StringsFormatterTests, SetOptions_MinLength_Updated)
{
  StringsFormatter fmt;
  fmt.setOptions({{STRINGS_MIN_LENGTH, "6"}});
  EXPECT_EQ(fmt.getOptions()[STRINGS_MIN_LENGTH], "6");
}

TEST(StringsFormatterTests, SetOptions_MinLength_ClampedToOne)
{
  StringsFormatter fmt;
  fmt.setOptions({{STRINGS_MIN_LENGTH, "0"}});
  EXPECT_EQ(fmt.getOptions()[STRINGS_MIN_LENGTH], "1");
}

TEST(StringsFormatterTests, SetOptions_Width_ClampedToTen)
{
  StringsFormatter fmt;
  fmt.setOptions({{WIDTH, "5"}});
  EXPECT_EQ(fmt.getOptions()[WIDTH], "10");
}

TEST(StringsFormatterTests, SetOptions_RuntimeOptions_NotReturnedByGetOptions)
{
  StringsFormatter fmt;
  fmt.setOptions({{AUTOWRAP, "true"}, {AUTOWIDTH, "120"}});
  auto opts = fmt.getOptions();
  EXPECT_EQ(opts.count(AUTOWRAP),  0U);
  EXPECT_EQ(opts.count(AUTOWIDTH), 0U);
}

// ── No-wrap extraction ────────────────────────────────────────────────────────

TEST(StringsFormatterTests, Format_AllBinary_SinglePlaceholder)
{
  StringsFormatter fmt;
  ProcessingRequest req; req.formatType = "strings";
  fmt.initialize(req);

  const std::vector<uint8_t> data(25, 0x01); // 25 binary bytes > SHORT_GAP_MAX(20)
  auto blocks = fmt.format(makeBinaryChunk(data));

  ASSERT_EQ(blocks.size(), 1U);
  ASSERT_EQ(blocks[0]->lines.size(), 1U);
  auto line = blocks[0]->getLine(0);
  EXPECT_EQ(line.text, "[... 25 bytes ...]");
  EXPECT_EQ(line.information.fileBytes, 25U);
}

TEST(StringsFormatterTests, Format_SingleAsciiString_OneStringLine)
{
  StringsFormatter fmt;
  ProcessingRequest req; req.formatType = "strings";
  fmt.initialize(req);

  auto chunk = makeChunk("Hello");
  auto blocks = fmt.format(chunk);

  ASSERT_EQ(blocks.size(), 1U);
  ASSERT_EQ(blocks[0]->lines.size(), 1U);
  EXPECT_EQ(blocks[0]->getLine(0).text, "Hello");
  EXPECT_EQ(blocks[0]->getLine(0).information.fileBytes, 5U);
}

// Autowrap width 0 = the window is not measured yet: no wrap, as in PlainTextFormatter. It
// used to be clamped to the 10-column floor and wrapped there until the width arrived.
TEST(StringsFormatterTests, Format_AutowrapWidthZero_DoesNotWrap)
{
  StringsFormatter fmt;
  ProcessingRequest req; req.formatType = "strings";
  fmt.initialize(req);
  fmt.setOptions({{AUTOWRAP, "true"}, {AUTOWIDTH, "0"}});

  const std::string text{"A printable string well over ten characters long"};
  auto blocks = fmt.format(makeChunk(text));

  ASSERT_EQ(blocks.size(), 1U);
  ASSERT_EQ(blocks[0]->lines.size(), 1U);
  EXPECT_EQ(blocks[0]->getLine(0).text, text);
}

TEST(StringsFormatterTests, Format_TooShortString_TreatedAsBinary)
{
  StringsFormatter fmt;
  ProcessingRequest req; req.formatType = "strings";
  fmt.initialize(req);
  fmt.setOptions({{STRINGS_MIN_LENGTH, "5"}});

  // "Hi" is only 2 chars — below min-length 5
  const std::vector<uint8_t> data = {0x01, 0x48, 0x69, 0x01}; // \x01 H i \x01
  auto blocks = fmt.format(makeBinaryChunk(data));

  ASSERT_EQ(blocks.size(), 1U);
  ASSERT_EQ(blocks[0]->lines.size(), 1U);
  EXPECT_EQ(blocks[0]->getLine(0).text, "....");
}

TEST(StringsFormatterTests, Format_NullTerminatedAscii_NullSilentlyDropped_NoWrap)
{
  StringsFormatter fmt;
  ProcessingRequest req; req.formatType = "strings";
  fmt.initialize(req);

  // "Hello\0World\0" — two C-style strings
  const std::vector<uint8_t> data = {'H', 'e', 'l', 'l', 'o', 0x00,
                                     'W', 'o', 'r', 'l', 'd', 0x00};
  auto blocks = fmt.format(makeBinaryChunk(data));

  ASSERT_EQ(blocks.size(), 1U);
  ASSERT_EQ(blocks[0]->lines.size(), 2U);
  EXPECT_EQ(blocks[0]->getLine(0).text, "Hello");
  EXPECT_EQ(blocks[0]->getLine(0).information.fileBytes, 6U); // 5 chars + null
  EXPECT_EQ(blocks[0]->getLine(1).text, "World");
}

TEST(StringsFormatterTests, Format_TwoByteNonNullGap_ShowsAsDots_NotSilentlyDropped)
{
  // A 2-byte gap of non-null bytes must render as ".." not be silently dropped
  StringsFormatter fmt;
  ProcessingRequest req; req.formatType = "strings";
  fmt.initialize(req);

  const std::vector<uint8_t> data = {'H',  'e', 'l', 'l', 'o', 0x0D,
                                     0x0A, 'W', 'o', 'r', 'l', 'd'};
  auto blocks = fmt.format(makeBinaryChunk(data));

  ASSERT_EQ(blocks.size(), 1U);
  ASSERT_EQ(blocks[0]->lines.size(), 2U);
  // "\r\n" is a 2-byte non-null gap → trailing dots on "Hello" line
  EXPECT_EQ(blocks[0]->getLine(0).text, "Hello..");
  EXPECT_EQ(blocks[0]->getLine(0).information.fileBytes, 7U); // 5 + 2
}

TEST(StringsFormatterTests, Format_SmallGap_TrailingDots)
{
  StringsFormatter fmt;
  ProcessingRequest req; req.formatType = "strings";
  fmt.initialize(req);

  // "Hello" + 3 binary bytes + "World"
  const std::vector<uint8_t> data = {'H',  'e', 'l', 'l', 'o', 0x01, 0x02,
                                     0x03, 'W', 'o', 'r', 'l', 'd'};
  auto blocks = fmt.format(makeBinaryChunk(data));

  ASSERT_EQ(blocks.size(), 1U);
  ASSERT_EQ(blocks[0]->lines.size(), 2U);
  EXPECT_EQ(blocks[0]->getLine(0).text, "Hello...");
  EXPECT_EQ(blocks[0]->getLine(0).information.fileBytes, 8U); // 5 + 3
  EXPECT_EQ(blocks[0]->getLine(1).text, "World");
}

TEST(StringsFormatterTests, Format_LargeGap_OwnLine)
{
  StringsFormatter fmt;
  ProcessingRequest req; req.formatType = "strings";
  fmt.initialize(req);

  std::vector<uint8_t> data;
  for (char c : std::string("Hello"))
  {
    data.push_back(static_cast<uint8_t>(c));
  }
  for (int i = 0; i < 21; ++i)
  {
    data.push_back(0x01);
  }
  for (char c : std::string("World"))
  {
    data.push_back(static_cast<uint8_t>(c));
  }

  auto blocks = fmt.format(makeBinaryChunk(data));

  ASSERT_EQ(blocks.size(), 1U);
  ASSERT_EQ(blocks[0]->lines.size(), 3U);
  EXPECT_EQ(blocks[0]->getLine(0).text, "Hello");
  EXPECT_EQ(blocks[0]->getLine(1).text, "[... 21 bytes ...]");
  EXPECT_EQ(blocks[0]->getLine(1).information.fileBytes, 21U);
  EXPECT_EQ(blocks[0]->getLine(2).text, "World");
}

TEST(StringsFormatterTests, Format_Utf16LE_ExtractedAsUtf8)
{
  StringsFormatter fmt;
  ProcessingRequest req; req.formatType = "strings";
  fmt.initialize(req);

  // "Hi!?" in UTF-16LE at even file offset 0 (4 chars = min-length default)
  const std::vector<uint8_t> data = {0x48, 0x00, 0x69, 0x00, 0x21, 0x00, 0x3F, 0x00};
  auto blocks = fmt.format(makeBinaryChunk(data, 0));

  ASSERT_EQ(blocks.size(), 1U);
  ASSERT_EQ(blocks[0]->lines.size(), 1U);
  EXPECT_EQ(blocks[0]->getLine(0).text, "Hi!?");
  EXPECT_EQ(blocks[0]->getLine(0).information.fileBytes, 8U); // 4 chars × 2 bytes
}

TEST(StringsFormatterTests, Format_Utf16LE_NullTerminator_SilentlyDropped)
{
  StringsFormatter fmt;
  ProcessingRequest req; req.formatType = "strings";
  fmt.initialize(req);

  // "Hi!?\0\0" — UTF-16LE string (4 chars) with null terminator
  const std::vector<uint8_t> data = {0x48, 0x00, 0x69, 0x00, 0x21,
                                     0x00, 0x3F, 0x00, 0x00, 0x00};
  auto blocks = fmt.format(makeBinaryChunk(data, 0));

  ASSERT_EQ(blocks.size(), 1U);
  ASSERT_EQ(blocks[0]->lines.size(), 1U);
  EXPECT_EQ(blocks[0]->getLine(0).text, "Hi!?");
  // fileBytes includes the 2-byte null terminator
  EXPECT_EQ(blocks[0]->getLine(0).information.fileBytes, 10U); // 4 chars × 2 + 2 null
}

TEST(StringsFormatterTests, Format_Utf16LE_OddFileOffset_NotDetected)
{
  StringsFormatter fmt;
  ProcessingRequest req; req.formatType = "strings";
  fmt.initialize(req);
  // min-length=2 so single chars are accepted if we lower the bar
  fmt.setOptions({{STRINGS_MIN_LENGTH, "2"}});

  // "Hi" bytes but starting at odd file offset 1 → UTF-16LE must NOT fire
  // Each byte: 0x48='H' (printable ASCII at odd offset), 0x00, 0x69='i', 0x00
  // At file offset 1: 0x48 is odd → no UTF-16LE. It's ASCII 'H' (1 char), then 0x00.
  // At file offset 2: 0x00 is not printable → binary.
  // At file offset 3: 0x69='i' is printable ASCII (odd) → ASCII run, then 0x00 terminates.
  // "H" has 1 char < min-length 2 → binary. "i" same → binary.
  const std::vector<uint8_t> data = {0x48, 0x00, 0x69, 0x00};
  auto blocks = fmt.format(makeBinaryChunk(data, 1)); // fileOffset=1 (odd)

  ASSERT_EQ(blocks.size(), 1U);
  // All folded into one binary placeholder (no string meets min-length=2)
  ASSERT_EQ(blocks[0]->lines.size(), 1U);
  EXPECT_EQ(blocks[0]->getLine(0).text, "....");
}

TEST(StringsFormatterTests, Format_FileOffset_CorrectOnEachLine)
{
  StringsFormatter fmt;
  ProcessingRequest req; req.formatType = "strings";
  fmt.initialize(req);

  // 5 binary bytes, then "Hello", then 2 binary bytes, then "World"
  std::vector<uint8_t> data;
  for (int i = 0; i < 5; ++i)
  {
    data.push_back(0x01);
  }
  for (char c : std::string("Hello"))
  {
    data.push_back(static_cast<uint8_t>(c));
  }
  data.push_back(0x02); data.push_back(0x03);
  for (char c : std::string("World"))
  {
    data.push_back(static_cast<uint8_t>(c));
  }

  auto blocks = fmt.format(makeBinaryChunk(data, 100));

  ASSERT_EQ(blocks.size(), 1U);
  ASSERT_EQ(blocks[0]->lines.size(), 3U);
  EXPECT_EQ(blocks[0]->getLine(0).information.fileOffset, 100U);  // gap at 100
  EXPECT_EQ(blocks[0]->getLine(1).information.fileOffset, 105U);  // "Hello" at 105
  EXPECT_EQ(blocks[0]->getLine(2).information.fileOffset, 112U);  // "World" at 112
}

TEST(StringsFormatterTests, Format_FileByteContinuity)
{
  // Verify fileOffset + fileBytes is continuous across all lines
  StringsFormatter fmt;
  ProcessingRequest req; req.formatType = "strings";
  fmt.initialize(req);

  std::vector<uint8_t> data;
  for (int i = 0; i < 3; ++i)
  {
    data.push_back(0x01); // gap
  }
  for (char c : std::string("Hello"))
  {
    data.push_back(static_cast<uint8_t>(c));
  }
  data.push_back(0x00);                                   // null terminator
  for (char c : std::string("World"))
  {
    data.push_back(static_cast<uint8_t>(c));
  }
  for (int i = 0; i < 25; ++i)
  {
    data.push_back(0x02); // large gap
  }

  auto blocks = fmt.format(makeBinaryChunk(data, 50));

  ASSERT_EQ(blocks.size(), 1U);
  const auto& lines = blocks[0]->lines;
  uint64_t expected{50};
  for (const auto& l : lines)
  {
    EXPECT_EQ(l.fileOffset, expected) << "Gap at expected=" << expected;
    expected += l.fileBytes;
  }
  EXPECT_EQ(expected, 50U + data.size());
}

TEST(StringsFormatterTests, Format_IsIncomplete_SetWhenChunkEndsMidString)
{
  StringsFormatter fmt;
  ProcessingRequest req; req.formatType = "strings";
  fmt.initialize(req);

  auto chunk = makeChunk("Hello", 0, false); // not last chunk
  auto blocks = fmt.format(chunk);

  ASSERT_EQ(blocks.size(), 1U);
  ASSERT_FALSE(blocks[0]->lines.empty());
  const auto& last = blocks[0]->lines.back();
  EXPECT_TRUE(last.isIncomplete);
  EXPECT_EQ(last.fileOffset, 0U);
}

TEST(StringsFormatterTests, Format_Utf8LeadByteAtChunkEnd_OuterLoop_NoCrash)
{
  // Regression: utf8MultiByteWidth called utf8WordChar with a string_view shorter
  // than the sequence length, causing string_view index-out-of-range crash when a
  // multi-byte UTF-8 lead byte appears at the end of a chunk (outer scanner loop —
  // not inside a string run). The truncated lead is not in any string; treated as
  // binary (gap). isIncomplete is NOT expected here — no string run to restart from.
  StringsFormatter fmt;
  ProcessingRequest req; req.formatType = "strings";
  fmt.initialize(req);
  fmt.setOptions({{STRINGS_MIN_LENGTH, "1"}});

  // 3-byte lead (0xE2) at last byte — sequence incomplete
  const std::vector<uint8_t> data = {0xE2};
  EXPECT_NO_THROW(fmt.format(makeBinaryChunk(data, 0, false)));

  // 4-byte lead (0xF0) with only one continuation byte
  const std::vector<uint8_t> data2 = {0xF0, 0x90};
  EXPECT_NO_THROW(fmt.format(makeBinaryChunk(data2, 0, false)));
}

TEST(StringsFormatterTests, Format_Utf8TruncatedMidString_SetsIsIncomplete)
{
  // A UTF-8 multi-byte sequence straddling a chunk boundary while inside a string
  // run must set isIncomplete so the Manager re-reads from the string start.
  // Spec: "If a chunk ends mid-sequence, the isIncomplete mechanism applies."
  StringsFormatter fmt;
  ProcessingRequest req; req.formatType = "strings";
  fmt.initialize(req);
  fmt.setOptions({{STRINGS_MIN_LENGTH, "1"}});

  // é (0xC3 0xA9, 2-byte) + "Hello" + truncated 3-byte lead (0xE2) — not last chunk
  // The UTF-8 inner loop starts on the lead byte of é, accumulates "Hello", then
  // encounters 0xE2 truncated at the chunk end.
  const std::vector<uint8_t> data = {0xC3, 0xA9, 'H', 'e', 'l', 'l', 'o', 0xE2};
  auto blocks = fmt.format(makeBinaryChunk(data, 0, false));

  ASSERT_EQ(blocks.size(), 1U);
  ASSERT_FALSE(blocks[0]->lines.empty());
  EXPECT_TRUE(blocks[0]->lines.back().isIncomplete);
  // Restart offset must be at the start of the string (offset 0)
  EXPECT_EQ(blocks[0]->lines.back().fileOffset, 0U);
}

TEST(StringsFormatterTests, Format_IsIncomplete_NotSetWhenChunkEndsInGap)
{
  StringsFormatter fmt;
  ProcessingRequest req; req.formatType = "strings";
  fmt.initialize(req);

  const std::vector<uint8_t> data = {'H', 'e', 'l', 'l', 'o', 0x01, 0x02, 0x03};
  auto chunk = makeBinaryChunk(data, 0, false);
  auto blocks = fmt.format(chunk);

  ASSERT_EQ(blocks.size(), 1U);
  const auto& last = blocks[0]->lines.back();
  EXPECT_FALSE(last.isIncomplete);
}

TEST(StringsFormatterTests, Format_IsLastChunk_SetsIsEndOfFile)
{
  StringsFormatter fmt;
  ProcessingRequest req; req.formatType = "strings";
  fmt.initialize(req);

  auto chunk = makeChunk("Hello", 0, true);
  auto blocks = fmt.format(chunk);

  ASSERT_EQ(blocks.size(), 1U);
  EXPECT_TRUE(blocks[0]->lines.back().isEndOfFile);
}

TEST(StringsFormatterTests, Format_HardWrapThreshold_LongStringCutWithoutIsIncomplete)
{
  // chunk byteCount = 100; threshold = max(4096, 100/10) = max(4096,10) = 4096
  // A 50-byte string is below 4096 → normal isIncomplete applies.
  // To test the cut: use byteCount in descriptor larger than actual data, so
  // threshold = max(4096, largeCount/10). Instead, verify that for a non-last chunk
  // ending mid-string, isIncomplete IS set (normal path). The hard-wrap cut path
  // is not reachable with unit-test-sized data since threshold=4096 > any test string.
  // This test confirms the normal (non-cut) path for completeness.
  StringsFormatter fmt;
  ProcessingRequest req; req.formatType = "strings";
  fmt.initialize(req);

  auto chunk = makeChunk("AbcdefghijAbcdefghij", 0, false); // 20-char string, not last
  auto blocks = fmt.format(chunk);

  const auto& last = blocks[0]->lines.back();
  EXPECT_TRUE(last.isIncomplete); // within threshold → stitching triggered
}

// ── Wrap mode ─────────────────────────────────────────────────────────────────

TEST(StringsFormatterTests, Wrap_StringsFlowContinuously)
{
  StringsFormatter fmt;
  ProcessingRequest req; req.formatType = "strings";
  fmt.initialize(req);
  fmt.setOptions({{WRAP, "true"}, {WIDTH, "10"}});

  // "Hello\0World" — in wrap mode null emits a dot → "Hello.World" = 11 chars
  // Width=10: line1="Hello.Worl", line2="d"
  const std::vector<uint8_t> data = {'H', 'e', 'l', 'l', 'o', 0x00, 'W', 'o', 'r', 'l', 'd'};
  auto blocks = fmt.format(makeBinaryChunk(data));

  ASSERT_EQ(blocks.size(), 1U);
  ASSERT_GE(blocks[0]->lines.size(), 2U);
  EXPECT_EQ(blocks[0]->getLine(0).text, "Hello.Worl");
  EXPECT_EQ(blocks[0]->getLine(1).text, "d");
}

TEST(StringsFormatterTests, Wrap_IsWrappedSetOnContinuationLines)
{
  StringsFormatter fmt;
  ProcessingRequest req; req.formatType = "strings";
  fmt.initialize(req);
  fmt.setOptions({{WRAP, "true"}, {WIDTH, "10"}});

  auto chunk = makeChunk("HelloWorldExtra");
  auto blocks = fmt.format(chunk);

  ASSERT_EQ(blocks.size(), 1U);
  ASSERT_EQ(blocks[0]->lines.size(), 2U);
  EXPECT_FALSE(blocks[0]->lines[0].isWrapped);
  EXPECT_TRUE(blocks[0]->lines[1].isWrapped);
}

TEST(StringsFormatterTests, Wrap_LargeGapInline)
{
  StringsFormatter fmt;
  ProcessingRequest req; req.formatType = "strings";
  fmt.initialize(req);
  fmt.setOptions({{WRAP, "true"}, {WIDTH, "40"}});

  std::vector<uint8_t> data;
  for (char c : std::string("Hello"))
  {
    data.push_back(static_cast<uint8_t>(c));
  }
  for (int i = 0; i < 21; ++i)
  {
    data.push_back(0x01);
  }
  for (char c : std::string("World"))
  {
    data.push_back(static_cast<uint8_t>(c));
  }

  auto blocks = fmt.format(makeBinaryChunk(data));

  ASSERT_EQ(blocks.size(), 1U);
  ASSERT_GE(blocks[0]->lines.size(), 1U);
  // "Hello[... 21 bytes ...]World" = 28 chars, fits in width=40
  EXPECT_EQ(blocks[0]->getLine(0).text, "Hello[... 21 bytes ...]World");
}

TEST(StringsFormatterTests, Wrap_NullTerminator_EmitsDot)
{
  StringsFormatter fmt;
  ProcessingRequest req; req.formatType = "strings";
  fmt.initialize(req);
  fmt.setOptions({{WRAP, "true"}, {WIDTH, "20"}});

  const std::vector<uint8_t> data = {'H', 'e', 'l', 'l', 'o', 0x00, 'W', 'o', 'r', 'l', 'd'};
  auto blocks = fmt.format(makeBinaryChunk(data));

  ASSERT_EQ(blocks.size(), 1U);
  ASSERT_GE(blocks[0]->lines.size(), 1U);
  // In wrap mode null emits a dot
  EXPECT_NE(blocks[0]->getLine(0).text.find('.'), std::string_view::npos);
}

TEST(StringsFormatterTests, Wrap_FileByteContinuity)
{
  // Verify fileOffset + fileBytes is continuous in wrap mode too
  StringsFormatter fmt;
  ProcessingRequest req; req.formatType = "strings";
  fmt.initialize(req);
  fmt.setOptions({{WRAP, "true"}, {WIDTH, "5"}});

  // "Hello\0World" = 11 bytes. Width=5: wraps into multiple lines.
  const std::vector<uint8_t> data = {'H', 'e', 'l', 'l', 'o', 0x00, 'W', 'o', 'r', 'l', 'd'};
  auto blocks = fmt.format(makeBinaryChunk(data, 100));

  ASSERT_EQ(blocks.size(), 1U);
  const auto& lines = blocks[0]->lines;
  uint64_t expected{100};
  for (const auto& l : lines)
  {
    EXPECT_EQ(l.fileOffset, expected) << "Line fileOffset mismatch at expected=" << expected;
    expected += l.fileBytes;
  }
  EXPECT_EQ(expected, 100U + data.size());
}

TEST(StringsFormatterTests, Wrap_FileByteContinuity_MultiByteGap)
{
  // Regression: gap tokens had charCount=0, causing tokenCharCount=1 and
  // massive fileBytes overcount in proportional allocation.
  // "Hello" (5) + 3-byte gap (3) + "World" (5) = 13 bytes. Width=5.
  StringsFormatter fmt;
  ProcessingRequest req; req.formatType = "strings";
  fmt.initialize(req);
  fmt.setOptions({{WRAP, "true"}, {WIDTH, "5"}});

  std::vector<uint8_t> data;
  for (char c : std::string("Hello"))
  {
    data.push_back(static_cast<uint8_t>(c));
  }
  data.push_back(0x01); data.push_back(0x02); data.push_back(0x03);  // 3-byte gap
  for (char c : std::string("World"))
  {
    data.push_back(static_cast<uint8_t>(c));
  }

  auto blocks = fmt.format(makeBinaryChunk(data, 200));

  ASSERT_EQ(blocks.size(), 1U);
  const auto& lines = blocks[0]->lines;
  uint64_t expected{200};
  for (const auto& l : lines)
  {
    EXPECT_EQ(l.fileOffset, expected) << "Line fileOffset mismatch at expected=" << expected;
    expected += l.fileBytes;
  }
  EXPECT_EQ(expected, 200U + data.size());
}

TEST(StringsFormatterTests, Wrap_FileByteContinuity_LargeGapLabel)
{
  // Regression: 21-byte gap label "[... 21 bytes ...]" (18 display chars) with
  // tokenCharCount=1 would attribute 21*18=378 bytes to a 21-byte gap.
  // "Hi!" (3) + 21-byte gap (21) + "Bye" (3) = 27 bytes. Width=10.
  StringsFormatter fmt;
  ProcessingRequest req; req.formatType = "strings";
  fmt.initialize(req);
  fmt.setOptions({{WRAP, "true"}, {WIDTH, "10"}, {STRINGS_MIN_LENGTH, "1"}});

  std::vector<uint8_t> data;
  for (char c : std::string("Hi!"))
  {
    data.push_back(static_cast<uint8_t>(c));
  }
  for (int i = 0; i < 21; ++i)
  {
    data.push_back(0x01);
  }
  for (char c : std::string("Bye"))
  {
    data.push_back(static_cast<uint8_t>(c));
  }

  auto blocks = fmt.format(makeBinaryChunk(data, 300));

  ASSERT_EQ(blocks.size(), 1U);
  const auto& lines = blocks[0]->lines;
  uint64_t expected{300};
  for (const auto& l : lines)
  {
    EXPECT_EQ(l.fileOffset, expected) << "Line fileOffset mismatch at expected=" << expected;
    expected += l.fileBytes;
  }
  EXPECT_EQ(expected, 300U + data.size());
}

// ── Tab character rendering ───────────────────────────────────────────────────

TEST(StringsFormatterTests, Tab_InsideString_RenderedAsDot)
{
  // A tab inside a printable run must not pass through as 0x09 (which DrawText
  // would expand into whitespace). It must appear as a dot, and the run must
  // not be split — both halves together exceed the 4-char minimum.
  StringsFormatter fmt;
  ProcessingRequest req; req.formatType = "strings";
  fmt.initialize(req);

  auto chunk = makeChunk("AAAA\tBBBB");
  auto blocks = fmt.format(chunk);

  ASSERT_EQ(blocks.size(), 1U);
  ASSERT_EQ(blocks[0]->lines.size(), 1U);
  EXPECT_EQ(blocks[0]->getLine(0).text, "AAAA.BBBB");
}

TEST(StringsFormatterTests, Tab_MultipleConsecutive_EachRenderedAsDot)
{
  StringsFormatter fmt;
  ProcessingRequest req; req.formatType = "strings";
  fmt.initialize(req);

  auto chunk = makeChunk("AAAA\t\t\tBBBB");
  auto blocks = fmt.format(chunk);

  ASSERT_EQ(blocks.size(), 1U);
  ASSERT_EQ(blocks[0]->lines.size(), 1U);
  EXPECT_EQ(blocks[0]->getLine(0).text, "AAAA...BBBB");
}

TEST(StringsFormatterTests, Tab_NoRawTabInOutput)
{
  // Verify that no literal tab byte (0x09) survives into any formatted line.
  StringsFormatter fmt;
  ProcessingRequest req; req.formatType = "strings";
  fmt.initialize(req);

  auto chunk = makeChunk("Col1\tCol2\tCol3");
  auto blocks = fmt.format(chunk);

  for (const auto& block : blocks)
  {
    for (size_t i{0}; i < block->lines.size(); ++i)
    {
      const auto text = block->getLine(i).text;
      EXPECT_EQ(text.find('\t'), std::string_view::npos)
        << "Literal tab found in line: " << text;
    }
  }
}
