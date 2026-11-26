// PrintLayout.h
// Page band arithmetic for printing — the part that is identical on every platform.
//
// Deliberately free of Qt and GDI types: the caller resolves device pixels and font
// metrics once per job and passes numbers in. That is what lets one implementation
// serve both GUIs, and what keeps this unit testable without a display.
//
// All PageLayout coordinates are RELATIVE TO THE PRINT AREA'S TOP-LEFT. A Qt caller
// painting from paintRect's corner translates by (0,0); a GDI caller would translate
// by its printable-area origin. Neither can mix coordinate spaces, because there is
// no absolute coordinate here to mix.

#pragma once

#include <cstddef>

#include "Settings.h"

namespace fview
{

/// Device-pixel inputs. The platform fills these; it is the only part that differs.
struct PageMetrics
{
  int printWidthPx{0};        ///< Qt: paintRect.width();  GDI: paper - margins
  int printHeightPx{0};
  int bodyLineHeightPx{0};    ///< body font line height, lineSpacing already applied
  int headerLineHeightPx{0};  ///< header font line height; footer uses it too
  int charWidthPx{1};
  int spacingPx{0};           ///< the 5 pt gap between furniture and body
};

/// The bands of one page, relative to the print area's top-left.
struct PageLayout
{
  int headerHeightPx{0};
  int footerHeightPx{0};
  int titleHeightPx{0};
  int bodyTopPx{0};          ///< y of the first body line
  int bodyHeightPx{0};
  int bodyBottomPx{0};       ///< body clip stops here
  int headerSeparatorY{0};   ///< 0 = absent
  int footerSeparatorY{0};   ///< 0 = absent
  int footerY{0};            ///< 0 = absent
  int linesPerPage{0};
  int charsPerLine{0};

  /// @brief Whether the body can hold at least one character of one line.
  /// @details Both print jobs refuse to start without it. A zero on either axis comes
  ///          from a font or driver reporting a zero metric, and neither degrades
  ///          gracefully: charsPerLine 0 became a wrap width of 1 (one character per line),
  ///          and linesPerPage 0 ended a page after every line on Windows.
  [[nodiscard]] bool hasRoomForText() const { return 0 < linesPerPage && 0 < charsPerLine; }
};

/// @brief Divide one page into its bands.
/// @param titleCount number of titles to reserve room for
[[nodiscard]] PageLayout computePageLayout(const PageMetrics& metrics,
                                           const SheetLayout& page,
                                           size_t titleCount);

/// @brief Width, in device pixels, of a rule or box drawn as a hairline.
/// @param dpiX horizontal device resolution; @param dpiY vertical. They differ on real
///        hardware — 240x216 is a classic dot-matrix mode — and a pen has one width for
///        both axes, so this returns a single figure that satisfies the rule on each.
/// @details **1/600 in, or one device dot, whichever is WIDER.** Two findings, one from
/// each end of the resolution range, and neither is guesswork:
///
///   * *1/600 in, not one pixel.* On a 1200 dpi laser whose hardware is 600 dpi — the
///     extra resolution synthesised — a one-pixel line is sub-hardware. The driver
///     manufactures it and what lands is a spread, blurred mark, measurably FATTER and
///     less sharp than the two-pixel line that is exactly one hardware dot (measured
///     on paper with a comb of widths). So the target is one hardware dot, and 1/600 in is the stand-in for a
///     figure the platform will not report.
///   * *…or one device dot, whichever is wider.* Below 600 dpi that flips: on a 120 dpi
///     dot-matrix printer 1/600 in rounds to nothing, and a line the device cannot place
///     does not print at all. There the finest available mark IS one dot.
///
/// Between them the rule is monotonic and has no special cases: ask for 1/600 in, and take
/// one dot when 1/600 in is finer than the device can draw. The max over the two axes then
/// keeps a box's horizontal strokes from vanishing on a device whose vertical resolution is
/// the coarser one — a measurement instrument may be a little heavy, but it may never be
/// invisible.
///
/// A non-positive resolution (a driver that will not say) yields one pixel.
[[nodiscard]] int hairlineWidthPixels(int dpiX, int dpiY);

}  // namespace fview
