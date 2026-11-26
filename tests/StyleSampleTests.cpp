// Tests for the preview document (common/StyleSample.h): a table whose rows name what they
// show and read out the colours they are drawn with.
#include <gtest/gtest.h>

#include <string>

#include "PrintStyle.h"
#include "StyleColor.h"
#include "StyleComposer.h"
#include "StyleSample.h"

using fview::SampleDocument;
using fview::SampleLine;
using fview::SampleMedium;
using fview::style::ElementId;

namespace
{

const fview::style::Surface& displaySurface()
{
  static const fview::style::Surface surface{fview::style::createDefaultAppearance().display.body};
  return surface;
}

const fview::style::Surface& pageSurface()
{
  static const fview::style::Surface surface{fview::style::createDefaultAppearance().page.body};
  return surface;
}

SampleDocument displaySample()
{
  return fview::sampleDocument(displaySurface(), SampleMedium::Display);
}

/// The row whose description is @p description; fails the test when there is none.
const SampleLine* rowNamed(const SampleDocument& document, const std::string& description)
{
  for (const SampleLine& line : document.lines)
  {
    if (line.text.substr(fview::SAMPLE_SPAN_COLUMNS + 1) == description)
    {
      return &line;
    }
  }
  ADD_FAILURE() << "no row described as " << description;
  return nullptr;
}

/// "#FG #BG" as the start of a row reads them.
std::string readoutOf(const SampleLine& line)
{
  return line.text.substr(0, fview::SAMPLE_SPAN_COLUMNS);
}

std::string composedReadout(const fview::style::Surface& surface, fview::style::StateSet states)
{
  const fview::style::ResolvedStyle drawn{fview::style::compose(surface, states)};
  return fview::style::formatHexColor(drawn.foreground) + " " + fview::style::formatHexColor(drawn.background);
}

}  // namespace

//=============================================================================
// The table
//=============================================================================

TEST(StyleSampleTests, TheHeaderNamesTheColumns)
{
  // "Text" is the grid's column name, "Back" shortens "Background" to fit a seven-character
  // hex column, "Description" is what it holds.
  EXPECT_EQ(displaySample().title, "Text    Back    Description");
  EXPECT_EQ(displaySample().title.find("Back"), 8U);
  EXPECT_EQ(displaySample().title.find("Description"), 16U);
}

TEST(StyleSampleTests, EveryDisplayStateAppearsAtLeastOnce)
{
  // A preview exists to show what a setting does; an element with no row is edited blind.
  bool error{false};
  bool incomplete{false};
  bool bookmarked{false};
  bool current{false};
  bool match{false};
  bool active{false};
  bool selected{false};
  for (const SampleLine& line : displaySample().lines)
  {
    error = error || line.isError;
    incomplete = incomplete || line.isIncomplete;
    bookmarked = bookmarked || line.isBookmarked;
    current = current || line.isCurrentLine;
    match = match || line.isSearchMatch;
    active = active || line.isActiveSearchMatch;
    selected = selected || line.isSelected;
  }
  EXPECT_TRUE(error);
  EXPECT_TRUE(incomplete);
  EXPECT_TRUE(bookmarked);
  EXPECT_TRUE(current);
  EXPECT_TRUE(match);
  EXPECT_TRUE(active);
  EXPECT_TRUE(selected);
}

TEST(StyleSampleTests, TheEverydayCombinationsAreShown)
{
  // After F3 the active match is the current line; after F2 the current line is a bookmark.
  // The old sample showed every state alone and neither of these.
  const SampleDocument document{displaySample()};
  const SampleLine* currentActive{rowNamed(document, "current active")};
  ASSERT_NE(currentActive, nullptr);
  EXPECT_TRUE(currentActive->isCurrentLine && currentActive->isActiveSearchMatch);
  const SampleLine* bookmarkCurrent{rowNamed(document, "bookmark current")};
  ASSERT_NE(bookmarkCurrent, nullptr);
  EXPECT_TRUE(bookmarkCurrent->isBookmarked && bookmarkCurrent->isCurrentLine);
}

TEST(StyleSampleTests, EachRowReadsOutTheColoursItIsDrawnWith)
{
  const SampleDocument document{displaySample()};
  const SampleLine* current{rowNamed(document, "current")};
  ASSERT_NE(current, nullptr);
  EXPECT_EQ(readoutOf(*current),
            composedReadout(displaySurface(), fview::style::stateSet({ElementId::CurrentLine})));

  // On a span row the numbers are the span's: they sit in the cells the span covers.
  const SampleLine* currentActive{rowNamed(document, "current active")};
  ASSERT_NE(currentActive, nullptr);
  EXPECT_EQ(readoutOf(*currentActive),
            composedReadout(displaySurface(), fview::style::stateSet({ElementId::CurrentLine,
                                                                      ElementId::SearchMatchActive})));
}

TEST(StyleSampleTests, TheReadoutFollowsTheSurfaceAndNothingMoves)
{
  // The text is fixed and the hex is a readout: a colour edit changes the numbers, never the
  // length of a row, so nothing in the preview shifts as values change.
  fview::style::Surface edited{displaySurface()};
  styleFor(edited, ElementId::Bookmark).background = "#123456";
  const SampleDocument before{displaySample()};
  const SampleDocument after{fview::sampleDocument(edited, SampleMedium::Display)};
  ASSERT_EQ(before.lines.size(), after.lines.size());
  bool changed{false};
  for (size_t index{0}; index < before.lines.size(); ++index)
  {
    EXPECT_EQ(before.lines[index].text.size(), after.lines[index].text.size()) << index;
    changed = changed || before.lines[index].text != after.lines[index].text;
  }
  EXPECT_TRUE(changed);
}

TEST(StyleSampleTests, ThePageSampleListsOnlyWhatPrints)
{
  // Paper has no match, current line or selection; a row named "match" that printed plain
  // would be a label for something the page never shows.
  const SampleDocument document{fview::sampleDocument(pageSurface(), SampleMedium::Page)};
  for (const SampleLine& line : document.lines)
  {
    EXPECT_FALSE(line.isSearchMatch || line.isActiveSearchMatch || line.isCurrentLine || line.isSelected)
      << line.text;
  }
  EXPECT_NE(rowNamed(document, "plain"), nullptr);
  EXPECT_NE(rowNamed(document, "bookmark"), nullptr);
  EXPECT_NE(rowNamed(document, "error"), nullptr);
  EXPECT_NE(rowNamed(document, "incomplete"), nullptr);
}

TEST(StyleSampleTests, APageRowReadsOutItsPrintedInkOnPaper)
{
  const SampleDocument document{fview::sampleDocument(pageSurface(), SampleMedium::Page)};
  const SampleLine* error{rowNamed(document, "error")};
  ASSERT_NE(error, nullptr);
  fview::LineInformation information{};
  information.isErrorMessage = true;
  const fview::PrintRunStyle ink{fview::pickPrintStyle(information, false, pageSurface())};
  EXPECT_EQ(readoutOf(*error), fview::style::formatHexColor(ink.colour) + " #FFFFFF");
}

//=============================================================================
// The values the placeholders expand to
//=============================================================================

TEST(StyleSampleTests, PlaceholderValuesAreFixedAndComplete)
{
  const fview::PlaceholderValues& values{fview::sampleValues()};

  // Every one of the seven placeholders must expand to something, or a header format
  // string that uses it previews as an empty gap and reads as a bug in the format.
  EXPECT_FALSE(values.filePath.empty());
  EXPECT_FALSE(values.fileName.empty());
  EXPECT_FALSE(values.directory.empty());
  EXPECT_FALSE(values.date.empty());
  EXPECT_FALSE(values.time.empty());
  EXPECT_LT(0, values.page);
  EXPECT_LT(0, values.totalPages);

  // A wide page number on purpose: a footer that cannot fit "42 of 128" should show that
  // in the preview rather than on paper.
  EXPECT_LT(values.page, values.totalPages);
  EXPECT_LE(100, values.totalPages);
  EXPECT_EQ(&fview::sampleValues(), &fview::sampleValues());
}

TEST(StyleSampleTests, HeaderPlaceholdersExpandAgainstTheSampleValues)
{
  const fview::PlaceholderValues& values{displaySample().values};
  EXPECT_EQ(fview::expandPlaceholders("{filename}", values), "parking-status.txt");
  EXPECT_EQ(fview::expandPlaceholders("Page {page} of {pages}", values), "Page 42 of 128");
}

//=============================================================================
// The block a renderer reads
//=============================================================================

TEST(StyleSampleTests, SampleBlockLineTextMatchesTheDocument)
{
  const SampleDocument document{displaySample()};
  const fview::FormattedBlockPtr block{fview::sampleBlock(document)};
  ASSERT_TRUE(block != nullptr);
  ASSERT_EQ(document.lines.size(), block->lines.size());
  for (size_t index{0}; index < document.lines.size(); ++index)
  {
    const fview::FormattedLine line{block->getLine(index)};
    EXPECT_EQ(document.lines[index].text, std::string{line.text}) << "line " << index;
  }
}

TEST(StyleSampleTests, SampleOffsetsAreDistinctContiguousAndCoverEachLine)
{
  // Distinct: the renderer keys bookmarks, highlights and the current line by offset, so two
  // lines sharing one offset would style both when the document meant to style one.
  const SampleDocument document{displaySample()};
  const auto offsets{fview::sampleLineOffsets(document)};
  ASSERT_EQ(document.lines.size(), offsets.size());
  EXPECT_EQ(0U, offsets.front().fileOffset);
  for (size_t index{0}; index < offsets.size(); ++index)
  {
    EXPECT_EQ(document.lines[index].text.size() + 1, offsets[index].nextOffset - offsets[index].fileOffset);
    if (0 < index)
    {
      EXPECT_EQ(offsets[index - 1].nextOffset, offsets[index].fileOffset) << "gap before line " << index;
    }
  }
}

TEST(StyleSampleTests, SampleBlockCarriesTheErrorAndIncompleteFlags)
{
  // The renderers read isErrorMessage/isIncomplete off the BLOCK's descriptors, not off
  // SampleLine, so a block that dropped them would leave those two elements previewed blind.
  const SampleDocument document{displaySample()};
  const fview::FormattedBlockPtr block{fview::sampleBlock(document)};
  ASSERT_EQ(document.lines.size(), block->lines.size());
  const auto offsets{fview::sampleLineOffsets(document)};

  bool sawError{false};
  bool sawIncomplete{false};
  for (size_t index{0}; index < document.lines.size(); ++index)
  {
    const fview::FormattedLine line{block->getLine(index)};
    EXPECT_EQ(document.lines[index].isError, line.information.isErrorMessage) << "line " << index;
    EXPECT_EQ(document.lines[index].isIncomplete, line.information.isIncomplete) << "line " << index;
    EXPECT_EQ(offsets[index].fileOffset, line.information.fileOffset) << "line " << index;
    sawError = sawError || line.information.isErrorMessage;
    sawIncomplete = sawIncomplete || line.information.isIncomplete;
  }
  EXPECT_TRUE(sawError);
  EXPECT_TRUE(sawIncomplete);
}
