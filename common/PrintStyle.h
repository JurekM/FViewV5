// PrintStyle.h
// Which colour and weight a printed line gets. One decision point per kind of run,
// deliberately, so a change to where print styles come from changes these three
// functions and no painter.
//
// They still resolve elements themselves rather than calling compose(). Adopting
// composition is a change to how pages LOOK -- it brings layer blending and
// enforceContrast() against paper white -- so it belongs in its own step with its own
// test print, not folded into a settings reorganisation.

#pragma once

#include "FormattedData.h"
#include "StyleModel.h"
#include "Utilities.h"

namespace fview
{

/// How one run of printed text looks.
struct PrintRunStyle
{
  RgbColor colour{};
  bool bold{false};
  bool italic{false};
};

/// @brief One element's run style, resolved from the surface it lives on.
/// @details The surface's own font weight and slant are the base an element overrides: a
///          bold element on a bold font is still bold, and an element asking for neither
///          inherits what the font already has. Public because the painters build one font
///          and one colour per element up front rather than per line, and they must agree
///          with pickPrintStyle() about what each element looks like.
[[nodiscard]] PrintRunStyle elementStyle(const style::Surface& surface,
                                         style::ElementId element);

/// @brief Style for a body line.
/// @details Precedence is error > incomplete > bookmark > body, matching
///          guiwin32/jobs/PrintJob.cpp renderPageLine(). A malformed colour in the
///          settings file yields red, so it is visible rather than silently black.
/// @param body `appearance.page.body`.
[[nodiscard]] PrintRunStyle pickPrintStyle(const LineInformation& info,
                                           bool isBookmarked,
                                           const style::Surface& body);

/// @brief Style for a title. @param body `appearance.page.body`.
[[nodiscard]] PrintRunStyle titleStyle(const style::Surface& body);

/// @brief Style for header and footer text.
/// @param furniture `appearance.page.furniture`, the surface that styles the band.
[[nodiscard]] PrintRunStyle headerStyle(const style::Surface& furniture);

}  // namespace fview
