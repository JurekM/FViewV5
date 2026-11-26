#include <gtest/gtest.h>

#include <windows.h>

#include "DpiScale.h"

// DpiScale is the one place the GUI converts between units at a given DPI. These pin the numbers the
// hand-written conversions it replaces already produced, so moving a call site onto it
// cannot change what the user sees at 100%, and the scaled values are the obvious ones.

namespace
{
constexpr UINT DPIS[]{96, 120, 144, 168, 192, 288};  // 100, 125, 150, 175, 200, 300%
}  // namespace

TEST(DpiScaleTests, Px_IsIdentityAt96)
{
  const DpiScale scale{96};
  for (const int value : {0, 1, 6, 70, 120, 1000})
  {
    EXPECT_EQ(value, scale.px(value));
  }
}

TEST(DpiScaleTests, Px_ScalesDesignPixels)
{
  EXPECT_EQ(105, DpiScale{144}.px(70));   // the status bar's encoding section at 150%
  EXPECT_EQ(140, DpiScale{192}.px(70));   // and at 200%
  EXPECT_EQ(88, DpiScale{120}.px(70));    // 87.5 rounds as MulDiv does, half away from zero
  EXPECT_EQ(9, DpiScale{144}.px(6));      // the Print preview inset
}

TEST(DpiScaleTests, Dips_ConvertsDevicePixelsToDirect2DUnits)
{
  EXPECT_FLOAT_EQ(150.0F, DpiScale{96}.dips(150));
  EXPECT_FLOAT_EQ(100.0F, DpiScale{144}.dips(150));
  EXPECT_FLOAT_EQ(100.0F, DpiScale{120}.dips(125));
  EXPECT_FLOAT_EQ(50.0F, DpiScale{192}.dips(100));
}

TEST(DpiScaleTests, Pixels_IsTheInverseOfDips)
{
  EXPECT_FLOAT_EQ(12.0F, DpiScale{144}.pixels(8.0F));   // an 8-DIP character, 12 px at 150%
  EXPECT_FLOAT_EQ(8.0F, DpiScale{96}.pixels(8.0F));
  for (const UINT dpi : DPIS)
  {
    const DpiScale scale{dpi};
    EXPECT_NEAR(300.0F, scale.pixels(scale.dips(300)), 1e-3F) << "dpi " << dpi;
  }
}

TEST(DpiScaleTests, FontHeight_IsNegativeCharacterHeight)
{
  // Negative lfHeight asks GDI for a character height, not a cell height.
  EXPECT_EQ(-12, DpiScale{96}.fontHeight(9.0F));
  EXPECT_EQ(-13, DpiScale{96}.fontHeight(10.0F));   // 13.33
  EXPECT_EQ(-18, DpiScale{144}.fontHeight(9.0F));
  EXPECT_EQ(-20, DpiScale{144}.fontHeight(10.0F));
  EXPECT_EQ(-24, DpiScale{192}.fontHeight(9.0F));
}

TEST(DpiScaleTests, FontHeight_MatchesTheFormulaItReplaces)
{
  // The dialogs computed -MulDiv(points, dpi, 72) on whole points; nothing may shift.
  for (const UINT dpi : DPIS)
  {
    for (int points{6}; points <= 72; ++points)
    {
      EXPECT_EQ(-MulDiv(points, static_cast<int>(dpi), 72),
                DpiScale{dpi}.fontHeight(static_cast<float>(points)))
        << "dpi " << dpi << ", " << points << " pt";
    }
  }
}

TEST(DpiScaleTests, Points_RoundTripsEveryWholePointSize)
{
  // The font dialog converts a stored size to a LOGFONT and back; a size that does not
  // survive the round trip changes every time the dialog is opened and accepted.
  for (const UINT dpi : DPIS)
  {
    const DpiScale scale{dpi};
    for (int points{6}; points <= 72; ++points)
    {
      EXPECT_FLOAT_EQ(static_cast<float>(points),
                      scale.points(scale.fontHeight(static_cast<float>(points))))
        << "dpi " << dpi << ", " << points << " pt";
    }
  }
}

TEST(DpiScaleTests, Points_MatchesTheFormulaItReplaces)
{
  for (const UINT dpi : DPIS)
  {
    for (const LONG height : {-8L, -12L, -13L, -16L, -20L, -27L, -40L})
    {
      EXPECT_FLOAT_EQ(static_cast<float>(MulDiv(-height, 72, static_cast<int>(dpi))),
                      DpiScale{dpi}.points(height))
        << "dpi " << dpi << ", lfHeight " << height;
    }
  }
}

TEST(DpiScaleTests, System_IsAPlausibleDpi)
{
  // Whatever the test machine's scale, the session DPI is a real one.
  const UINT dpi{DpiScale::system().dpi};
  EXPECT_LE(96U, dpi);
  EXPECT_LE(dpi, 480U);
}

TEST(DpiScaleTests, Of_AnInvalidWindowIs96)
{
  // GetDpiForWindow returns 0 for a handle that is not a window; the fallback keeps every
  // conversion finite instead of dividing by zero.
  EXPECT_EQ(96U, DpiScale::of(nullptr).dpi);
}
