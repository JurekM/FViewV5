#pragma once

#include <windows.h>
#include <d2d1.h>
#include <dwrite.h>
#include <wil/com.h>
#include <string>
#include <vector>
#include <cstdint>
#include "DisplayStyle.h"
#include "LineCache.h"
#include "SelectionState.h"
#include <ScrollModel.h>  // common — portable scroll state machine (angle form skips this directory)
#include <Settings.h>     // common — fview::Title, for the pinned band

// Forward declarations
namespace fview
{
class BookmarkStore;
}

/// @brief Virtual scrolling viewport control — Windows platform layer
/// @details The scroll state machine (offset math, walk-back, data requests,
/// hit testing) lives in fview::ScrollModelT (common/ScrollModel.h) and is
/// shared with future non-Windows GUIs; this class owns the UTF-16 instance
/// and adds only what is Windows-specific: Direct2D/DirectWrite drawing and
/// Win32 scrollbar updates. The nested type aliases keep the original
/// VirtualScrollView::RenderInfo etc. spellings working at all call sites.
class VirtualScrollView
{
public:
  using LayoutConfig = fview::LayoutConfig;
  using MatchHighlight = fview::MatchHighlight;
  using MoreDataRequest = fview::MoreDataRequest;
  using RenderInfo = fview::RenderInfo;
  using VScrollAction = fview::VScrollAction;
  using HScrollAction = fview::HScrollAction;

  VirtualScrollView() = delete;
  VirtualScrollView(LineCache& lineCache);
  ~VirtualScrollView() = default;

  // Initialize view (stores HWND and owner for message posting)
  bool initialize(HWND renderHwnd);

  // Cleanup resources
  void cleanup();

  // Set viewport size (called on WM_SIZE)
  /// @brief Set the viewport size, in DIPs (the caller converts from the pixels WM_SIZE gives).
  void resize(float widthDips, float heightDips);

  // Render visible lines to render target
  // Uses DisplayStyle for all visual presentation
  /// @brief Draw the visible lines.
  /// @param renderTarget **ID2D1RenderTarget, not the Hwnd subtype.** The live view passes
  ///        an ID2D1HwndRenderTarget; the Display tab's preview passes an
  ///        ID2D1DCRenderTarget bound to an owner-drawn control's HDC. Nothing in here
  ///        needs the Hwnd-specific surface — the whole class only ever calls Clear,
  ///        FillRectangle, DrawText, DrawLine and the axis-aligned clip pair, all of which
  ///        are on the base interface. Widening the parameter is what lets the settings
  ///        preview be THIS renderer rather than a second one that looks like it.
  MoreDataRequest render(ID2D1RenderTarget& renderTarget,
                         const DisplayStyle& style,
                         const SelectionState& selection,
                         const fview::BookmarkStore& bookmarks,
                         const std::vector<MatchHighlight>& highlights = {});

  /// @brief Set the "you are here" line offset, highlighted across renders.
  /// Pass UINT64_MAX to clear.
  void setCurrentLine(uint64_t offset)
  {
    _model.setCurrentLine(offset);
  }

  /// @brief The lines pinned above the scrolling body, and whether to show them.
  /// @details Flattened to text here, once. Doing it here and again in MainWindow is how
  ///          two copies of one mapping come to disagree.
  void setTitles(const std::vector<fview::Title>& titles, bool show);

  /// @brief Resume a backward (LineUp/PageUp) walk that ran out of cached lines.
  /// See fview::ScrollModelT::continuePendingScroll() for the full contract.
  [[nodiscard]] MoreDataRequest continuePendingScroll()
  {
    return _model.continuePendingScroll();
  }

  /// @brief Map screen coordinates to a content-space SelectionPoint
  /// @param mouseX Client-area X, in DIPs (the caller converts from pixels)
  /// @param mouseY Client-area Y, in DIPs
  /// @param style Current display style (for lineHeight and charWidth)
  /// @return SelectionPoint at that position, or {UINT64_MAX, 0} if outside rendered area
  /// @brief Map screen coordinates to a content-space SelectionPoint.
  /// @details The pinned band is taken off mouseY first. ScrollModelT::hitTest() measures
  ///          from RenderInfo::topMargin, but the body is drawn from topMargin PLUS the
  ///          band, so without this a click lands one line lower per title shown — the
  ///          band's height divided by the line height, exactly. A click inside the band
  ///          itself then falls above topMargin and is correctly rejected: a pinned title
  ///          is not body text and should not be selectable as though it were.
  [[nodiscard]] SelectionPoint hitTest(float mouseX, float mouseY, const DisplayStyle& style,
                                       fview::BelowText belowText = fview::BelowText::Invalid)
  {
    float lineHeight{style.getLineHeight()};
    lineHeight = 0 < lineHeight ? lineHeight : 10.0F;
    return _model.hitTest(mouseX, mouseY - titleBandHeight(lineHeight), lineHeight,
                          style.getCharWidth(), belowText);
  }

  std::string name(VScrollAction action) const
  {
    return fview::name(action);
  }

  std::string name(HScrollAction action) const
  {
    return fview::name(action);
  }

  /// @brief Scroll the view vertically (see fview::ScrollModelT::verticalScroll)
  MoreDataRequest verticalScroll(VScrollAction action, int count, uint64_t offset)
  {
    return _model.verticalScroll(action, count, offset);
  }

  /// @brief Scroll the view horizontally
  /// @param action One of the actions defined in HScrollAction
  /// @param count How many characters to scroll (for Left/Right actions)
  /// @note Horizontal scrolling does not require data requests - it only affects rendering.
  void horizontalScroll(HScrollAction action, int count = 1)
  {
    _model.horizontalScroll(action, count);
    updateHorizontalScrollbar();
  }

  // Get rendering parameters (for testing)
  [[nodiscard]] RenderInfo getRenderInfo() const
  {
    return _model.getRenderInfo();
  }

  /// @brief Tell the view we are starting a new file
  /// @param path The file path (unused; kept for call-site compatibility).
  /// @param fileSize File total size in bytes.
  /// @param offset Initial offset to display.
  /// @return MoreDataRequest indicating initial data to request.
  MoreDataRequest restart(const std::wstring& path, uint64_t fileSize, uint64_t offset);

  /// @brief Update file size as it may have changed (for example, growing log files)
  /// @param fileSize
  void setFileSize(uint64_t fileSize)
  {
    _model.setFileSize(fileSize);
  }

  /// @brief Set layout configuration
  /// @param layout Layout configuration to apply
  void setLayout(const LayoutConfig& layout)
  {
    _model.setLayout(layout);
  }

  /// @brief Get current layout configuration
  /// @return Current layout settings
  [[nodiscard]] const LayoutConfig& getLayout() const
  {
    return _model.getLayout();
  }

private:
  // Update vertical scrollbar to reflect current position
  void updateVerticalScrollbar();

  // Update horizontal scrollbar to reflect current position
  void updateHorizontalScrollbar();

  /// @brief Shared per-render geometry, computed once and passed to rendering sub-passes
  struct ViewportGeometry
  {
    float lineHeight{0.0F};
    float charWidth{0.0F};
    float yMax{0.0F};
    float textClipLeft{0.0F};   ///< x where text clip region starts (right of gutter separator)
    float textLeft{0.0F};       ///< x where text starts (gutter + margin - horizontal scroll)
    D2D1_RECT_F textClipRect{}; ///< full-height clip rect applied around content text
    float viewportWidth{0.0F};
    float topMargin{0.0F};
  };

  /// @brief Render all visible lines: gutter offsets and line text (Pass 1)
  /// @return Information about the last line rendered, used to build the data request
  fview::LineInformation renderLines(ID2D1RenderTarget& renderTarget,
                                        const DisplayStyle& style,
                                        const ViewportGeometry& geom,
                                        const fview::BookmarkStore& bookmarks,
                                        const std::vector<MatchHighlight>& highlights,
                                        const SelectionState& selection);

  /// @brief Height the pinned title band occupies, including its separator rule.
  /// @details Zero when titles are hidden or empty. **This one figure is subtracted from
  ///          the line budget and added to where the render walk starts** — one quantity on
  ///          both sides of the same equation. Computing it twice is how the budget and the
  ///          walk drift apart, and a one-line disagreement there is not a cosmetic bug: it
  ///          makes "viewport filled" unreachable and spins a silent repaint loop. See
  ///          fview::visibleLineBudget().
  [[nodiscard]] float titleBandHeight(float lineHeight) const;

  /// @brief Draw the pinned band. Called before the body, so a long title cannot paint over
  ///        the first body line.
  void renderTitleBand(ID2D1RenderTarget& renderTarget, const DisplayStyle& style,
                       const ViewportGeometry& geom, float topMargin) const;

  HWND _hwndRender{nullptr};  // Window in which we are rendering data

  // Pinned title lines, already flattened to display text (see setTitles).
  std::vector<std::wstring> _titles{};
  bool _showTitles{false};

  // Line cache (shared with the portable model and ContentWindow)
  LineCache& _lineCache;

  // Portable scroll state machine (common/ScrollModel.h)
  fview::ScrollModelT<wchar_t> _model;  // from the constructor's cache

  // Viewport metrics (layout state only)
  float _viewportWidth{0.0F};    ///< DIPs
  float _viewportHeight{0.0F};   ///< DIPs

  // Scroll range mask
  static constexpr unsigned SCROLL_RANGE_MASK{0x7FFFFFFF};
};
