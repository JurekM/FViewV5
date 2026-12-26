// Tests for the print test page's content (common/PrintTestPage.h).
//
// The page is an instrument, and these assert the properties that make it one: the last
// number equals linesPerPage (the off-by-one detector), the ruler spans exactly
// charsPerLine (the width detector), and no line overflows the page width — a legend row
// that silently ran off the right edge would be a measurement error printed as fact.
#include <algorithm>
#include <string>
#include <vector>

#include <gtest/gtest.h>

#include "PrintTestPage.h"

namespace
{

fview::TestPageFacts makeFacts()
{
  fview::TestPageFacts facts{};
  facts.dpi = 600;
  facts.paperWidthPx = 5100;
  facts.paperHeightPx = 6600;
  facts.printWidthPx = 4200;
  facts.printHeightPx = 5700;
  facts.requested = fview::Margins{.left = 0.40F, .top = 0.40F, .right = 0.40F, .bottom = 0.40F};
  facts.minimum = fview::Margins{.left = 0.16F, .top = 0.16F, .right = 0.16F, .bottom = 0.16F};
  facts.effective = fview::Margins{.left = 0.40F, .top = 0.40F, .right = 0.40F, .bottom = 0.40F};
  facts.linesPerPage = 66;
  facts.charsPerLine = 96;
  facts.boxLinePixels = 2;
  facts.ruleLinePixels = 4;
  return facts;
}

}  // namespace

TEST(PrintTestPageTests, BodyHasExactlyLinesPerPageLines)
{
  const auto body{fview::testPageBody(96, 66, fview::testPageLegend(makeFacts()), 0)};
  EXPECT_EQ(66U, body.size());
}

TEST(PrintTestPageTests, LastNumberEqualsLinesPerPage)
{
  const auto body{fview::testPageBody(96, 66, fview::testPageLegend(makeFacts()), 0)};
  ASSERT_FALSE(body.empty());
  // The whole reason the lines are numbered: this is what a reader compares against the
  // footer band on the printed sheet.
  EXPECT_EQ("066 ", body.back().substr(0, 4));
  EXPECT_EQ("001 ", body.front().substr(0, 4));
}

TEST(PrintTestPageTests, EveryLineIsNumberedInSequence)
{
  const auto body{fview::testPageBody(96, 66, fview::testPageLegend(makeFacts()), 0)};
  ASSERT_EQ(66U, body.size());

  // Every line, not a sample of them: a legend row that forgot its number would leave a
  // gap in the sequence, and a gap is exactly what makes the count on paper untrustworthy.
  for (size_t index{0}; index < body.size(); ++index)
  {
    std::string expected{std::to_string(index + 1)};
    expected.insert(0, 3 - std::min<size_t>(3, expected.size()), '0');
    expected += ' ';
    EXPECT_EQ(expected, body[index].substr(0, 4)) << "line " << index;
  }
}

TEST(PrintTestPageTests, NumbersWidenPastThreeDigits)
{
  const auto body{fview::testPageBody(96, 1200, {}, 0)};
  ASSERT_EQ(1200U, body.size());
  EXPECT_EQ("0001 ", body.front().substr(0, 5));
  EXPECT_EQ("1200 ", body.back().substr(0, 5));
}

TEST(PrintTestPageTests, NoLineExceedsCharsPerLine)
{
  const auto body{fview::testPageBody(96, 66, fview::testPageLegend(makeFacts()), 0)};
  for (const std::string& line : body)
  {
    EXPECT_LE(line.size(), 96U) << line;
  }
}

TEST(PrintTestPageTests, FirstLineIsARulerSpanningTheFullWidth)
{
  const auto body{fview::testPageBody(96, 66, {}, 0)};
  ASSERT_FALSE(body.empty());
  const std::string& ruler{body.front()};

  // Exactly as wide as the page: the last character sits on the last printable column,
  // which is what makes a clipped ruler visible as a clipped ruler.
  EXPECT_EQ(96U, ruler.size());
  EXPECT_EQ('|', ruler[4]);   // column 5
  EXPECT_EQ('1', ruler[9]);   // column 10
  EXPECT_EQ('|', ruler[14]);  // column 15
  EXPECT_EQ('2', ruler[19]);  // column 20
  EXPECT_EQ('9', ruler[89]);  // column 90
  EXPECT_EQ('.', ruler[95]);  // column 96 is neither a fifth nor a tenth
}

TEST(PrintTestPageTests, RulerMarksEveryFifthAndTenthColumn)
{
  const auto body{fview::testPageBody(40, 3, {}, 0)};
  const std::string& ruler{body.front()};
  ASSERT_EQ(40U, ruler.size());
  EXPECT_EQ('4', ruler[39]);  // column 40, the tens digit, lands on the last column
  EXPECT_EQ('3', ruler[29]);
  EXPECT_EQ('|', ruler[34]);
}

TEST(PrintTestPageTests, LegendAppearsInTheBody)
{
  const auto legend{fview::testPageLegend(makeFacts())};
  const auto body{fview::testPageBody(96, 66, legend, 0)};

  for (const std::string& row : legend)
  {
    // Blank separator rows would pass unconditionally: std::string::find("") returns 0 for
    // every line, so skip them the same way LegendIsNotPlacedIntoTheReservedTail does.
    if (row.empty())
    {
      continue;
    }
    const bool found{std::any_of(body.begin(), body.end(),
                                 [&row](const std::string& line)
                                 { return line.find(row) != std::string::npos; })};
    EXPECT_TRUE(found) << "legend row missing from the page: " << row;
  }
}

TEST(PrintTestPageTests, LegendRowsAreTruncatedRatherThanOverflowing)
{
  // A narrow page must still produce a legal page. Truncation is the right failure: a row
  // that ran past charsPerLine would be clipped by the printer and read as a shorter,
  // wrong number.
  const auto body{fview::testPageBody(20, 40, fview::testPageLegend(makeFacts()), 0)};
  ASSERT_EQ(40U, body.size());
  for (const std::string& line : body)
  {
    EXPECT_LE(line.size(), 20U) << line;
  }
}

TEST(PrintTestPageTests, LegendReportsResolutionSizesAndAllThreeMarginRows)
{
  const auto legend{fview::testPageLegend(makeFacts())};
  const std::string all{[&legend]
  {
    std::string joined{};
    for (const std::string& row : legend)
    {
      joined += row;
      joined += '\n';
    }
    return joined;
  }()};

  EXPECT_NE(std::string::npos, all.find("600"));       // dpi
  EXPECT_NE(std::string::npos, all.find("5100"));      // paper px
  EXPECT_NE(std::string::npos, all.find("4200"));      // print px
  EXPECT_NE(std::string::npos, all.find("requested"));
  EXPECT_NE(std::string::npos, all.find("minimum"));
  EXPECT_NE(std::string::npos, all.find("effective"));
  EXPECT_NE(std::string::npos, all.find("0.16"));      // the driver minimum, in inches
  EXPECT_NE(std::string::npos, all.find("lines/page 66"));
  EXPECT_NE(std::string::npos, all.find("chars/line 96"));

  // The width the boxes were drawn at, in both units. Line weight is being tuned by eye
  // against printed sheets, so a sheet that does not say what drew it cannot be compared
  // with the one before it. 2 px at 600 dpi is 0.0846 mm, which rounds to 0.08.
  EXPECT_NE(std::string::npos, all.find("box line  2 px = 0.08 mm"));
  EXPECT_NE(std::string::npos, all.find("rule line 4 px = 0.17 mm"));

  // The ring, ink to ink: 0.40in requested less 0.16in minimum is 0.24in = 6.10 mm. This is
  // the one figure on the page measurable without using the sheet edge as a datum, which is
  // why it is printed at all — the margins above all need that edge.
  EXPECT_NE(std::string::npos, all.find("ring mm"));
  EXPECT_NE(std::string::npos, all.find("6.10"));
}

TEST(PrintTestPageTests, RingRowIsWellFormedWhenRequestedIsTighterThanMinimum)
{
  // Reachable without contrivance: QtTestPage.cpp lets the user pick a different printer in
  // its own QPrintDialog, so `facts.minimum` can come from a printer whose floor is tighter
  // than the stored `facts.requested` — the default 0.25in right/bottom margin already
  // undercuts many printers. marginRowMm() then computes (requested - minimum), which goes
  // negative on that side.
  fview::TestPageFacts facts{makeFacts()};
  facts.requested = fview::Margins{.left = 0.40F, .top = 0.40F, .right = 0.10F, .bottom = 0.10F};
  facts.minimum   = fview::Margins{.left = 0.16F, .top = 0.16F, .right = 0.25F, .bottom = 0.25F};

  const auto legend{fview::testPageLegend(facts)};
  const auto ring{std::find_if(legend.begin(), legend.end(),
                               [](const std::string& row)
                               { return row.starts_with("ring mm"); })};
  ASSERT_NE(legend.end(), ring);

  // (0.10 - 0.25) * 25.4 = -3.81mm, which rounds to -3.81 -> "-3.81". A well-formed
  // negative number, not the malformed "0.0-" pattern the unfixed truncation produced.
  EXPECT_NE(std::string::npos, ring->find("-3.81"));
  EXPECT_EQ(std::string::npos, ring->find("0.0-"));
}

TEST(PrintTestPageTests, ReservedTailIsBlankButStillNumbered)
{
  const auto body{fview::testPageBody(96, 66, fview::testPageLegend(makeFacts()), 8)};
  ASSERT_EQ(66U, body.size());

  // Reserving drawing space must not cost the page a line of its count: the last number is
  // still 066, which is the whole point of numbering every physical line.
  EXPECT_EQ("066 ", body.back().substr(0, 4));
  EXPECT_EQ("059 ", body[58].substr(0, 4));

  // The last eight carry a number and nothing else, so the platform has clear paper.
  for (size_t index{58}; index < body.size(); ++index)
  {
    EXPECT_EQ(4U, body[index].size()) << "reserved line " << index << " is not blank";
  }
  // The line above the reserved block is ordinary content.
  EXPECT_LT(4U, body[57].size());
}

TEST(PrintTestPageTests, LegendIsNotPlacedIntoTheReservedTail)
{
  const auto legend{fview::testPageLegend(makeFacts())};
  const auto body{fview::testPageBody(96, 66, legend, 8)};

  for (const std::string& row : legend)
  {
    if (row.empty())
    {
      continue;
    }
    for (size_t index{58}; index < body.size(); ++index)
    {
      EXPECT_EQ(std::string::npos, body[index].find(row))
        << "legend row landed in the reserved drawing area: " << row;
    }
  }
}

TEST(PrintTestPageTests, DegenerateGeometryYieldsNoLines)
{
  EXPECT_TRUE(fview::testPageBody(0, 66, {}, 0).empty());
  EXPECT_TRUE(fview::testPageBody(96, 0, {}, 0).empty());
  EXPECT_TRUE(fview::testPageBody(-1, -1, {}, 0).empty());
}
