#include <gtest/gtest.h>

#include "PrintHeaderText.h"
#include "Settings.h"

using namespace fview;

namespace
{
PlaceholderValues sampleValues()
{
  PlaceholderValues values{};
  values.filePath   = "/home/jm/docs/report.txt";
  values.fileName   = "report.txt";
  values.directory  = "/home/jm/docs";
  values.date       = "2026-08-15";
  values.time       = "14:30";
  values.page       = 42;
  values.totalPages = 128;
  return values;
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
  PlaceholderValues values{sampleValues()};
  values.totalPages = 0;

  EXPECT_EQ("Page 42 of ?", expandPlaceholders("Page {page} of {pages}", values));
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
  const HeaderSections sections{splitSections("just a header")};

  EXPECT_EQ("just a header", sections.left);
  EXPECT_EQ("", sections.center);
  EXPECT_EQ("", sections.right);
}

TEST(PrintHeaderTextTests, ThreeSections_SplitOnTheirMarkers)
{
  const HeaderSections sections{splitSections("{LEFT}name{CENTER}title{RIGHT}page 1")};

  EXPECT_EQ("name", sections.left);
  EXPECT_EQ("title", sections.center);
  EXPECT_EQ("page 1", sections.right);
}

TEST(PrintHeaderTextTests, TextBeforeFirstMarker_GoesLeft)
{
  const HeaderSections sections{splitSections("lead{RIGHT}tail")};

  EXPECT_EQ("lead", sections.left);
  EXPECT_EQ("", sections.center);
  EXPECT_EQ("tail", sections.right);
}

TEST(PrintHeaderTextTests, OnlyCentre_LeavesTheOthersEmpty)
{
  const HeaderSections sections{splitSections("{CENTER}middle")};

  EXPECT_EQ("", sections.left);
  EXPECT_EQ("middle", sections.center);
  EXPECT_EQ("", sections.right);
}

TEST(PrintHeaderTextTests, ValueContainingLaterPlaceholderText_IsNotRewritten)
{
  PlaceholderValues values{sampleValues()};
  values.fileName = "report {page}.txt";  // Value contains literal text matching a later placeholder

  EXPECT_EQ("report {page}.txt",
            expandPlaceholders("{filename}", values));
}

TEST(PrintHeaderTextTests, ValueContainingEarlierPlaceholderText_IsLeftAlone)
{
  PlaceholderValues values{sampleValues()};
  values.fileName = "has {filepath} in it";  // Value contains literal text matching an earlier placeholder

  EXPECT_EQ("has {filepath} in it",
            expandPlaceholders("{filename}", values));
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
