// PrintTestPage.h
// The content of the print test page — the instrument that answers "can I shrink my
// margins?" on real paper. Pure string arithmetic: the numbers come from the platform,
// the words and the columns are decided here, and nothing in this file paints.
//
// Numbering is the point, not decoration. One number per PHYSICAL line means the last
// number on the page must equal linesPerPage: if it sits above the footer band the
// geometry is right, and if it is clipped or overlaps the separator it is not. That is
// the off-by-one detector a page of prose cannot be.

#pragma once

#include <string>
#include <vector>

#include "Settings.h"

namespace fview
{

/// The numbers the legend prints. The platform gathers them from its own printer; where
/// the boxes show POSITION, these show VALUE — two hairlines 0.05" apart merge into one
/// line, two table rows do not.
struct TestPageFacts
{
  int dpi{0};
  int paperWidthPx{0};
  int paperHeightPx{0};
  int printWidthPx{0};
  int printHeightPx{0};
  Margins requested{};  ///< inches, what the settings asked for
  Margins minimum{};    ///< inches, the driver's unprintable border
  Margins effective{};  ///< inches, what the page layout settled on
  int linesPerPage{0};
  int charsPerLine{0};

  /// Width the two measurement boxes were drawn at, in device pixels. Reported in the
  /// legend so every experimental sheet is self-labelling: line weight is being tuned by
  /// eye against real paper, and a stack of sheets that do not say what drew them is a
  /// stack of sheets nobody can order.
  int boxLinePixels{0};

  /// Width of the header/footer separator rules and the print-area outline, device pixels.
  /// Printed beside the box width so one sheet compares two line weights directly.
  int ruleLinePixels{0};
};

/// @brief What the two boxes mean, then the numbers behind them.
/// @details Caption rows first, so the page explains itself without this document.
[[nodiscard]] std::vector<std::string> testPageLegend(const TestPageFacts& facts);

/// @brief Exactly @p linesPerPage numbered body lines, each at most @p charsPerLine wide.
/// @details Line 1 is a ruler over the absolute columns, so its last mark lands on the last
///          printable column. @p legend is placed as a block in the vertical centre, where
///          nothing that goes wrong at the edges can eat it. Everything else is lorem
///          ipsum, for realistic texture beside the boxes.
/// @returns empty if either dimension is not positive — there is no page to describe.
/// @param reservedTailLines lines at the FOOT of the page left textless for the platform to
///        draw into — the line-width comb lives there. They are still numbered, because the
///        last number on the page must keep equalling linesPerPage: reserving space must not
///        cost the off-by-one detector the numbering exists to provide.
[[nodiscard]] std::vector<std::string> testPageBody(int charsPerLine, int linesPerPage,
                                                    const std::vector<std::string>& legend,
                                                    int reservedTailLines);

}  // namespace fview
