#pragma once

#include <cstddef>
#include <vector>

#include "StyleModel.h"

namespace fview::style
{

/// @brief Resolve the final style for a line carrying zero or more states.
/// @details Three steps:
///          1. Start from the surface's text element.
///          2. Apply the line's type opaque: error, incomplete, or the title band.
///          3. Blend each active overlay over it in OVERLAY_ORDER, its text colour by its
///             text strength and its background by its background strength.
///          Bold and italic are the logical OR across everything applied. Every element and
///          strength slot exists by construction, so there is no missing-key case. This is
///          the single definition that replaces the per-platform blend formulas and match
///          highlights.
[[nodiscard]] ResolvedStyle compose(const Surface& surface, const StateSet& active);

/// @brief compose() without its last step, enforceContrast(): the colours the scheme itself
///        produces. For the scheme check (StyleCheck.h), which must see a foreground too close
///        to its background rather than the renderer's rescue of it. Nothing paints from this.
[[nodiscard]] ResolvedStyle composeRaw(const Surface& surface, const StateSet& active);

/// @brief The gutter's style, derived from the surface's text element.
/// @details The gutter is a diagnostic region, not a user-styled element. Both
///          renderers call this so no per-platform gutter literal exists to drift.
[[nodiscard]] ElementStyle deriveGutterStyle(const ElementStyle& text);

/// @brief The dead zone's style — the viewport past the end of the file.
/// @details A window region rather than a line state, so it derives from the text
///          element like the gutter does instead of joining StateSet. Both renderers
///          call this, so no per-platform literal survives to drift.
[[nodiscard]] ElementStyle deriveDeadZoneStyle(const ElementStyle& text);

/// @brief A highlighted character range within one line, in the renderer's character units.
struct MatchSpan
{
  size_t start{0};
  size_t length{0};
  bool   isActive{false};   // the current match, styled differently from the others
};

/// @brief The selected columns of one line, [start, start + length), in the renderer's
///        character units. Empty (length 0) when the selection does not reach the line.
struct SelectionSpan
{
  size_t start{0};
  size_t length{0};
};

/// @brief One uniformly styled stretch of a line.
struct StyleRun
{
  size_t        start{0};
  size_t        length{0};
  ResolvedStyle style{};
  /// The states `style` was composed from. Carried so a renderer that keys resources
  /// by StateSet -- the Win32 brush table does -- can index them directly instead of
  /// working out again which spans covered this run.
  StateSet      states{};
};

/// @brief Split a line into uniformly styled runs and compose each.
/// @details Line-level states (error, incomplete, title, bookmark, currentLine) hold
///          across every run; span states (searchMatch, searchMatchActive, selection) apply
///          only to the runs they cover. A line with no spans yields exactly one run, which
///          is the common case.
/// @param spans Need not be sorted; overlapping match spans are not supported — an active
///              span wins over an inactive one where they collide.
/// @param selection Sets its own bit, independently of the matches: a selection may cover a
///              match, and the two then compose together (a selected match).
[[nodiscard]] std::vector<StyleRun> composeRuns(const Surface& surface, StateSet lineStates,
                                                const std::vector<MatchSpan>& spans,
                                                size_t lineLength, SelectionSpan selection = {});

}  // namespace fview::style
