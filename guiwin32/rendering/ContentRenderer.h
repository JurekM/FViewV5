#pragma once

#include <windows.h>
#include <d2d1.h>
#include <dwrite.h>
#include <wil/com.h>
#include <vector>

#include "DisplayStyle.h"
#include "VirtualScrollView.h"
#include "SelectionState.h"

namespace fview
{
class BookmarkStore;
}

/// @brief Owns the Direct2D/DirectWrite device resources and the per-frame draw
/// pass.
/// @details This is the piece a non-Windows GUI replaces wholesale: everything
/// else ContentWindow coordinates (cache, scroll model, selection, search) is
/// platform-neutral state, while this class is pure D2D. Device loss
/// (D2DERR_RECREATE_TARGET) is reported through RenderResult so the caller can
/// schedule a repaint; resources are lazily (re)created on the next render.
class ContentRenderer
{
public:
  /// @brief Create the D2D/DWrite factories (before the window exists)
  bool initialize();

  /// @brief Bind to the window the HWND render target draws into
  void setWindow(HWND hwnd)
  {
    _hwnd = hwnd;
  }

  /// @brief Create the render target and the style's device resources
  void createDeviceResources(DisplayStyle& style);

  /// @brief Release the render target and the style's device resources
  void discardDeviceResources(DisplayStyle& style);

  /// @brief Resize the render target (WM_SIZE)
  void resize(int width, int height);


  struct RenderResult
  {
    bool rendered{false};                 // false = device resources unavailable this frame
    bool deviceLost{false};               // target must be recreated; caller schedules repaint
    fview::MoreDataRequest more{};        // scroll view's follow-up data request (valid when rendered)
  };

  /// @brief Draw one frame: device management, BeginDraw/Clear, the scroll
  /// view's line/selection passes, EndDraw with device-loss handling
  RenderResult render(VirtualScrollView& view, DisplayStyle& style,
                      const SelectionState& selection,
                      const fview::BookmarkStore& bookmarks,
                      const std::vector<fview::MatchHighlight>& highlights);

private:
  HWND _hwnd{nullptr};

  // Direct2D resources
  wil::com_ptr<ID2D1Factory> _d2dFactory{};
  wil::com_ptr<ID2D1HwndRenderTarget> _renderTarget{};

  // DirectWrite resources
  wil::com_ptr<IDWriteFactory> _writeFactory{};
};
