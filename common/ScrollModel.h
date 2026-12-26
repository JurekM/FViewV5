// ScrollModel.h
// Platform-agnostic scroll state machine extracted from the Windows GUI's
// VirtualScrollView.
//
// This is the piece of the viewport that is pure logic: offset-based vertical
// and horizontal scrolling, the resumable PageUp/LineUp walk-back, data-request
// construction, and hit testing. It talks only to LineCacheT and plain structs —
// no HWND, no Direct2D — so it is fully covered by ctest (ScrollModelTests.cpp)
// and reusable as-is by a future non-Windows GUI. The Windows-specific remainder
// (Direct2D drawing, Win32 scrollbar updates) lives in guiwin32/rendering/
// VirtualScrollView, which owns a ScrollModelT<wchar_t> and forwards to it.

#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "LineCache.h"
#include "ReadDirection.h"

namespace fview
{
// Forward declaration (Settings.h) for LayoutConfig conversions
struct DisplayLayout;

// Maximum representable file offset; used as a "no line / unset" sentinel
inline constexpr uint64_t MAX_FILE_OFFSET{0xFFFFFFFFFFFFFFFF};

// Margin constants (fixed sizes, not font-proportional). Shared by the model's
// hitTest() and the platform layer's text rendering so both agree on geometry.
// Device-independent units (DIP, 1/96 inch) on both platforms: Direct2D units on Windows,
// logical pixels on Qt. Each GUI converts to device pixels at its own boundary; nothing in
// the shared model ever sees a device pixel.
inline constexpr float TEXT_MARGIN_DIP{6.0F};     // Left/right margin for text area
inline constexpr float GUTTER_MARGIN_DIP{8.0F};   // Left/right margin for gutter (1 char ≈ 8px at default font)

/// @brief Layout configuration for the scroll viewport
/// @details Replaces hardcoded layout constants with configurable values
struct LayoutConfig
{
  bool showGutter{false};  // matches LayoutSettings; a renderer given no settings hides it
  float topMargin{5.0F};

  /// @brief Convert from fview::LayoutSettings (backend format)
  [[nodiscard]] static LayoutConfig fromSettings(const DisplayLayout& settings);

  /// @brief Convert to fview::LayoutSettings (backend format)
  [[nodiscard]] DisplayLayout toSettings() const;
};

/// A highlighted search match range within one displayed line.
struct MatchHighlight
{
  uint64_t lineOffset{0};   // matches LineDescriptor::fileOffset
  size_t   wcharStart{0};   // formatted-char index of match start within the line
  size_t   wcharLength{0};  // formatted-char count
  bool     isActive{false};     // true = current match (different color from other matches)
};

/// @brief Formatted file data request returned from render() and the scroll methods
/// @details
/// When more data is needed either bytes or lines will be non-zero.
/// The caller should request more data from the backend. If incompleteRender
/// is 'true', the caller should render again when more data is available.
struct MoreDataRequest
{
  uint64_t position{0};                           // File offset to start requesting data from
  size_t bytes{0};                                // Number of bytes to request, 0 = no limit
  size_t lines{0};                                // Number of lines to request, 0 = no limit
  size_t screenLines{0};                          // Advisory number of lines to prefetch for smooth scrolling
  ReadDirection direction{ReadDirection::Forward}; // Read direction
  bool incompleteRender{false};                   // 'true' if rendering could not complete due to lack of data
};

// Vertical scroll actions (WM_VSCROLL, WM_MOUSEWHEEL — or their platform equivalents)
enum class VScrollAction
{
  None,
  LineUp,
  LineDown,
  PageUp,
  PageDown,
  Top,
  Bottom,
  ThumbPosition,
  ThumbTrack,
  Position,
};

// Horizontal scroll actions (WM_HSCROLL, arrow keys)
enum class HScrollAction
{
  None,
  Left,           // Scroll left by count characters
  Right,          // Scroll right by count characters
  PageLeft,       // Scroll left by visible columns
  PageRight,      // Scroll right by visible columns
  Home,           // Scroll to column 0
  End,            // Scroll to end of longest visible line
  ThumbPosition,  // Scroll to specific position
  ThumbTrack,     // Tracking thumb drag
};

[[nodiscard]] std::string name(VScrollAction action);
[[nodiscard]] std::string name(HScrollAction action);

/// @brief How many lines a render walk can actually fit in the viewport.
/// @param viewportHeight Full viewport height in pixels.
/// @param lineHeight     Height of one rendered line; <= 0 is treated as "one line fits".
/// @param topMargin      Where the walk starts (RenderInfo::topMargin).
/// @param bandHeight     Height of a pinned band above the body (title lines), 0 if none.
/// @details **This is the only value `RenderInfo::linesVisible` may be set to, on either
/// platform.** Both renderers start their walk at `topMargin + bandHeight` and continue
/// while `yPos < viewportHeight`, so the budget is
/// `ceil((viewportHeight - topMargin - bandHeight) / lineHeight)`, floored at 1.
///
/// Getting this wrong in the *over* direction does not merely mis-size a data request: it
/// makes "viewport filled" unreachable, so `createDataRequest()` reports
/// `incompleteRender` forever, the caller re-requests lines it already holds, the cache hit
/// repaints, and the repaint spins — silently, since nothing logs an error. Computing
/// `ceil(viewportHeight / lineHeight)` and omitting `topMargin` hits exactly that at any
/// window height where `viewportHeight mod lineHeight <= topMargin` (linesVisible=44,
/// linesRendered=43, on a file whose lines were entirely cached): a busy CPU at idle and
/// an undraggable scrollbar.
///
/// It lives here, rather than in each renderer, because two copies of this arithmetic is
/// precisely how the platforms came to disagree — and because a pinned band must be
/// subtracted here *and* added to where the walk starts, one quantity on both sides of the
/// same equation.
[[nodiscard]] size_t visibleLineBudget(float viewportHeight, float lineHeight,
                                       float topMargin, float bandHeight = 0.0F);

struct RenderInfo
{
  uint64_t totalSize{0};          // Total file size
  uint64_t topOffset{0};          // File offset of top visible line
  uint64_t topNextOffset{0};      // Next byte after the top line.
  uint64_t bottomOffset{0};       // File offset of last line rendered
  uint64_t nextOffset{0};         // The next offset to render, may imply end of file
  // How many lines fit in the viewport. This must be EXACT — it is compared against
  // linesRendered to decide whether more data is needed, so an overestimate never
  // resolves and spins the repaint loop. Always set it from visibleLineBudget() above;
  // do not compute it at the call site.
  size_t linesVisible{0};
  size_t linesRendered{0};        // Number of lines actually drawn

  // Horizontal scroll state (character-based)
  size_t horizontalOffset{0};     // Current horizontal scroll position (characters)
  size_t maxSeenLineLength{0};    // Longest line seen in file (characters, never decreases)
  size_t visibleColumns{0};       // Characters that fit in text area

  float offsetGutterWidth{120.0F};
  float topMargin{5.0F};

  /// @brief Sync topNextOffset/bottomOffset/nextOffset to the current topOffset.
  /// Shared by verticalScroll()'s post-switch step and continuePendingScroll(),
  /// which updates topOffset outside of verticalScroll()'s own switch statement.
  void syncTrailingOffsets()
  {
    topNextOffset = topOffset;
    bottomOffset = topOffset;
    nextOffset = topOffset;
  }

  /// @brief The file range on screen, for LineCacheT::closeBatch(): from the top line to
  /// past the last one rendered -- or the top line alone, since a scroll resets nextOffset to
  /// topOffset until the next paint.
  [[nodiscard]] ByteRange visibleRange() const
  {
    return {.start = topOffset, .next = topOffset < nextOffset ? nextOffset : topOffset + 1};
  }

  [[nodiscard]] std::string toString() const;
};

/// @brief A single endpoint of a text selection, in content space.
/// @details lineOffset is the file byte offset of the line's first byte
///          (the key used by LineCacheT). charIndex is the 0-based character
///          position within that line's text (formatted-char units).
struct SelectionPoint
{
  uint64_t lineOffset{0};
  size_t   charIndex{0};

  bool operator==(const SelectionPoint& other) const
  {
    return lineOffset == other.lineOffset && charIndex == other.charIndex;
  }

  bool operator<(const SelectionPoint& other) const
  {
    return lineOffset < other.lineOffset ||
           (lineOffset == other.lineOffset && charIndex < other.charIndex);
  }

  bool operator<=(const SelectionPoint& other) const
  {
    return *this < other || *this == other;
  }
};

/// @brief What hitTest() answers for a point below the last line of text
/// @details A click there hits nothing — Ctrl+click must not bookmark the last line
/// from empty space. A drag there means "to the end", so the selection follows the
/// pointer down to the end of the last line.
enum class BelowText
{
  Invalid,      // {MAX_FILE_OFFSET, 0}
  LastLineEnd,  // the last line, charIndex = its length
};

/// @brief Offset-based scroll state machine over a LineCacheT
/// @details Templated on the cache's character type; explicit instantiations
/// for char and wchar_t live at the bottom of ScrollModel.cpp.
template <typename CharT>
class ScrollModelT
{
public:
  ScrollModelT() = delete;
  explicit ScrollModelT(LineCacheT<CharT>& lineCache)
    : _lineCache{lineCache}
  {}

  /// @brief Scroll the view vertically
  /// @param action One of the actions defined in VScrollAction
  /// @param count How many lines/pages to scroll (ignored for some actions)
  /// @param offset Only used for the Position action, file offset to scroll to.
  /// @return Information on what data to request next.
  /// @note count may be negative for line/page up actions. This means moving in the opposite direction.
  /// Normally mouse wheel operations send LineDown with negative count for wheel up.
  MoreDataRequest verticalScroll(VScrollAction action, int count, uint64_t offset);

  /// @brief Scroll the view horizontally
  /// @param action One of the actions defined in HScrollAction
  /// @param count How many characters to scroll (for Left/Right actions)
  /// @note Horizontal scrolling does not require data requests - it only affects rendering.
  void horizontalScroll(HScrollAction action, int count = 1);

  /// @brief Resume a backward (LineUp/PageUp) walk that ran out of cached lines.
  /// @details
  /// A LineUp/PageUp walk-back that exhausts the cache before satisfying its full
  /// line count issues a backward data request and remembers the unconsumed
  /// remainder. Once that data has been added to the cache (by the caller, after
  /// its async fetch completes), call this to continue the walk against the now-
  /// larger cache - otherwise topOffset would stay stuck wherever the original,
  /// data-starved walk gave up, and the fetched lines would never actually be
  /// shown until a further, separate scroll action happened to re-walk past them.
  /// @return An empty MoreDataRequest (lines==0 && bytes==0) if there was nothing
  /// pending, or if the walk is now fully satisfied. Otherwise indicates more
  /// backward data is still needed (rare - one fetch normally suffices).
  [[nodiscard]] MoreDataRequest continuePendingScroll();

  /// @brief Tell the model we are starting a new file
  /// @param fileSize File total size in bytes.
  /// @param offset Initial offset to display.
  /// @return MoreDataRequest indicating initial data to request.
  MoreDataRequest restart(uint64_t fileSize, uint64_t offset);

  /// @brief Update file size as it may have changed (for example, growing log files)
  void setFileSize(uint64_t fileSize);

  /// @brief Set the "you are here" line offset, highlighted across renders.
  /// Pass UINT64_MAX to clear.
  void setCurrentLine(uint64_t offset)
  {
    _currentLineOffset = offset;
  }

  [[nodiscard]] uint64_t getCurrentLine() const
  {
    return _currentLineOffset;
  }

  /// @brief Map viewport coordinates to a content-space SelectionPoint
  /// @param mouseX Client-area X (pixels)
  /// @param mouseY Client-area Y (pixels)
  /// @param lineHeight Rendered line height in pixels
  /// @param charWidth Rendered character width in pixels
  /// @param belowText What a point below the last line of text resolves to
  /// @return SelectionPoint at that position, or {UINT64_MAX, 0} if outside rendered area
  [[nodiscard]] SelectionPoint hitTest(float mouseX, float mouseY,
                                       float lineHeight, float charWidth,
                                       BelowText belowText = BelowText::Invalid) const;

  /// @brief Build the follow-up data request after a render pass
  /// @param lastLine Information about the last line rendered
  [[nodiscard]] MoreDataRequest createDataRequest(const LineInformation& lastLine) const;

  /// @brief Record whether the last render ran into end-of-file (set by the
  /// platform render layer after its line pass; drives PageUp sizing)
  void setEndOfFileInWindow(bool endOfFileInWindow)
  {
    _endOfFileInWindow = endOfFileInWindow;
  }

  /// @brief Set layout configuration
  void setLayout(const LayoutConfig& layout);

  /// The cache this model walks. A renderer asks for it here rather than taking a cache
  /// of its own, so it cannot draw one document while updating another's RenderInfo.
  [[nodiscard]] const LineCacheT<CharT>& cache() const
  {
    return _lineCache;
  }

  /// @brief Get current layout configuration
  [[nodiscard]] const LayoutConfig& getLayout() const
  {
    return _layout;
  }

  /// @brief Mutable render state, for the platform render layer only — it
  /// updates linesVisible/linesRendered/offset fields during each paint
  [[nodiscard]] RenderInfo& info()
  {
    return _renderInfo;
  }

  // Get rendering parameters (read-only)
  [[nodiscard]] const RenderInfo& getRenderInfo() const
  {
    return _renderInfo;
  }

private:
  /// @brief Walk topOffset backward through the cache by up to `count` lines.
  /// @details Stops early if the cache runs out (recording the unconsumed remainder
  /// in _pendingLineUpCount so continuePendingScroll() can finish later) or once the
  /// true start of the file is reached (fileOffset == 0 - nothing more to fetch).
  MoreDataRequest walkBackward(int count);

  // Line cache (shared with the platform view)
  LineCacheT<CharT>& _lineCache;

  uint64_t _currentLineOffset{MAX_FILE_OFFSET};  // "you are here" highlight; MAX = none

  // Rendering state (updated during scrolling and by the platform render layer)
  RenderInfo _renderInfo{};

  // True when the last line rendered (bottom of the current window, or wherever
  // rendering stopped) is the file's last line. Used by PageUp: when the current
  // window already runs into end-of-file, linesRendered reflects "how much fit
  // before hitting EOF", not "how much the user was looking at" — there's no
  // content below to protect against jumping past, so PageUp should scroll a
  // full page instead of the (possibly tiny) linesRendered count.
  bool _endOfFileInWindow{false};

  // Lines still owed by an in-progress LineUp/PageUp walk that ran out of cached
  // data before reaching its target; 0 = no walk pending. See continuePendingScroll().
  int _pendingLineUpCount{0};

  // Layout configuration (mutable)
  LayoutConfig _layout{};
};

}  // namespace fview
