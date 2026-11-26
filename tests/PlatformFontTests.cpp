#include <gtest/gtest.h>
#include "PlatformFont.h"

using namespace fview::style;

TEST(PlatformFontTests, ChainIsNeverEmpty)
{
  EXPECT_FALSE(defaultFontFamilyChain().empty());
}

TEST(PlatformFontTests, ChainStartsWithThePlatformPreferredFamily)
{
#ifdef _WIN32
  EXPECT_EQ(defaultFontFamilyChain().front(), "Consolas");
#else
  EXPECT_EQ(defaultFontFamilyChain().front(), "DejaVu Sans Mono");
#endif
}

TEST(PlatformFontTests, ChainEndsWithAGenericFallback)
{
#ifdef _WIN32
  EXPECT_EQ(defaultFontFamilyChain().back(), "Courier New");
#else
  EXPECT_EQ(defaultFontFamilyChain().back(), "monospace");
#endif
}
