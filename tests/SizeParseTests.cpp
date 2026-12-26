// The one size parser (common/SizeParse.h): both command lines and both Go To dialogs.

#include <gtest/gtest.h>

#include "SizeParse.h"

using namespace fview;

namespace
{
uint64_t bytes(std::string_view text, bool allowFromEnd = false)
{
  const auto size{parseSize(text, allowFromEnd)};
  return size ? size->bytes : UINT64_MAX;
}

bool refused(std::string_view text, bool allowFromEnd = false)
{
  return !parseSize(text, allowFromEnd).has_value();
}
}  // namespace

TEST(SizeParseTests, PlainNumbers_AreBytes)
{
  EXPECT_EQ(0U, bytes("0"));
  EXPECT_EQ(4096U, bytes("4096"));
  EXPECT_EQ(4096U, bytes("  4096 ")) << "space around it, as a dialog field may have";
}

// Any case, one letter or two; "Gb" is gigabytes.
TEST(SizeParseTests, Units_InAnyCase_OneLetterOrTwo)
{
  for (const char* text : {"1G", "1g", "1GB", "1Gb", "1gB", "1gb"})
  {
    EXPECT_EQ(1ULL << 30U, bytes(text)) << text;
  }
  EXPECT_EQ(4ULL << 10U, bytes("4K"));
  EXPECT_EQ(500ULL << 10U, bytes("500kb"));
  EXPECT_EQ(3ULL << 20U, bytes("3M"));
  EXPECT_EQ(2ULL << 40U, bytes("2TB"));
  EXPECT_EQ(100U, bytes("100B"));
  EXPECT_EQ(12ULL << 30U, bytes("12 GB")) << "the space the status bar writes";
}

// Fractions, as the status bar shows sizes, rounded down to a whole byte.
TEST(SizeParseTests, Fractions_RoundDown)
{
  EXPECT_EQ((1ULL << 20U) + (1ULL << 19U), bytes("1.5MB"));
  EXPECT_EQ(static_cast<uint64_t>(9.2 * (1ULL << 30U)), bytes("9.2G"));
  EXPECT_EQ(1U, bytes("1.9")) << "a fraction of a byte is no byte";
  EXPECT_TRUE(refused("9.")) << "a point needs digits after it";
}

TEST(SizeParseTests, Hex_WithoutFractionOrUnit)
{
  EXPECT_EQ(0x1F40U, bytes("0x1F40"));
  EXPECT_EQ(0x1F40U, bytes("0X1f40"));
  EXPECT_TRUE(refused("0x10MB")) << "ambiguous";
  EXPECT_TRUE(refused("0x"));
}

TEST(SizeParseTests, FromTheEnd_OnlyWhereAllowed)
{
  const auto size{parseSize("-4K", true)};
  ASSERT_TRUE(size.has_value());
  EXPECT_TRUE(size->fromEnd);
  EXPECT_EQ(4096U, size->bytes);
  EXPECT_TRUE(refused("-4K", false)) << "a limit cannot count from the end";

  EXPECT_EQ(10000U - 4096U, resolveOffset(*size, 10000));
  EXPECT_EQ(0U, resolveOffset(*size, 100)) << "more than the file: its start";
  EXPECT_EQ(4096U, resolveOffset(ParsedSize{4096, false}, 100)) << "from the top: as written";
}

TEST(SizeParseTests, Nonsense_IsRefused)
{
  for (const char* text : {"", "G", "abc", "1X", "1.5.5", "--1", "1 G B", "99999999999999999999"})
  {
    EXPECT_TRUE(refused(text, true)) << text;
  }
  EXPECT_TRUE(refused("16777216T")) << "past 2^64";
}
