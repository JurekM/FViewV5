#include <gtest/gtest.h>

#include "PrintLayout.h"
#include "Settings.h"

using namespace fview;

namespace
{
/// 600 dpi-ish numbers chosen so every band divides cleanly and an off-by-one
/// in the arithmetic changes a visible number rather than rounding away.
PageMetrics baseMetrics()
{
  PageMetrics metrics{};
  metrics.printWidthPx      = 4800;
  metrics.printHeightPx     = 6000;
  metrics.bodyLineHeightPx  = 100;
  metrics.headerLineHeightPx = 120;
  metrics.charWidthPx       = 48;
  metrics.spacingPx         = 40;
  return metrics;
}

SheetLayout bareSettings()
{
  SheetLayout ps{};
  ps.header.show = false;
  ps.footer.show = false;
  ps.showTitles  = false;
  return ps;
}
}  // namespace

TEST(PrintLayoutTests, NoFurniture_BodyFillsThePage)
{
  const PageLayout layout{computePageLayout(baseMetrics(), bareSettings(), 0)};

  EXPECT_EQ(0, layout.headerHeightPx);
  EXPECT_EQ(0, layout.footerHeightPx);
  EXPECT_EQ(0, layout.titleHeightPx);
  EXPECT_EQ(0, layout.bodyTopPx);
  EXPECT_EQ(6000, layout.bodyHeightPx);
  EXPECT_EQ(6000, layout.bodyBottomPx);
  EXPECT_EQ(60, layout.linesPerPage);   // 6000 / 100
  EXPECT_EQ(100, layout.charsPerLine);  // 4800 / 48
  EXPECT_EQ(0, layout.headerSeparatorY) << "no header means no rule";
  EXPECT_EQ(0, layout.footerSeparatorY);
  EXPECT_EQ(0, layout.footerY);
}

TEST(PrintLayoutTests, HeaderAndFooter_ShrinkTheBodyAndPlaceTheRules)
{
  SheetLayout ps{bareSettings()};
  ps.header.show = true;
  ps.footer.show = true;

  const PageLayout layout{computePageLayout(baseMetrics(), ps, 0)};

  EXPECT_EQ(160, layout.headerHeightPx);  // 120 + 40
  EXPECT_EQ(160, layout.footerHeightPx);
  EXPECT_EQ(160, layout.bodyTopPx);
  EXPECT_EQ(5840, layout.bodyBottomPx);   // 6000 - 160
  EXPECT_EQ(5680, layout.bodyHeightPx);   // 6000 - 160 - 160
  EXPECT_EQ(56, layout.linesPerPage);     // 5680 / 100, truncating

  EXPECT_EQ(140, layout.headerSeparatorY) << "half the gap above the body";
  EXPECT_EQ(5860, layout.footerSeparatorY);
  EXPECT_EQ(5880, layout.footerY);
}

TEST(PrintLayoutTests, Titles_PushTheBodyDownWithoutMovingTheFooter)
{
  SheetLayout ps{bareSettings()};
  ps.header.show     = true;
  ps.footer.show     = true;
  ps.showTitles = true;

  const PageLayout layout{computePageLayout(baseMetrics(), ps, 3)};

  EXPECT_EQ(300, layout.titleHeightPx);  // 3 * 100
  EXPECT_EQ(460, layout.bodyTopPx);      // header 160 + titles 300
  EXPECT_EQ(5840, layout.bodyBottomPx) << "titles must not move the footer band";
  EXPECT_EQ(5380, layout.bodyHeightPx);  // 6000 - 160 - 160 - 300
  EXPECT_EQ(53, layout.linesPerPage);
}

TEST(PrintLayoutTests, TitlesDisabled_CountIsIgnored)
{
  SheetLayout ps{bareSettings()};
  ps.showTitles = false;

  EXPECT_EQ(0, computePageLayout(baseMetrics(), ps, 5).titleHeightPx);
}

TEST(PrintLayoutTests, TitlesEnabledButNoneDefined_AddsNothing)
{
  SheetLayout ps{bareSettings()};
  ps.showTitles = true;

  EXPECT_EQ(0, computePageLayout(baseMetrics(), ps, 0).titleHeightPx);
}

// Guards against a divide-by-zero if a font ever reports nothing usable.
TEST(PrintLayoutTests, ZeroMetrics_ProduceZeroCountsRatherThanCrashing)
{
  PageMetrics metrics{};
  metrics.printWidthPx  = 4800;
  metrics.printHeightPx = 6000;
  // bodyLineHeightPx and charWidthPx deliberately left at their zero/one defaults
  metrics.charWidthPx = 0;

  const PageLayout layout{computePageLayout(metrics, bareSettings(), 0)};

  EXPECT_EQ(0, layout.linesPerPage);
  EXPECT_EQ(0, layout.charsPerLine);
}

// ---------------------------------------------------------------------------
// hairlineWidthPixels — 1/600 in, or one device dot, whichever is wider.
//
// The rule came from two opposite findings. On a 1200 dpi laser with 600 dpi
// hardware, a one-pixel line is sub-hardware: the driver manufactures it and it
// lands fatter and blurrier than the two-pixel line that is one real dot. Below
// 600 dpi that flips — 1/600 in rounds to nothing, and a mark the device cannot
// place does not print. So: ask for 1/600 in, floor at one dot.
// ---------------------------------------------------------------------------

TEST(HairlineWidthTests, AtSixHundredDpiItIsOneDot)
{
  EXPECT_EQ(1, hairlineWidthPixels(600, 600));
}

TEST(HairlineWidthTests, AtTwelveHundredDpiItIsTwoPixels_OneHardwareDot)
{
  // The measured case: 1200 dpi advertised over 600 dpi hardware, where 1 px
  // printed fatter and blurrier than 2 px.
  EXPECT_EQ(2, hairlineWidthPixels(1200, 1200));
}

TEST(HairlineWidthTests, CoarseDevicesFallBackToOneDot)
{
  // A serial dot-matrix printer. 1/600 in is finer than anything it can place,
  // so the finest available mark is one dot — never zero, which would not print.
  EXPECT_EQ(1, hairlineWidthPixels(120, 120));
  EXPECT_EQ(1, hairlineWidthPixels(180, 180));
  EXPECT_EQ(1, hairlineWidthPixels(240, 240));
  EXPECT_EQ(1, hairlineWidthPixels(360, 360));
}

TEST(HairlineWidthTests, NonSquarePixelsTakeTheWiderAxis)
{
  // 240x216 is a classic dot-matrix mode; 300x600 and 600x1200 are real laser and
  // inkjet modes. A pen has ONE width for both axes, so the wider figure wins —
  // a hairline may be a little heavy, but a stroke below one device dot on either
  // axis would not image at all.
  EXPECT_EQ(1, hairlineWidthPixels(240, 216));
  EXPECT_EQ(1, hairlineWidthPixels(300, 600));
  EXPECT_EQ(2, hairlineWidthPixels(600, 1200));
  EXPECT_EQ(2, hairlineWidthPixels(1200, 600));
}

TEST(HairlineWidthTests, RoundsToTheNearerWholeDot)
{
  // 900 dpi wants 1.5 px; 2 is nearer than 1. Truncating would ask for a line
  // two thirds of the intended width on every such device.
  EXPECT_EQ(2, hairlineWidthPixels(900, 900));
  EXPECT_EQ(1, hairlineWidthPixels(800, 800));   // 1.33 -> 1
  EXPECT_EQ(4, hairlineWidthPixels(2400, 2400));
}

TEST(HairlineWidthTests, NonPositiveResolutionYieldsOnePixel)
{
  // A driver that will not report its resolution must not produce a zero-width
  // pen, which draws nothing.
  EXPECT_EQ(1, hairlineWidthPixels(0, 0));
  EXPECT_EQ(1, hairlineWidthPixels(-1, -1));
  EXPECT_EQ(2, hairlineWidthPixels(0, 1200));
}

// A page that cannot hold one line, or one character of a line, must be refused before
// printing starts. charsPerLine 0 became a wrap width of 1 (one character per line, an
// effectively unbounded page count); linesPerPage 0 made Windows end a page after every
// line. Both come from a font or driver reporting a zero metric.
TEST(PrintLayoutTests, HasRoomForText_OnANormalPage)
{
  EXPECT_TRUE(computePageLayout(baseMetrics(), bareSettings(), 0).hasRoomForText());
}

TEST(PrintLayoutTests, HasRoomForText_FalseWhenCharWidthIsZero)
{
  PageMetrics metrics{baseMetrics()};
  metrics.charWidthPx = 0;
  const PageLayout layout{computePageLayout(metrics, bareSettings(), 0)};
  EXPECT_EQ(0, layout.charsPerLine);
  EXPECT_FALSE(layout.hasRoomForText());
}

TEST(PrintLayoutTests, HasRoomForText_FalseWhenLineHeightIsZero)
{
  PageMetrics metrics{baseMetrics()};
  metrics.bodyLineHeightPx = 0;
  const PageLayout layout{computePageLayout(metrics, bareSettings(), 0)};
  EXPECT_EQ(0, layout.linesPerPage);
  EXPECT_FALSE(layout.hasRoomForText());
}

TEST(PrintLayoutTests, HasRoomForText_FalseWhenCharWiderThanThePage)
{
  PageMetrics metrics{baseMetrics()};
  metrics.charWidthPx = metrics.printWidthPx + 1;
  EXPECT_FALSE(computePageLayout(metrics, bareSettings(), 0).hasRoomForText());
}
