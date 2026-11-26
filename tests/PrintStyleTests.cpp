#include <gtest/gtest.h>

#include "PrintStyle.h"

using namespace fview;

namespace
{
LineInformation plainLine()
{
  LineInformation info{};
  info.fileOffset = 100;
  info.fileBytes  = 20;
  return info;
}

style::Surface distinctSettings()
{
  // Distinct colours so a wrong branch is obvious rather than coincidentally equal.
  style::Surface ps{};
  styleFor(ps, style::ElementId::Text).foreground       = "#010101";
  styleFor(ps, style::ElementId::Error).foreground      = "#020202";
  styleFor(ps, style::ElementId::Incomplete).foreground = "#030303";
  styleFor(ps, style::ElementId::Bookmark).foreground   = "#040404";
  styleFor(ps, style::ElementId::Title).foreground      = "#050505";
  return ps;
}
}  // namespace

TEST(PrintStyleTests, PlainLine_UsesBodyColour)
{
  const PrintRunStyle style{pickPrintStyle(plainLine(), false, distinctSettings())};

  EXPECT_EQ(1, style.colour.red);
  EXPECT_EQ(1, style.colour.green);
  EXPECT_EQ(1, style.colour.blue);
}

TEST(PrintStyleTests, ErrorBeatsEverything)
{
  LineInformation info{plainLine()};
  info.isErrorMessage = true;
  info.isIncomplete   = true;

  const PrintRunStyle style{pickPrintStyle(info, true, distinctSettings())};

  EXPECT_EQ(2, style.colour.red) << "error must win over incomplete and bookmark";
}

TEST(PrintStyleTests, IncompleteBeatsBookmark)
{
  LineInformation info{plainLine()};
  info.isIncomplete = true;

  const PrintRunStyle style{pickPrintStyle(info, true, distinctSettings())};

  EXPECT_EQ(3, style.colour.red);
}

TEST(PrintStyleTests, BookmarkBeatsBody)
{
  const PrintRunStyle style{pickPrintStyle(plainLine(), true, distinctSettings())};

  EXPECT_EQ(4, style.colour.red);
}

TEST(PrintStyleTests, BoldAndItalicComeFromTheMatchingElement)
{
  style::Surface ps{distinctSettings()};
  styleFor(ps, style::ElementId::Bookmark).bold   = true;
  styleFor(ps, style::ElementId::Bookmark).italic = true;
  styleFor(ps, style::ElementId::Text).bold       = false;
  styleFor(ps, style::ElementId::Text).italic     = false;

  const PrintRunStyle bookmark{pickPrintStyle(plainLine(), true, ps)};
  EXPECT_TRUE(bookmark.bold);
  EXPECT_TRUE(bookmark.italic);

  const PrintRunStyle body{pickPrintStyle(plainLine(), false, ps)};
  EXPECT_FALSE(body.bold);
  EXPECT_FALSE(body.italic);
}

TEST(PrintStyleTests, MalformedColour_PrintsRedRatherThanBlack)
{
  style::Surface ps{distinctSettings()};
  styleFor(ps, style::ElementId::Text).foreground = "not-a-colour";

  const PrintRunStyle style{pickPrintStyle(plainLine(), false, ps)};

  EXPECT_EQ(255, style.colour.red);
  EXPECT_EQ(0, style.colour.green);
  EXPECT_EQ(0, style.colour.blue);
}

TEST(PrintStyleTests, TitleAndHeaderHaveTheirOwnSources)
{
  // Two surfaces now, not two fields of one: the title is an element of the body surface,
  // the header is the furniture surface's Text. That separation is the point of the split.
  const style::Surface body{distinctSettings()};

  style::Surface furniture{};
  styleFor(furniture, style::ElementId::Text).foreground = "#060606";

  EXPECT_EQ(5, titleStyle(body).colour.red);
  EXPECT_EQ(6, headerStyle(furniture).colour.red);
}

TEST(PrintStyleTests, SurfaceFontIsTheBaseAnElementOverrides)
{
  // A bold font makes every run bold, and an element asking for bold on top of it changes
  // nothing -- the element overrides the base, it does not replace it.
  style::Surface ps{distinctSettings()};
  ps.font.weight = 700;
  ps.font.italic = true;
  styleFor(ps, style::ElementId::Text).bold   = false;
  styleFor(ps, style::ElementId::Text).italic = false;

  const PrintRunStyle style{pickPrintStyle(plainLine(), false, ps)};
  EXPECT_TRUE(style.bold);
  EXPECT_TRUE(style.italic);
}

// --- Text is the base every element sits on ------------------------------

TEST(PrintStyleTests, ABoldTextElementMakesEveryElementBold)
{
  // The rule compose() already applies on screen: all is derived from Body text. Before this, a bold Body text element printed bold body lines and left
  // titles and errors upright, while the dialog's colour patches — which render compose() —
  // showed every row bold. Two resolvers, two answers, one settings grid.
  style::Surface page{};
  styleFor(page, style::ElementId::Text).bold    = true;
  styleFor(page, style::ElementId::Title).bold   = false;
  styleFor(page, style::ElementId::Error).bold   = false;

  EXPECT_TRUE(elementStyle(page, style::ElementId::Title).bold);
  EXPECT_TRUE(elementStyle(page, style::ElementId::Error).bold);
}

TEST(PrintStyleTests, AnItalicTextElementMakesEveryElementItalic)
{
  style::Surface page{};
  styleFor(page, style::ElementId::Text).italic  = true;
  styleFor(page, style::ElementId::Title).italic = false;

  EXPECT_TRUE(elementStyle(page, style::ElementId::Title).italic);
}

TEST(PrintStyleTests, AnUprightTextElementLeavesOtherElementsAlone)
{
  // The base ADDS emphasis; it does not remove it. An element that asks for bold keeps it
  // over a plain Text base, which is the half that would break if this were an assignment.
  style::Surface page{};
  styleFor(page, style::ElementId::Text).bold    = false;
  styleFor(page, style::ElementId::Text).italic  = false;
  styleFor(page, style::ElementId::Title).bold   = true;
  styleFor(page, style::ElementId::Error).italic = true;

  EXPECT_TRUE(elementStyle(page, style::ElementId::Title).bold);
  EXPECT_FALSE(elementStyle(page, style::ElementId::Title).italic);
  EXPECT_TRUE(elementStyle(page, style::ElementId::Error).italic);
  EXPECT_FALSE(elementStyle(page, style::ElementId::Error).bold);
}
