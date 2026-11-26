#pragma once

#include <string>
#include <vector>

#include "StyleColor.h"
#include "StyleModel.h"

namespace fview::style
{

/// @file
/// @brief The scheme check: whether a display surface keeps text readable and keeps apart the
///        states a reader must tell apart, normally and under colour-vision deficiency.
/// @details For a report on any scheme, StyleCheckTests.ReportForASettingsFile prints
///          one when FVIEW_SCHEME_FILE names a settings file. Two rules shape what is
///          measured:
///          - Only combinations that can actually be drawn count (reachableStates()). Title is
///            a region painted on its own, never combined with anything, and error lines never
///            carry a match because Find skips them. Counting either would report failures no
///            screen can show.
///          - The dead zone and the gutter are not compared against the states: the end of the text gets its own rule line, and the gutter
///            is a separate column beside the text.

/// The text-contrast floor, WCAG AA for body text. The same number enforceContrast() uses.
inline constexpr float MIN_TEXT_CONTRAST{4.5F};

/// The smallest CIE76 difference at which two states read as different at a glance.
inline constexpr float MIN_STATE_DISTANCE{10.0F};

/// @brief Every combination of states a body line, or a run within one, can be drawn with.
/// @details A line type (plain, error or incomplete), bookmarked or not, current or not, and a
///          span: none, a match, the active match, the selection, or the selection over either
///          match. Error lines take no match, so only none or the selection: 56 in all.
[[nodiscard]] std::vector<StateSet> reachableStates();

/// Two combinations a reader must be able to tell apart.
struct StatePair
{
  StateSet first{};
  StateSet second{};
};

/// @brief The pairs that must look different.
/// @details A line state (bookmark, current line) added to a line with no span, since a line
///          state is read beside a span, not under it; a match or the active match added to
///          any line it can appear on, and the two against each other; the selection added to
///          every span, so selected never looks like unselected; and selected text, a selected
///          match and a selected active match against each other.
[[nodiscard]] std::vector<StatePair> mustDifferPairs();

/// @brief The pairs whose INK must differ: two line types under the same overlays.
/// @details Overlays speak in background and line types in ink, so a
///          line type stays recognisable whatever is laid over it only if its ink differs
///          from the others' under the same overlays. Error takes no match, so it is compared
///          only under the overlays both sides can carry.
[[nodiscard]] std::vector<StatePair> inkDifferPairs();

/// @brief "text", or the active states' persisted names joined by '+' in ElementId order:
///        "bookmark+currentLine". For test messages and the check's report.
[[nodiscard]] std::string describe(const StateSet& states);

struct ContrastFinding
{
  StateSet states{};
  float ratio{0.0F};
};

struct PairFinding
{
  StatePair pair{};
  Vision vision{Vision::Normal};
  float distance{0.0F};  ///< CIE76, between the two composed backgrounds (inks, in `inks`)
};

/// The title band against a neighbour it is drawn beside.
struct RegionFinding
{
  std::string against{};  ///< "text" or "currentLine"
  float distance{0.0F};
};

/// What a surface fails. Empty everywhere means it passes.
struct SchemeReport
{
  std::vector<ContrastFinding> contrast{};
  std::vector<PairFinding> pairs{};
  std::vector<PairFinding> inks{};
  std::vector<RegionFinding> regions{};

  /// The pair failures under one kind of vision.
  [[nodiscard]] std::vector<PairFinding> pairsFor(Vision vision) const;
  /// The ink failures under one kind of vision.
  [[nodiscard]] std::vector<PairFinding> inksFor(Vision vision) const;
};

/// @brief Measure @p surface. Colours are composed without enforceContrast()
///        (composeRaw()), so a scheme that leans on the renderer to rescue its text is reported.
[[nodiscard]] SchemeReport checkScheme(const Surface& surface);

}  // namespace fview::style
