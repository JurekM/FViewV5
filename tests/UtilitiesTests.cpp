#include <gtest/gtest.h>
#include "Utilities.h"
#include <cwctype>

// ============================================================================
// utf8Length
// ============================================================================

namespace
{
std::vector<uint8_t> bytes(std::initializer_list<uint8_t> init)
{
  return std::vector<uint8_t>(init);
}
}  // namespace

TEST(Utf8LengthTests, EmptyVector_ReturnsZero)
{
  EXPECT_EQ(fview::utf8Length({}, 0), 0U);
}

TEST(Utf8LengthTests, PosAtEnd_ReturnsZero)
{
  auto data{bytes({0x41})};
  EXPECT_EQ(fview::utf8Length(data, 1), 0U);  // pos == size
}

TEST(Utf8LengthTests, PosBeyondEnd_ReturnsZero)
{
  auto data{bytes({0x41})};
  EXPECT_EQ(fview::utf8Length(data, 99), 0U);
}

TEST(Utf8LengthTests, AsciiLetter_ReturnsOne)
{
  auto data{bytes({0x41})};   // 'A'
  EXPECT_EQ(fview::utf8Length(data, 0), 1U);
}

TEST(Utf8LengthTests, AsciiNul_ReturnsOne)
{
  auto data{bytes({0x00})};
  EXPECT_EQ(fview::utf8Length(data, 0), 1U);
}

TEST(Utf8LengthTests, ContinuationByte_ReturnsOne)
{
  auto data{bytes({0x80})};
  EXPECT_EQ(fview::utf8Length(data, 0), 1U);
}

TEST(Utf8LengthTests, ContinuationByteHigh_ReturnsOne)
{
  auto data{bytes({0xBF})};
  EXPECT_EQ(fview::utf8Length(data, 0), 1U);
}

// Invalid overlong leads — excluded by RFC 3629
TEST(Utf8LengthTests, OverlongLead_0xC0_ReturnsOne)
{
  auto data{bytes({0xC0, 0x80})};
  EXPECT_EQ(fview::utf8Length(data, 0), 1U);
}

TEST(Utf8LengthTests, OverlongLead_0xC1_ReturnsOne)
{
  auto data{bytes({0xC1, 0x80})};
  EXPECT_EQ(fview::utf8Length(data, 0), 1U);
}

// Valid 2-byte leads: 0xC2–0xDF
TEST(Utf8LengthTests, Valid2ByteLead_0xC2_ReturnsTwo)
{
  auto data{bytes({0xC2, 0xA0})};   // U+00A0 NO-BREAK SPACE
  EXPECT_EQ(fview::utf8Length(data, 0), 2U);
}

TEST(Utf8LengthTests, Valid2ByteLead_0xDF_ReturnsTwo)
{
  auto data{bytes({0xDF, 0xBF})};   // U+07FF
  EXPECT_EQ(fview::utf8Length(data, 0), 2U);
}

// Valid 3-byte leads: 0xE0–0xEF
TEST(Utf8LengthTests, Valid3ByteLead_0xE0_ReturnsThree)
{
  auto data{bytes({0xE0, 0xA0, 0x80})};   // U+0800
  EXPECT_EQ(fview::utf8Length(data, 0), 3U);
}

TEST(Utf8LengthTests, Valid3ByteLead_0xEF_ReturnsThree)
{
  auto data{bytes({0xEF, 0xBF, 0xBF})};   // U+FFFF
  EXPECT_EQ(fview::utf8Length(data, 0), 3U);
}

// Valid 4-byte leads: 0xF0–0xF4
TEST(Utf8LengthTests, Valid4ByteLead_0xF0_ReturnsFour)
{
  auto data{bytes({0xF0, 0x90, 0x80, 0x80})};   // U+10000
  EXPECT_EQ(fview::utf8Length(data, 0), 4U);
}

TEST(Utf8LengthTests, Valid4ByteLead_0xF4_ReturnsFour)
{
  auto data{bytes({0xF4, 0x8F, 0xBF, 0xBF})};   // U+10FFFF
  EXPECT_EQ(fview::utf8Length(data, 0), 4U);
}

// Invalid out-of-range 4-byte leads — excluded by RFC 3629
TEST(Utf8LengthTests, InvalidLead_0xF5_ReturnsOne)
{
  auto data{bytes({0xF5, 0x80, 0x80, 0x80})};
  EXPECT_EQ(fview::utf8Length(data, 0), 1U);
}

TEST(Utf8LengthTests, InvalidLead_0xF7_ReturnsOne)
{
  auto data{bytes({0xF7, 0x80, 0x80, 0x80})};
  EXPECT_EQ(fview::utf8Length(data, 0), 1U);
}

TEST(Utf8LengthTests, InvalidLead_0xFF_ReturnsOne)
{
  auto data{bytes({0xFF})};
  EXPECT_EQ(fview::utf8Length(data, 0), 1U);
}

// Truncation: not enough bytes remain for the sequence
TEST(Utf8LengthTests, Truncated2ByteLead_OnlyOneByte_ReturnsOne)
{
  auto data{bytes({0xC3})};   // é lead, no continuation
  EXPECT_EQ(fview::utf8Length(data, 0), 1U);
}

TEST(Utf8LengthTests, Truncated3ByteLead_OnlyOneByte_ReturnsOne)
{
  auto data{bytes({0xE2})};
  EXPECT_EQ(fview::utf8Length(data, 0), 1U);
}

TEST(Utf8LengthTests, Truncated3ByteLead_OnlyTwoBytes_ReturnsOne)
{
  auto data{bytes({0xE2, 0x82})};   // € first two bytes only
  EXPECT_EQ(fview::utf8Length(data, 0), 1U);
}

TEST(Utf8LengthTests, Truncated4ByteLead_OnlyThreeBytes_ReturnsOne)
{
  auto data{bytes({0xF0, 0x9F, 0x98})};   // 😀 missing last byte
  EXPECT_EQ(fview::utf8Length(data, 0), 1U);
}

// Non-zero pos
TEST(Utf8LengthTests, NonZeroPos_ReadsCorrectLead)
{
  auto data{bytes({0x41, 0xC3, 0xA9})};   // 'A', é
  EXPECT_EQ(fview::utf8Length(data, 0), 1U);  // 'A'
  EXPECT_EQ(fview::utf8Length(data, 1), 2U);  // é lead at pos 1
}

TEST(Utf8LengthTests, NonZeroPos_TruncatedAtChunkEnd)
{
  // 3-byte lead at pos 1, only 1 byte remaining after it
  auto data{bytes({0x41, 0xE2, 0x82})};   // 'A', first two bytes of €
  EXPECT_EQ(fview::utf8Length(data, 1), 1U);
}

// ============================================================================
// isUtf8Continuation
// ============================================================================

TEST(IsUtf8ContinuationTests, LowBoundary_0x80_ReturnsTrue)
{
  EXPECT_TRUE(fview::isUtf8Continuation(0x80));
}

TEST(IsUtf8ContinuationTests, HighBoundary_0xBF_ReturnsTrue)
{
  EXPECT_TRUE(fview::isUtf8Continuation(0xBF));
}

TEST(IsUtf8ContinuationTests, MiddleValue_0xA0_ReturnsTrue)
{
  EXPECT_TRUE(fview::isUtf8Continuation(0xA0));
}

TEST(IsUtf8ContinuationTests, AsciiLetter_ReturnsFalse)
{
  EXPECT_FALSE(fview::isUtf8Continuation(0x41));  // 'A'
}

TEST(IsUtf8ContinuationTests, AsciiNul_ReturnsFalse)
{
  EXPECT_FALSE(fview::isUtf8Continuation(0x00));
}

TEST(IsUtf8ContinuationTests, JustBelow_0x7F_ReturnsFalse)
{
  EXPECT_FALSE(fview::isUtf8Continuation(0x7F));
}

TEST(IsUtf8ContinuationTests, JustAbove_0xC0_ReturnsFalse)
{
  EXPECT_FALSE(fview::isUtf8Continuation(0xC0));  // 2-byte lead, not continuation
}

TEST(IsUtf8ContinuationTests, LeadByte2_ReturnsFalse)
{
  EXPECT_FALSE(fview::isUtf8Continuation(0xC3));
}

TEST(IsUtf8ContinuationTests, LeadByte3_ReturnsFalse)
{
  EXPECT_FALSE(fview::isUtf8Continuation(0xE2));
}

TEST(IsUtf8ContinuationTests, LeadByte4_ReturnsFalse)
{
  EXPECT_FALSE(fview::isUtf8Continuation(0xF0));
}

TEST(IsUtf8ContinuationTests, HighByte_0xFF_ReturnsFalse)
{
  EXPECT_FALSE(fview::isUtf8Continuation(0xFF));
}

// ============================================================================
// utf8ToWcharCount — direct tests
//
// Counts UTF-16 code units represented by the first byteCount bytes of a UTF-8
// string. Moved here from common/SearchEngine.cpp (previously anonymous-namespace,
// invisible outside that file) so guiwin32/ContentWindow.cpp can reuse the same,
// already-bounds-safe conversion instead of an unsafe inline MultiByteToWideChar
// call that read past the end of its buffer when byteCount exceeded the string's
// actual length (e.g. after a wrap reflow shrinks the line a stale match offset
// was captured against).
// ============================================================================

TEST(Utf8ToWcharCountTests, EmptyString_ReturnsZero)
{
  EXPECT_EQ(fview::utf8ToWcharCount("", 0), 0U);
}

TEST(Utf8ToWcharCountTests, ByteCountZero_ReturnsZero)
{
  EXPECT_EQ(fview::utf8ToWcharCount("hello", 0), 0U);
}

TEST(Utf8ToWcharCountTests, AsciiOnly_OneCodeUnitPerByte)
{
  EXPECT_EQ(fview::utf8ToWcharCount("hello", 5), 5U);
}

TEST(Utf8ToWcharCountTests, AsciiOnly_PartialCount)
{
  EXPECT_EQ(fview::utf8ToWcharCount("hello", 3), 3U);
}

TEST(Utf8ToWcharCountTests, TwoByteSequence_CountsAsOneCodeUnit)
{
  // U+00E9 'é' encoded as 2 UTF-8 bytes -> 1 UTF-16 code unit
  EXPECT_EQ(fview::utf8ToWcharCount("\xC3\xA9", 2), 1U);
}

TEST(Utf8ToWcharCountTests, ThreeByteSequence_CountsAsOneCodeUnit)
{
  // U+4E2D '中' encoded as 3 UTF-8 bytes -> 1 UTF-16 code unit
  EXPECT_EQ(fview::utf8ToWcharCount("\xE4\xB8\xAD", 3), 1U);
}

TEST(Utf8ToWcharCountTests, FourByteSequence_CountsAsSurrogatePair)
{
  // U+1F600 (emoji) encoded as 4 UTF-8 bytes -> 2 UTF-16 code units (surrogate pair)
  EXPECT_EQ(fview::utf8ToWcharCount("\xF0\x9F\x98\x80", 4), 2U);
}

TEST(Utf8ToWcharCountTests, MixedAsciiAndMultibyte)
{
  // "a" (1 byte) + "é" (2 bytes) + "b" (1 byte) = 4 bytes, 3 code units
  EXPECT_EQ(fview::utf8ToWcharCount("a\xC3\xA9""b", 4), 3U);
}

// The actual safety property this function exists to guarantee: byteCount may
// exceed the string's real length (e.g. a match offset captured before a wrap
// reflow, now stale against the reflowed line's shorter text) and must clamp
// rather than read out of bounds.
TEST(Utf8ToWcharCountTests, ByteCountExceedsStringLength_ClampsInsteadOfReadingPastEnd)
{
  EXPECT_EQ(fview::utf8ToWcharCount("hi", 1000), 2U);
}

TEST(Utf8ToWcharCountTests, ByteCountExceedsStringLength_EmptyString)
{
  EXPECT_EQ(fview::utf8ToWcharCount("", 1000), 0U);
}

TEST(Utf8ToWcharCountTests, ByteCountExceedsStringLength_MultibyteContent)
{
  // "é" is 2 bytes; requesting way more than that must still just count the 1
  // code unit actually present, not read past the buffer.
  EXPECT_EQ(fview::utf8ToWcharCount("\xC3\xA9", 1000), 1U);
}

// ============================================================================
// isUnicodeAlnum — direct tests
// ============================================================================

TEST(IsUnicodeAlnumTests, AsciiLetter_ReturnsTrue)
{
  EXPECT_TRUE(fview::isUnicodeAlnum(U'a'));
}

TEST(IsUnicodeAlnumTests, AsciiDigit_ReturnsTrue)
{
  EXPECT_TRUE(fview::isUnicodeAlnum(U'9'));
}

TEST(IsUnicodeAlnumTests, AsciiPunctuation_ReturnsFalse)
{
  EXPECT_FALSE(fview::isUnicodeAlnum(U'.'));
}

TEST(IsUnicodeAlnumTests, AsciiUnderscore_ReturnsFalse)
{
  EXPECT_FALSE(fview::isUnicodeAlnum(U'_'));
}

TEST(IsUnicodeAlnumTests, BmpUnicodeLetter_ReturnsTrue)
{
  EXPECT_TRUE(fview::isUnicodeAlnum(U'\u00E9'));  // é
}

TEST(IsUnicodeAlnumTests, SupplementaryPlane_ReturnsFalse)
{
  EXPECT_FALSE(fview::isUnicodeAlnum(U'\U0001F600'));  // 😀, always false above U+FFFF
}

// ============================================================================
// wordAt — wide character tests (BMP) using fview::utf16WordChar
// ============================================================================

TEST(WordAtTests, MiddleOfWord_ReturnsFullWord)
{
  const std::wstring_view text{L"hello world"};
  auto [start, end]{fview::wordAt(text, 2, fview::utf16WordChar)};  // 'l' in "hello"
  EXPECT_EQ(start, 0U);
  EXPECT_EQ(end,   5U);
}

TEST(WordAtTests, FirstCharOfWord_ReturnsFullWord)
{
  const std::wstring_view text{L"hello world"};
  auto [start, end]{fview::wordAt(text, 0, fview::utf16WordChar)};
  EXPECT_EQ(start, 0U);
  EXPECT_EQ(end,   5U);
}

TEST(WordAtTests, LastCharOfWord_ReturnsFullWord)
{
  const std::wstring_view text{L"hello world"};
  auto [start, end]{fview::wordAt(text, 4, fview::utf16WordChar)};  // 'o' in "hello"
  EXPECT_EQ(start, 0U);
  EXPECT_EQ(end,   5U);
}

TEST(WordAtTests, WordAtEnd_ReturnsFullWord)
{
  const std::wstring_view text{L"foo bar"};
  auto [start, end]{fview::wordAt(text, 5, fview::utf16WordChar)};  // 'a' in "bar"
  EXPECT_EQ(start, 4U);
  EXPECT_EQ(end,   7U);
}

TEST(WordAtTests, ClickOnDelimiter_ReturnsSingleCharSpan)
{
  const std::wstring_view text{L"hello world"};
  auto [start, end]{fview::wordAt(text, 5, fview::utf16WordChar)};  // space
  EXPECT_EQ(start, 5U);
  EXPECT_EQ(end,   6U);
}

TEST(WordAtTests, ClickOnNonWordPunctuation_ReturnsSingleCharSpan)
{
  const std::wstring_view text{L"a.b"};
  auto [start, end]{fview::wordAt(text, 1, fview::utf16WordChar)};  // '.'
  EXPECT_EQ(start, 1U);
  EXPECT_EQ(end,   2U);
}

TEST(WordAtTests, WordWithUnderscore_TreatedAsWordChar)
{
  const std::wstring_view text{L"my_var = 5"};
  auto [start, end]{fview::wordAt(text, 3, fview::utf16WordChar)};  // '_'
  EXPECT_EQ(start, 0U);
  EXPECT_EQ(end,   6U);
}

TEST(WordAtTests, SingleWordNoDelimiters_ReturnsWholeString)
{
  const std::wstring_view text{L"hello"};
  auto [start, end]{fview::wordAt(text, 2, fview::utf16WordChar)};
  EXPECT_EQ(start, 0U);
  EXPECT_EQ(end,   5U);
}

TEST(WordAtTests, SingleCharWord_ReturnsCorrectSpan)
{
  const std::wstring_view text{L"a b c"};
  auto [start, end]{fview::wordAt(text, 2, fview::utf16WordChar)};  // 'b'
  EXPECT_EQ(start, 2U);
  EXPECT_EQ(end,   3U);
}

TEST(WordAtTests, EmptyString_ReturnsZeroZero)
{
  const std::wstring_view text{L""};
  auto [start, end]{fview::wordAt(text, 0, fview::utf16WordChar)};
  EXPECT_EQ(start, 0U);
  EXPECT_EQ(end,   0U);
}

TEST(WordAtTests, CharIndexOutOfRange_ReturnsIndexIndex)
{
  const std::wstring_view text{L"hello"};
  auto [start, end]{fview::wordAt(text, 10, fview::utf16WordChar)};
  EXPECT_EQ(start, 10U);
  EXPECT_EQ(end,   10U);
}

TEST(WordAtTests, ReversedAnchorAtStringBoundary_ReturnsFullWord)
{
  const std::wstring_view text{L"foo"};
  auto [start, end]{fview::wordAt(text, 0, fview::utf16WordChar)};
  EXPECT_EQ(start, 0U);
  EXPECT_EQ(end,   3U);
}

TEST(WordAtTests, LastCharIndexInString_IsWordChar_ReturnsFullWord)
{
  const std::wstring_view text{L"abc"};
  auto [start, end]{fview::wordAt(text, 2, fview::utf16WordChar)};  // 'c', index == length-1
  EXPECT_EQ(start, 0U);
  EXPECT_EQ(end,   3U);
}

// ============================================================================
// wordAt — custom predicate (digits only)
// ============================================================================

TEST(WordAtTests, CustomPredicate_DigitsOnly_SelectsNumberToken)
{
  const std::wstring_view text{L"abc 123 def"};
  auto digitInfo{[](std::wstring_view text, size_t pos) -> std::pair<bool, size_t>
  {
    return {::iswdigit(text[pos]) != 0, 1U};
  }};
  auto [start, end]{fview::wordAt(text, 5, digitInfo)};  // '2' in "123"
  EXPECT_EQ(start, 4U);
  EXPECT_EQ(end,   7U);
}

TEST(WordAtTests, CustomPredicate_ClickOnNonDigit_ReturnsSingleChar)
{
  const std::wstring_view text{L"abc 123 def"};
  auto digitInfo{[](std::wstring_view text, size_t pos) -> std::pair<bool, size_t>
  {
    return {::iswdigit(text[pos]) != 0, 1U};
  }};
  auto [start, end]{fview::wordAt(text, 3, digitInfo)};  // space
  EXPECT_EQ(start, 3U);
  EXPECT_EQ(end,   4U);
}

// ============================================================================
// wordAt — narrow character tests (ASCII)
// ============================================================================

TEST(WordAtTests, NarrowChar_MiddleOfWord_ReturnsFullWord)
{
  const std::string_view text{"hello world"};
  auto [start, end]{fview::wordAt(text, 2, fview::asciiWordChar)};
  EXPECT_EQ(start, 0U);
  EXPECT_EQ(end,   5U);
}

TEST(WordAtTests, NarrowChar_Delimiter_ReturnsSingleCharSpan)
{
  const std::string_view text{"hello world"};
  auto [start, end]{fview::wordAt(text, 5, fview::asciiWordChar)};  // space
  EXPECT_EQ(start, 5U);
  EXPECT_EQ(end,   6U);
}

TEST(WordAtTests, NarrowChar_EmptyString_ReturnsZeroZero)
{
  const std::string_view text{""};
  auto [start, end]{fview::wordAt(text, 0, fview::asciiWordChar)};
  EXPECT_EQ(start, 0U);
  EXPECT_EQ(end,   0U);
}

// ============================================================================
// wordAt — UTF-8 multi-byte tests
// ============================================================================
//
// "café" in UTF-8: c(0x63) a(0x61) f(0x66) é(0xC3 0xA9) — 5 code units, 4 chars
// displayed indices:        0      1      2     3
//
// "hi café" in UTF-8: h i ' ' c a f é  — code units 0..7, displayed 0..6

TEST(WordAtTests, Utf8_AsciiStartOfNonAsciiWord)
{
  // charIndex=0 → 'c'; whole word "café" spans CU [0,5)
  const std::string_view text{"caf\xC3\xA9"};
  auto [start, end]{fview::wordAt(text, 0, fview::utf8WordChar)};
  EXPECT_EQ(start, 0U);
  EXPECT_EQ(end,   5U);
}

TEST(WordAtTests, Utf8_MiddleAsciiInNonAsciiWord)
{
  // charIndex=2 → 'f'; whole word "café" spans CU [0,5)
  const std::string_view text{"caf\xC3\xA9"};
  auto [start, end]{fview::wordAt(text, 2, fview::utf8WordChar)};
  EXPECT_EQ(start, 0U);
  EXPECT_EQ(end,   5U);
}

TEST(WordAtTests, Utf8_OnMultibyteCharInWord)
{
  // charIndex=3 → 'é' (displayed char 3, lead byte at CU 3); word spans CU [0,5)
  const std::string_view text{"caf\xC3\xA9"};
  auto [start, end]{fview::wordAt(text, 3, fview::utf8WordChar)};
  EXPECT_EQ(start, 0U);
  EXPECT_EQ(end,   5U);
}

TEST(WordAtTests, Utf8_SingleMultibyteChar_EntireSpan)
{
  // Just "é" — 2 code units; charIndex=0, delimiter-like single-char, but é is a word char
  const std::string_view text{"\xC3\xA9"};
  auto [start, end]{fview::wordAt(text, 0, fview::utf8WordChar)};
  EXPECT_EQ(start, 0U);
  EXPECT_EQ(end,   2U);
}

TEST(WordAtTests, Utf8_FirstWordInSentenceBeforeMultibyte)
{
  // "hi café"; charIndex=0 → 'h'; word "hi" spans CU [0,2)
  const std::string_view text{"hi caf\xC3\xA9"};
  auto [start, end]{fview::wordAt(text, 0, fview::utf8WordChar)};
  EXPECT_EQ(start, 0U);
  EXPECT_EQ(end,   2U);
}

TEST(WordAtTests, Utf8_SpaceDelimiterBeforeMultibyteWord)
{
  // "hi café"; charIndex=2 → ' '; single-char span CU [2,3)
  const std::string_view text{"hi caf\xC3\xA9"};
  auto [start, end]{fview::wordAt(text, 2, fview::utf8WordChar)};
  EXPECT_EQ(start, 2U);
  EXPECT_EQ(end,   3U);
}

TEST(WordAtTests, Utf8_StartOfWordContainingMultibyte)
{
  // "hi café"; charIndex=3 → 'c'; word "café" spans CU [3,8)
  const std::string_view text{"hi caf\xC3\xA9"};
  auto [start, end]{fview::wordAt(text, 3, fview::utf8WordChar)};
  EXPECT_EQ(start, 3U);
  EXPECT_EQ(end,   8U);
}

TEST(WordAtTests, Utf8_MultibyteCharDisplayedInWord)
{
  // "hi café"; charIndex=6 → 'é' (displayed char 6, lead byte at CU 6); word spans CU [3,8)
  const std::string_view text{"hi caf\xC3\xA9"};
  auto [start, end]{fview::wordAt(text, 6, fview::utf8WordChar)};
  EXPECT_EQ(start, 3U);
  EXPECT_EQ(end,   8U);
}

TEST(WordAtTests, Utf8_MultibyteWordStart)
{
  // "über" = 0xC3 0xBC b e r; charIndex=0 → 'ü'; whole word spans CU [0,5)
  const std::string_view text{"\xC3\xBC"
                              "ber"};
  auto [start, end]{fview::wordAt(text, 0, fview::utf8WordChar)};
  EXPECT_EQ(start, 0U);
  EXPECT_EQ(end,   5U);
}

TEST(WordAtTests, Utf8_AsciiCharAfterMultibyteStart)
{
  // "über"; charIndex=2 → 'e' (displayed char 2, CU 3); whole word spans CU [0,5)
  const std::string_view text{"\xC3\xBC"
                              "ber"};
  auto [start, end]{fview::wordAt(text, 2, fview::utf8WordChar)};
  EXPECT_EQ(start, 0U);
  EXPECT_EQ(end,   5U);
}

// ============================================================================
// wordAt — UTF-8 3-byte and 4-byte sequence tests
// ============================================================================
//
// ⚡ (U+26A1, Lightning Bolt) in UTF-8: 0xE2 0x9A 0xA1 — 3 code units, non-word
// 😀 (U+1F600, Grinning Face) in UTF-8: 0xF0 0x9F 0x98 0x80 — 4 code units, non-word
//
// "foo⚡bar" in UTF-8: f(0) o(1) o(2) ⚡(3,4,5) b(6) a(7) r(8)
//                      displayed: f(0) o(1) o(2) ⚡(3) b(4) a(5) r(6)
//
// "foo😀bar" in UTF-8: f(0) o(1) o(2) 😀(3,4,5,6) b(7) a(8) r(9)
//                      displayed: f(0) o(1) o(2) 😀(3) b(4) a(5) r(6)

TEST(WordAtTests, Utf8_Solo3ByteChar_IsDelimiter)
{
  // Just ⚡; charIndex=0, non-word, span CU [0,3)
  const std::string_view text{"\xE2\x9A\xA1"};
  auto [start, end]{fview::wordAt(text, 0, fview::utf8WordChar)};
  EXPECT_EQ(start, 0U);
  EXPECT_EQ(end,   3U);
}

TEST(WordAtTests, Utf8_3ByteChar_IsDelimiterInSentence)
{
  // charIndex=3 → ⚡; non-word, single code-point span CU [3,6)
  const std::string_view text{"foo\xE2\x9A\xA1"
                              "bar"};
  auto [start, end]{fview::wordAt(text, 3, fview::utf8WordChar)};
  EXPECT_EQ(start, 3U);
  EXPECT_EQ(end,   6U);
}

TEST(WordAtTests, Utf8_WordAfter3ByteDelimiter)
{
  // charIndex=4 → 'b' (displayed char 4, CU 6); word "bar" spans CU [6,9)
  const std::string_view text{"foo\xE2\x9A\xA1"
                              "bar"};
  auto [start, end]{fview::wordAt(text, 4, fview::utf8WordChar)};
  EXPECT_EQ(start, 6U);
  EXPECT_EQ(end,   9U);
}

TEST(WordAtTests, Utf8_Solo4ByteChar_IsDelimiter)
{
  // Just 😀; charIndex=0, non-word, span CU [0,4)
  const std::string_view text{"\xF0\x9F\x98\x80"};
  auto [start, end]{fview::wordAt(text, 0, fview::utf8WordChar)};
  EXPECT_EQ(start, 0U);
  EXPECT_EQ(end,   4U);
}

TEST(WordAtTests, Utf8_4ByteChar_IsDelimiterInSentence)
{
  // charIndex=3 → 😀; non-word, single code-point span CU [3,7)
  const std::string_view text{"foo\xF0\x9F\x98\x80"
                              "bar"};
  auto [start, end]{fview::wordAt(text, 3, fview::utf8WordChar)};
  EXPECT_EQ(start, 3U);
  EXPECT_EQ(end,   7U);
}

TEST(WordAtTests, Utf8_WordAfter4ByteDelimiter)
{
  // charIndex=4 → 'b' (displayed char 4, CU 7); word "bar" spans CU [7,10)
  const std::string_view text{"foo\xF0\x9F\x98\x80"
                              "bar"};
  auto [start, end]{fview::wordAt(text, 4, fview::utf8WordChar)};
  EXPECT_EQ(start, 7U);
  EXPECT_EQ(end,   10U);
}

// ============================================================================
// wordAt — UTF-16 surrogate pair tests
// ============================================================================
//
// U+1F600 (😀) encoded as surrogate pair: high=0xD83D  low=0xDE00
//
// L"a\xD83D\xDE00" L"b": CU layout = a(0) \xD83D(1) \xDE00(2) b(3)
//                    displayed  = a(0)   😀(1)             b(2)
//
// L"hello\xD83D\xDE00world": CU 0..4=hello, 5..6=😀, 7..11=world
//                             displayed 0..4=hello, 5=😀, 6..10=world

TEST(WordAtTests, Utf16_AsciiWordBeforeSurrogate)
{
  // charIndex=0 → 'a'; word "a" spans CU [0,1)
  const std::wstring_view text{L"a\xD83D\xDE00"
                               L"b"};
  auto [start, end]{fview::wordAt(text, 0, fview::utf16WordChar)};
  EXPECT_EQ(start, 0U);
  EXPECT_EQ(end,   1U);
}

TEST(WordAtTests, Utf16_SurrogatePairIsDelimiter)
{
  // charIndex=1 → 😀; non-word, single code-point span CU [1,3)
  const std::wstring_view text{L"a\xD83D\xDE00"
                               L"b"};
  auto [start, end]{fview::wordAt(text, 1, fview::utf16WordChar)};
  EXPECT_EQ(start, 1U);
  EXPECT_EQ(end,   3U);
}

TEST(WordAtTests, Utf16_AsciiWordAfterSurrogate)
{
  // charIndex=2 → 'b' (displayed char 2, CU 3); word "b" spans CU [3,4)
  const std::wstring_view text{L"a\xD83D\xDE00"
                               L"b"};
  auto [start, end]{fview::wordAt(text, 2, fview::utf16WordChar)};
  EXPECT_EQ(start, 3U);
  EXPECT_EQ(end,   4U);
}

TEST(WordAtTests, Utf16_WordBeforeSurrogateInSentence)
{
  // charIndex=2 → 'l' in "hello"; word spans CU [0,5)
  const std::wstring_view text{L"hello\xD83D\xDE00world"};
  auto [start, end]{fview::wordAt(text, 2, fview::utf16WordChar)};
  EXPECT_EQ(start, 0U);
  EXPECT_EQ(end,   5U);
}

TEST(WordAtTests, Utf16_SurrogateInSentence_IsDelimiter)
{
  // charIndex=5 → 😀 (displayed char 5, CU 5); non-word span CU [5,7)
  const std::wstring_view text{L"hello\xD83D\xDE00world"};
  auto [start, end]{fview::wordAt(text, 5, fview::utf16WordChar)};
  EXPECT_EQ(start, 5U);
  EXPECT_EQ(end,   7U);
}

TEST(WordAtTests, Utf16_WordAfterSurrogateInSentence)
{
  // charIndex=6 → 'w' (displayed char 6, CU 7); word "world" spans CU [7,12)
  const std::wstring_view text{L"hello\xD83D\xDE00world"};
  auto [start, end]{fview::wordAt(text, 6, fview::utf16WordChar)};
  EXPECT_EQ(start, 7U);
  EXPECT_EQ(end,   12U);
}

TEST(WordAtTests, Utf16_SoloSurrogatePair_IsDelimiter)
{
  // Just the emoji; charIndex=0, non-word, span CU [0,2)
  const std::wstring_view text{L"\xD83D\xDE00"};
  auto [start, end]{fview::wordAt(text, 0, fview::utf16WordChar)};
  EXPECT_EQ(start, 0U);
  EXPECT_EQ(end,   2U);
}

// ============================================================================
// parseHexColor Tests (the shared "#RRGGBB" parser)
// ============================================================================

TEST(ParseHexColorTests, ValidColor_ParsesComponents)
{
  const auto rgb{fview::parseHexColor("#1A2b3C")};
  ASSERT_TRUE(rgb.has_value());
  EXPECT_EQ(rgb->red, 0x1A);
  EXPECT_EQ(rgb->green, 0x2B);
  EXPECT_EQ(rgb->blue, 0x3C);
}

TEST(ParseHexColorTests, BlackAndWhite_Parse)
{
  const auto black{fview::parseHexColor("#000000")};
  ASSERT_TRUE(black.has_value());
  EXPECT_EQ(black->red, 0);
  EXPECT_EQ(black->green, 0);
  EXPECT_EQ(black->blue, 0);

  const auto white{fview::parseHexColor("#FFFFFF")};
  ASSERT_TRUE(white.has_value());
  EXPECT_EQ(white->red, 255);
  EXPECT_EQ(white->green, 255);
  EXPECT_EQ(white->blue, 255);
}

TEST(ParseHexColorTests, InvalidInput_ReturnsNullopt)
{
  EXPECT_FALSE(fview::parseHexColor("").has_value());
  EXPECT_FALSE(fview::parseHexColor("#12345").has_value());     // too short
  EXPECT_FALSE(fview::parseHexColor("#1234567").has_value());   // too long
  EXPECT_FALSE(fview::parseHexColor("123456#").has_value());    // no leading '#'
  EXPECT_FALSE(fview::parseHexColor("#12G456").has_value());    // non-hex digit
  EXPECT_FALSE(fview::parseHexColor("#12 456").has_value());    // embedded space
}

// ============================================================================
// formatBytes
// ============================================================================

TEST(FormatBytesTests, BelowOneKilobyte_IsWholeBytes)
{
  EXPECT_EQ(fview::formatBytes(0), "0 B");
  EXPECT_EQ(fview::formatBytes(1023), "1023 B");
}

TEST(FormatBytesTests, Kilobytes_OneDecimal)
{
  EXPECT_EQ(fview::formatBytes(1024), "1.0 KB");
  EXPECT_EQ(fview::formatBytes(1536), "1.5 KB");
}

TEST(FormatBytesTests, Megabytes_OneDecimal)
{
  EXPECT_EQ(fview::formatBytes(1024ULL * 1024), "1.0 MB");
  EXPECT_EQ(fview::formatBytes(5ULL * 1024 * 1024 + 300ULL * 1024), "5.3 MB");
}

TEST(FormatBytesTests, Gigabytes_OneDecimal)
{
  EXPECT_EQ(fview::formatBytes(1024ULL * 1024 * 1024), "1.0 GB");
  // A 1.3 GB test file (12,000,000 lines).
  EXPECT_EQ(fview::formatBytes(1395888890ULL), "1.3 GB");
  EXPECT_EQ(fview::formatBytes(13ULL * 1024 * 1024 * 1024 + 512ULL * 1024 * 1024), "13.5 GB");
}

// Counts read with commas between thousands on every platform and in every locale ("101011 found" is hard to read).
TEST(FormatCountTests, CommasBetweenThousands)
{
  EXPECT_EQ("0", fview::formatCount(0));
  EXPECT_EQ("999", fview::formatCount(999));
  EXPECT_EQ("1,000", fview::formatCount(1000));
  EXPECT_EQ("101,100", fview::formatCount(101100));
  EXPECT_EQ("1,234,567", fview::formatCount(1234567));
  EXPECT_EQ("18,446,744,073,709,551,615", fview::formatCount(UINT64_MAX));
}
