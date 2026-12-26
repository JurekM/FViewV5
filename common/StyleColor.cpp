#include "StyleColor.h"

#include <algorithm>
#include <array>
#include <cmath>

namespace fview::style
{

RgbColor toRgb(std::string_view hexColor)
{
  const auto parsed{parseHexColor(hexColor)};
  return parsed.has_value() ? parsed.value() : RgbColor{.red = 255, .green = 0, .blue = 0};
}

std::string formatHexColor(RgbColor color)
{
  constexpr std::array<char, 16> DIGITS{'0', '1', '2', '3', '4', '5', '6', '7',
                                        '8', '9', 'A', 'B', 'C', 'D', 'E', 'F'};
  std::string hex{"#______"};
  const std::array<unsigned char, 3> channels{color.red, color.green, color.blue};
  for (size_t idx{0}; idx < channels.size(); ++idx)
  {
    hex[1 + idx * 2] = DIGITS[channels[idx] / 16U];
    hex[2 + idx * 2] = DIGITS[channels[idx] % 16U];
  }
  return hex;
}

RgbColor blendOver(RgbColor base, RgbColor over, float alpha)
{
  const float a01{std::clamp(alpha, 0.0F, 1.0F)};
  auto mix{[a01](unsigned char baseValue, unsigned char overValue) -> unsigned char
    {
      const float value{static_cast<float>(baseValue) * (1.0F - a01) + static_cast<float>(overValue) * a01};
      return static_cast<unsigned char>(std::lround(std::clamp(value, 0.0F, 255.0F)));
    }};

  return RgbColor{.red = mix(base.red, over.red), .green = mix(base.green, over.green),
                  .blue = mix(base.blue, over.blue)};
}

float relativeLuminance(RgbColor color)
{
  auto linearize{[](unsigned char channel) -> float
    {
      const float clr{static_cast<float>(channel) / 255.0F};
      return clr <= 0.03928F ? clr / 12.92F : std::pow((clr + 0.055F) / 1.055F, 2.4F);
    }};

  return 0.2126F * linearize(color.red)
       + 0.7152F * linearize(color.green)
       + 0.0722F * linearize(color.blue);
}

float contrastRatio(RgbColor first, RgbColor second)
{
  const float lumFirst{relativeLuminance(first)};
  const float lumSecond{relativeLuminance(second)};
  const float lighter{std::max(lumFirst, lumSecond)};
  const float darker{std::min(lumFirst, lumSecond)};
  return (lighter + 0.05F) / (darker + 0.05F);
}

RgbColor enforceContrast(RgbColor foreground, RgbColor background, float minRatio)
{
  if (minRatio <= contrastRatio(foreground, background))
  {
    return foreground;
  }

  // Move toward whichever endpoint actually yields more contrast against the
  // background -- not merely the one further away in luminance. The WCAG ratio
  // is asymmetric: contrast against black is (Lbg + 0.05) / 0.05, contrast
  // against white is 1.05 / (Lbg + 0.05). Those two curves cross at
  // Lbg ~= 0.179, not at the luminance midpoint of 0.5, so for backgrounds
  // with luminance roughly between 0.179 and 0.5, picking by luminance
  // distance chooses white even though black reaches a higher ratio -- and
  // can silently return a pair below the requested floor when black would
  // have succeeded. Comparing the two ratios directly (both computed the same
  // deterministic way as the scan below) fixes that; ties prefer black.
  constexpr RgbColor BLACK{.red = 0, .green = 0, .blue = 0};
  constexpr RgbColor WHITE{.red = 255, .green = 255, .blue = 255};
  const float blackRatio{contrastRatio(BLACK, background)};
  const float whiteRatio{contrastRatio(WHITE, background)};
  const RgbColor target{whiteRatio <= blackRatio ? BLACK : WHITE};
  constexpr int STEPS{64};
  for (int step{1}; step <= STEPS; ++step)
  {
    const RgbColor candidate{blendOver(foreground, target,
                                       static_cast<float>(step) / static_cast<float>(STEPS))};
    if (minRatio <= contrastRatio(candidate, background))
    {
      return candidate;
    }
  }
  return target;
}

namespace
{

/// sRGB channel to linear light, by the IEC 61966-2-1 curve (threshold 0.04045, where
/// relativeLuminance() keeps WCAG 2.0's historical 0.03928; the two differ below one step
/// of 8-bit precision).
[[nodiscard]] float toLinear(unsigned char channel)
{
  const float value{static_cast<float>(channel) / 255.0F};
  return value <= 0.04045F ? value / 12.92F : std::pow((value + 0.055F) / 1.055F, 2.4F);
}

[[nodiscard]] unsigned char fromLinear(float value)
{
  const float clamped{std::clamp(value, 0.0F, 1.0F)};
  const float encoded{clamped <= 0.0031308F ? 12.92F * clamped
                                            : 1.055F * std::pow(clamped, 1.0F / 2.4F) - 0.055F};
  return static_cast<unsigned char>(std::lround(255.0F * encoded));
}

using Matrix3 = std::array<std::array<float, 3>, 3>;

}  // namespace

LabColor toLab(RgbColor color)
{
  const float red{toLinear(color.red)};
  const float green{toLinear(color.green)};
  const float blue{toLinear(color.blue)};

  // Linear sRGB to XYZ, normalised to the D65 white point.
  constexpr float WHITE_X{0.95047F};
  constexpr float WHITE_Z{1.08883F};
  const float x{(0.4124F * red + 0.3576F * green + 0.1805F * blue) / WHITE_X};
  const float y{0.2126F * red + 0.7152F * green + 0.0722F * blue};
  const float z{(0.0193F * red + 0.1192F * green + 0.9505F * blue) / WHITE_Z};

  const auto curve{[](float value)
                   {
                     constexpr float EPSILON{216.0F / 24389.0F};
                     constexpr float KAPPA{24389.0F / 27.0F};
                     return EPSILON < value ? std::cbrt(value) : (KAPPA * value + 16.0F) / 116.0F;
                   }};
  const float curveX{curve(x)};
  const float curveY{curve(y)};
  const float curveZ{curve(z)};
  return LabColor{.lightness = 116.0F * curveY - 16.0F, .a = 500.0F * (curveX - curveY), .b = 200.0F * (curveY - curveZ)};
}

float deltaE(RgbColor first, RgbColor second)
{
  const LabColor one{toLab(first)};
  const LabColor two{toLab(second)};
  const float deltaL{one.lightness - two.lightness};
  const float deltaA{one.a - two.a};
  const float deltaB{one.b - two.b};
  return std::sqrt(deltaL * deltaL + deltaA * deltaA + deltaB * deltaB);
}

RgbColor simulateVision(RgbColor color, Vision vision)
{
  // Machado, Oliveira and Fernandes, "A Physiologically-based Model for Simulation of Color
  // Vision Deficiency" (2009), severity 1.0. The published matrices act on linear RGB.
  constexpr Matrix3 PROTANOPIA{{{0.152286F, 1.052583F, -0.204868F},
                                {0.114503F, 0.786281F, 0.099216F},
                                {-0.003882F, -0.048116F, 1.051998F}}};
  constexpr Matrix3 DEUTERANOPIA{{{0.367322F, 0.860646F, -0.227968F},
                                  {0.280085F, 0.672501F, 0.047413F},
                                  {-0.011820F, 0.042940F, 0.968881F}}};
  constexpr Matrix3 TRITANOPIA{{{1.255528F, -0.076749F, -0.178779F},
                                {-0.078411F, 0.930809F, 0.147602F},
                                {0.004733F, 0.691367F, 0.303900F}}};

  const Matrix3* matrix{nullptr};
  switch (vision)
  {
  case Vision::Normal:       return color;
  case Vision::Protanopia:   matrix = &PROTANOPIA; break;
  case Vision::Deuteranopia: matrix = &DEUTERANOPIA; break;
  case Vision::Tritanopia:   matrix = &TRITANOPIA; break;
  }

  const std::array<float, 3> linear{toLinear(color.red), toLinear(color.green), toLinear(color.blue)};
  std::array<unsigned char, 3> out{};
  for (size_t row{0}; row < out.size(); ++row)
  {
    float sum{0.0F};
    for (size_t column{0}; column < linear.size(); ++column)
    {
      sum += (*matrix)[row][column] * linear[column];
    }
    out[row] = fromLinear(sum);
  }
  return RgbColor{.red = out[0], .green = out[1], .blue = out[2]};
}

}  // namespace fview::style
