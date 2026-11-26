#pragma once

#include <string>
#include <string_view>

#include "Utilities.h"

namespace fview::style
{

/// @brief Parse "#RRGGBB"; malformed input yields red so it is visible.
[[nodiscard]] RgbColor toRgb(std::string_view hexColor);

/// @brief Format as "#RRGGBB" with uppercase hex digits.
[[nodiscard]] std::string formatHexColor(RgbColor color);

/// @brief Composite `over` on top of `base`. Alpha is clamped to [0, 1].
[[nodiscard]] RgbColor blendOver(RgbColor base, RgbColor over, float alpha);

/// @brief WCAG relative luminance, 0.0 (black) to 1.0 (white).
[[nodiscard]] float relativeLuminance(RgbColor color);

/// @brief WCAG contrast ratio, 1.0 to 21.0. Order-independent.
[[nodiscard]] float contrastRatio(RgbColor first, RgbColor second);

/// @brief Nudge `foreground` away from `background` until the WCAG contrast ratio
///        reaches `minRatio`, or the search reaches black or white.
/// @details Deterministic: blends the foreground toward whichever endpoint (black or
///          white) actually yields the higher WCAG contrast ratio against the
///          background -- not simply the one furthest away in luminance, since the
///          ratio is asymmetric and the two endpoints' curves cross around a
///          background luminance of ~0.179, not 0.5 -- in fixed 1/64 steps, returning
///          the first step that satisfies the ratio. Protects legibility, not recognisability —
///          a composited foreground stays readable but may no longer read as, say,
///          "error red". Tune per-state alpha if that matters, not this function.
[[nodiscard]] RgbColor enforceContrast(RgbColor foreground, RgbColor background,
                                       float minRatio = 4.5F);

/// @brief A colour in CIE L*a*b* (D65 white), where distance approximates perceived difference.
struct LabColor
{
  float lightness{0.0F};  ///< L*, 0 (black) to 100 (white)
  float a{0.0F};          ///< green (-) to red (+)
  float b{0.0F};          ///< blue (-) to yellow (+)
};

[[nodiscard]] LabColor toLab(RgbColor color);

/// @brief CIE76 colour difference: the distance in L*a*b*. About 2.3 is the smallest step an
///        observer notices side by side; the scheme check asks for 10, a difference that reads
///        at a glance across a screen of lines.
[[nodiscard]] float deltaE(RgbColor first, RgbColor second);

/// @brief Colour vision, normal or one of the three dichromacies.
enum class Vision
{
  Normal,
  Protanopia,    ///< no long-wavelength (red) cones
  Deuteranopia,  ///< no medium-wavelength (green) cones: the most common
  Tritanopia,    ///< no short-wavelength (blue) cones: rare
};

/// @brief How @p color appears with @p vision, by the Machado, Oliveira and Fernandes (2009)
///        model at full severity, applied in linear RGB.
/// @details It is what the scheme check measures distinguishability under; black, white and
///          the greys stay where they are, since every cone sees them alike.
[[nodiscard]] RgbColor simulateVision(RgbColor color, Vision vision);

}  // namespace fview::style
