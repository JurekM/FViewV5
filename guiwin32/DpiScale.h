#pragma once

#include <windows.h>

#include <cmath>

/// @brief Every unit conversion the GUI makes at a given DPI, in one place.
/// @details The window is the only source of the DPI: code asks DpiScale::of(hwnd) at the moment it draws or
///          lays out, and nothing stores or forwards a DPI -- a stored value goes stale on a
///          scaling change or a move between monitors, a value read at use cannot.
///
///          Three units meet here, and each call names the one it returns:
///          - **device pixels** -- what Win32 hands over (WM_SIZE, mouse messages) and GDI
///            draws in;
///          - **96-DPI design pixels** ("_96" constants) -- a size chosen at 100% scaling,
///            which px() scales to the window;
///          - **DIPs** (1/96 inch) -- Direct2D's units, and the shared scroll model's
///            (common/ScrollModel.h's _DIP constants).
///          The conversions are pure arithmetic, tested in tests/DpiScaleTests.cpp.
struct DpiScale
{
  UINT dpi{USER_DEFAULT_SCREEN_DPI};

  /// @brief The DPI @p hwnd is displayed at now.
  /// @details GetDpiForWindow returns 0 for a handle that is not a window; that one case
  ///          falls back to 96 so every conversion stays finite.
  [[nodiscard]] static DpiScale of(HWND hwnd)
  {
    const UINT current{hwnd != nullptr ? GetDpiForWindow(hwnd) : 0U};
    return DpiScale{current != 0 ? current : USER_DEFAULT_SCREEN_DPI};
  }

  /// @brief The session's DPI -- the one exception to asking the window.
  /// @details For the common dialogs only. ChooseFontW reads and writes LOGFONT heights at
  ///          the DPI the session started with, not the window's: at 200% after starting at
  ///          100%, a stored 11 pt would open as 22. Anything
  ///          this process draws itself asks DpiScale::of(hwnd).
  [[nodiscard]] static DpiScale system()
  {
    return DpiScale{GetDpiForSystem()};
  }

  /// @brief 96-DPI design pixels -> device pixels, rounded as MulDiv rounds.
  [[nodiscard]] int px(int px96) const
  {
    return MulDiv(px96, static_cast<int>(dpi), USER_DEFAULT_SCREEN_DPI);
  }

  /// @brief Device pixels -> DIPs (Direct2D units).
  [[nodiscard]] float dips(int px) const
  {
    return static_cast<float>(px) * static_cast<float>(USER_DEFAULT_SCREEN_DPI)
           / static_cast<float>(dpi);
  }

  /// @brief DIPs -> device pixels, unrounded: for measures that stay fractional, such as a
  ///        character width compared with a mouse movement.
  [[nodiscard]] float pixels(float dips) const
  {
    return dips * static_cast<float>(dpi) / static_cast<float>(USER_DEFAULT_SCREEN_DPI);
  }

  /// @brief Points -> LOGFONT::lfHeight: negative, so GDI matches the character height.
  [[nodiscard]] int fontHeight(float points) const
  {
    return -static_cast<int>(std::lround(static_cast<double>(points) * dpi / POINTS_PER_INCH));
  }

  /// @brief LOGFONT::lfHeight -> whole points, rounded as MulDiv rounds -- the inverse the
  ///        font dialogs need, so a stored size survives ChooseFontW unchanged.
  [[nodiscard]] float points(LONG lfHeight) const
  {
    return static_cast<float>(MulDiv(-lfHeight, POINTS_PER_INCH, static_cast<int>(dpi)));
  }

private:
  static constexpr int POINTS_PER_INCH{72};
};
