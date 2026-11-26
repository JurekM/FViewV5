#include <gtest/gtest.h>

#include "PrintHeaderText.h"
#include "Settings.h"

using namespace fview;

namespace
{
PlaceholderValues sampleValues()
{
  PlaceholderValues v{};
  v.filePath   = "/home/jm/docs/report.txt";
  v.fileName   = "report.txt";
  v.directory  = "/home/jm/docs";
  v.date       = "2026-08-15";
  v.time       = "14:30";
  v.page       = 42;
  v.totalPages = 128;
  return v;
}
}  // namespace

TEST(PrintHeaderTextTests, AllSevenPlaceholdersExpand)
{
  const std::string text{"{filepath}|{filename}|{directory}|{date}|{time}|{page}|{pages}"};

  EXPECT_EQ("/home/jm/docs/report.txt|report.txt|/home/jm/docs|2026-08-15|14:30|42|128",
            expandPlaceholders(text, sampleValues()));
}

TEST(PrintHeaderTextTests, UnknownTotal_ExpandsToQuestionMark)
{
  PlaceholderValues v{sampleValues()};
  v.totalPages = 0;

  EXPECT_EQ("Page 42 of ?", expandPlaceholders("Page {page} of {pages}", v));
}

TEST(PrintHeaderTextTests, UnknownPlaceholder_IsLeftAlone)
{
  EXPECT_EQ("{nonsense} and report.txt",
            expandPlaceholders("{nonsense} and {filename}", sampleValues()));
}

TEST(PrintHeaderTextTests, RepeatedPlaceholder_ExpandsEveryOccurrence)
{
  EXPECT_EQ("42/42", expandPlaceholders("{page}/{page}", sampleValues()));
}

TEST(PrintHeaderTextTests, EmptyTemplate_StaysEmpty)
{
  EXPECT_EQ("", expandPlaceholders("", sampleValues()));
}

TEST(PrintHeaderTextTests, NoMarkers_AllTextIsLeftAligned)
{
  const HeaderSections s{splitSections("just a header")};

  EXPECT_EQ("just a header", s.left);
  EXPECT_EQ("", s.center);
  EXPECT_EQ("", s.right);
}

TEST(PrintHeaderTextTests, ThreeSections_SplitOnTheirMarkers)
{
  const HeaderSections s{splitSections("{LEFT}name{CENTER}title{RIGHT}page 1")};

  EXPECT_EQ("name", s.left);
  EXPECT_EQ("title", s.center);
  EXPECT_EQ("page 1", s.right);
}

TEST(PrintHeaderTextTests, TextBeforeFirstMarker_GoesLeft)
{
  const HeaderSections s{splitSections("lead{RIGHT}tail")};

  EXPECT_EQ("lead", s.left);
  EXPECT_EQ("", s.center);
  EXPECT_EQ("tail", s.right);
}

TEST(PrintHeaderTextTests, OnlyCentre_LeavesTheOthersEmpty)
{
  const HeaderSections s{splitSections("{CENTER}middle")};

  EXPECT_EQ("", s.left);
  EXPECT_EQ("middle", s.center);
  EXPECT_EQ("", s.right);
}

TEST(PrintHeaderTextTests, ValueContainingLaterPlaceholderText_IsNotRewritten)
{
  PlaceholderValues v{sampleValues()};
  v.fileName = "report {page}.txt";  // Value contains literal text matching a later placeholder

  EXPECT_EQ("report {page}.txt",
            expandPlaceholders("{filename}", v));
}

TEST(PrintHeaderTextTests, ValueContainingEarlierPlaceholderText_IsLeftAlone)
{
  PlaceholderValues v{sampleValues()};
  v.fileName = "has {filepath} in it";  // Value contains literal text matching an earlier placeholder

  EXPECT_EQ("has {filepath} in it",
            expandPlaceholders("{filename}", v));
}

TEST(PrintHeaderTextTests, UnterminatedBraceAtEndOfInput_IsCopiedLiterally)
{
  EXPECT_EQ("report.txt {pag",
            expandPlaceholders("{filename} {pag", sampleValues()));
}

// Counting pages walks the whole file first, so it happens only when a page would show the
// total: a shown band using {pages}. A hidden band using it does not count.
TEST(PrintHeaderTextTests, NeedsPageCount_OnlyWhenAShownBandUsesPages)
{
  const BandText none{.show = true, .text = "{filename}"};
  const BandText pages{.show = true, .text = "Page {page} of {pages}"};
  const BandText hiddenPages{.show = false, .text = "Page {page} of {pages}"};
  const BandText pageOnly{.show = true, .text = "Page {page}"};

  EXPECT_FALSE(needsPageCount(none, pageOnly));
  EXPECT_TRUE(needsPageCount(none, pages));
  EXPECT_TRUE(needsPageCount(pages, none));
  EXPECT_FALSE(needsPageCount(none, hiddenPages));
  EXPECT_TRUE(needsPageCount(SheetLayout{}.header, SheetLayout{}.footer))
    << "the shipped footer shows the total";
}
