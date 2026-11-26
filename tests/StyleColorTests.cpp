#include <gtest/gtest.h>
#include "StyleColor.h"

using namespace fview;
using namespace fview::style;

namespace
{
constexpr RgbColor BLACK{.red = 0, .green = 0, .blue = 0};
constexpr RgbColor WHITE{.red = 255, .green = 255, .blue = 255};
}

TEST(StyleColorTests, BlendOverAtZeroAlphaKeepsBase)
{
  EXPECT_EQ(blendOver(WHITE, BLACK, 0.0F).red, 255);
  EXPECT_EQ(blendOver(WHITE, BLACK, 0.0F).blue, 255);
}

TEST(StyleColorTests, BlendOverAtFullAlphaTakesOverlay)
{
  EXPECT_EQ(blendOver(WHITE, BLACK, 1.0F).red, 0);
  EXPECT_EQ(blendOver(WHITE, BLACK, 1.0F).green, 0);
}

TEST(StyleColorTests, BlendOverAtHalfAlphaLandsMidway)
{
  const RgbColor mid{blendOver(WHITE, BLACK, 0.5F)};
  EXPECT_NEAR(mid.red, 128, 1);
  EXPECT_NEAR(mid.green, 128, 1);
}

TEST(StyleColorTests, BlendOverClampsAlphaOutsideRange)
{
  EXPECT_EQ(blendOver(WHITE, BLACK, -1.0F).red, 255);
  EXPECT_EQ(blendOver(WHITE, BLACK, 2.0F).red, 0);
}

TEST(StyleColorTests, RelativeLuminanceOfBlackAndWhite)
{
  EXPECT_NEAR(relativeLuminance(BLACK), 0.0F, 0.0001F);
  EXPECT_NEAR(relativeLuminance(WHITE), 1.0F, 0.0001F);
}

TEST(StyleColorTests, ContrastRatioOfBlackOnWhiteIsTwentyOne)
{
  EXPECT_NEAR(contrastRatio(BLACK, WHITE), 21.0F, 0.05F);
  EXPECT_NEAR(contrastRatio(WHITE, BLACK), 21.0F, 0.05F);  // order-independent
}

TEST(StyleColorTests, ContrastRatioOfAColourWithItselfIsOne)
{
  EXPECT_NEAR(contrastRatio(RgbColor{18, 52, 86}, RgbColor{18, 52, 86}), 1.0F, 0.0001F);
}

TEST(StyleColorTests, FormatHexColorRoundTrips)
{
  EXPECT_EQ(formatHexColor(RgbColor{18, 52, 86}), "#123456");
  EXPECT_EQ(formatHexColor(BLACK), "#000000");
  EXPECT_EQ(formatHexColor(WHITE), "#FFFFFF");
}

TEST(StyleColorTests, ToRgbFallsBackToRedOnMalformedInput)
{
  // Matches the existing convention: a bad colour in the settings file is
  // visible rather than silently black.
  const RgbColor bad{toRgb("not-a-colour")};
  EXPECT_EQ(bad.red, 255);
  EXPECT_EQ(bad.green, 0);
  EXPECT_EQ(bad.blue, 0);
}

TEST(StyleColorTests, RelativeLuminanceOfEachPrimaryMatchesItsWcagWeight)
{
  // The endpoint test above cannot catch a transposed coefficient: the three
  // weights sum to 1, so black stays 0 and white stays 1 however they are
  // ordered. A saturated primary linearizes to exactly 1.0, so its luminance
  // *is* its weight — which pins each coefficient to its own channel.
  // Contrast enforcement is built on this function, so the pinning matters.
  EXPECT_NEAR(relativeLuminance(RgbColor{255, 0, 0}), 0.2126F, 0.0001F);
  EXPECT_NEAR(relativeLuminance(RgbColor{0, 255, 0}), 0.7152F, 0.0001F);
  EXPECT_NEAR(relativeLuminance(RgbColor{0, 0, 255}), 0.0722F, 0.0001F);
}

TEST(StyleColorTests, EnforceContrastLeavesAnAlreadyLegiblePairAlone)
{
  const RgbColor result{enforceContrast(BLACK, WHITE, 4.5F)};
  EXPECT_EQ(result.red, 0);
  EXPECT_EQ(result.green, 0);
  EXPECT_EQ(result.blue, 0);
}

TEST(StyleColorTests, EnforceContrastRepairsALowContrastPair)
{
  const RgbColor lightGrey{.red = 200, .green = 200, .blue = 200};
  const RgbColor result{enforceContrast(lightGrey, WHITE, 4.5F)};
  EXPECT_LE(4.5F, contrastRatio(result, WHITE));
}

TEST(StyleColorTests, EnforceContrastDarkensAgainstALightBackground)
{
  const RgbColor result{enforceContrast(RgbColor{.red = 200, .green = 200, .blue = 200}, WHITE, 4.5F)};
  EXPECT_LT(relativeLuminance(result), relativeLuminance(RgbColor{200, 200, 200}));
}

TEST(StyleColorTests, EnforceContrastLightensAgainstADarkBackground)
{
  const RgbColor result{enforceContrast(RgbColor{.red = 40, .green = 40, .blue = 40}, BLACK, 4.5F)};
  EXPECT_LT(relativeLuminance(RgbColor{40, 40, 40}), relativeLuminance(result));
}

TEST(StyleColorTests, EnforceContrastIsDeterministic)
{
  const RgbColor background{.red = 130, .green = 130, .blue = 130};
  const RgbColor first{enforceContrast(RgbColor{.red = 128, .green = 128, .blue = 128}, background, 4.5F)};
  const RgbColor second{enforceContrast(RgbColor{.red = 128, .green = 128, .blue = 128}, background, 4.5F)};
  EXPECT_EQ(first.red, second.red);
  EXPECT_EQ(first.green, second.green);
  EXPECT_EQ(first.blue, second.blue);
  // Determinism alone isn't enough -- the two calls could agree while both are
  // below the requested floor. Confirm the floor is actually met.
  EXPECT_LE(4.5F, contrastRatio(first, background));
}

TEST(StyleColorTests, EnforceContrastPicksTheEndpointThatReachesTheFloor)
{
  // Backgrounds between the true break-even (~0.179) and 0.5 are reachable from
  // black but not from white. Selecting by luminance distance picked white here
  // and silently returned a pair under the floor.
  const RgbColor background{.red = 130, .green = 130, .blue = 130};
  const RgbColor result{enforceContrast(RgbColor{.red = 128, .green = 128, .blue = 128}, background, 4.5F)};
  EXPECT_LE(4.5F, contrastRatio(result, background));
}
