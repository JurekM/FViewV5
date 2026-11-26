// SelectionController.h
// Encoding-templated text-selection drag/click state machine.
// Explicit char/wchar_t instantiations live at the bottom of
// SelectionController.cpp.

#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <utility>

#include "LineCache.h"
#include "SelectionState.h"

namespace fview
{

/// @brief Owns the text-selection drag/click state machine.
/// @details No window handles and no rendering: the caller translates mouse
/// events into content-space SelectionPoints (via the scroll model's hitTest)
/// before calling in, and applies the returned Effects (repaint / mouse
/// capture / current-line change) as platform calls. Timing and hit-metrics
/// for triple-click detection are injected through ClickEnvironment, so the
/// whole state machine is unit-testable (SelectionControllerTests.cpp).
template <typename CharT>
class SelectionControllerT
{
public:
  /// @brief Platform side effects the caller must apply after a call
  struct Effects
  {
    bool repaint{false};
    bool capture{false};                    // acquire mouse capture
    bool release{false};                    // release mouse capture
    std::optional<uint64_t> clickedLine{};  // plain click: the new "you are here" line
  };

  /// @brief Injected click environment (tick time, double-click time/metrics)
  struct ClickEnvironment
  {
    unsigned long tickNow{0};
    unsigned long doubleClickMs{0};
    int cxDoubleClick{0};
    int cyDoubleClick{0};
  };

  /// @brief Left button down at a resolved content point (Ctrl+click bookmark
  /// handling is the caller's job and must not reach here)
  Effects buttonDown(const SelectionPoint& point, bool shift, int mouseX, int mouseY,
                     const ClickEnvironment& env, const LineCacheT<CharT>& cache);

  /// @brief Mouse move; point may be invalid ({MAX_FILE_OFFSET, 0}) when the mouse
  /// is outside the rendered area
  Effects mouseMove(const SelectionPoint& point);

  /// @brief Left button up: commit the drag as selection text, or — if it selected
  /// nothing — treat it as a plain click (clear selection, report the clicked line,
  /// remember the point as the anchor for a following Shift+click)
  Effects buttonUp(const LineCacheT<CharT>& cache);

  /// @brief Double click: select the word under the point
  Effects doubleClick(const SelectionPoint& point, int mouseX, int mouseY,
                      unsigned long tickNow, const LineCacheT<CharT>& cache);

  /// @brief Select all text currently in the cache
  Effects selectAll(const LineCacheT<CharT>& cache);

  /// @brief Clear the selection if there is one (Escape)
  /// @return true if a selection existed (repaint needed)
  bool clearIfAny();

  /// @brief Unconditional reset (file open/close)
  void clear()
  {
    _selection.clear();
    _clickAnchor.reset();
  }

  [[nodiscard]] const SelectionStateT<CharT>& state() const
  {
    return _selection;
  }

  /// @brief Committed selection text (for clipboard)
  [[nodiscard]] const std::basic_string<CharT>& text() const
  {
    return _selection.text;
  }

  /// @brief Selection as a file byte range for export
  /// @return {startOffset, byteCount}; both 0 when there is no active selection
  [[nodiscard]] std::pair<uint64_t, uint64_t> byteRange(const LineCacheT<CharT>& cache) const;

private:
  SelectionStateT<CharT> _selection{};
  std::optional<SelectionPoint> _clickAnchor{};  // last plain click; Shift+click extends from it
  bool  _isDragging{false};
  unsigned long _lastDblClkTime{0};
  int   _lastDblClkX{0};
  int   _lastDblClkY{0};
};

}  // namespace fview
