#pragma once

#include <windows.h>
#include <string>

#include <StatusBarText.h>  // common: the parts and everything they say

/// @brief Owns the main window's status bar: creation, part layout, and text updates.
/// @details Extracted from MainWindow. What the parts say -- their order, their
/// text, the widest text each can show, the messages -- is fview's (common/StatusBarText.h),
/// shared with the Linux GUI; this class only creates the parts, measures and draws. It
/// holds no application state: every update() receives a fresh fview::StatusData.
class StatusBarController
{
public:
  /// @brief Create the status bar as a child of hwndParent
  /// @return true on success
  bool create(HINSTANCE hInstance, HWND hwndParent);

  [[nodiscard]] HWND getHwnd() const
  {
    return _hwndStatusBar;
  }

  /// @brief Reflow the bar after the parent resized (WM_SIZE) and recompute part widths
  void onParentResize();

  /// @brief Current status bar height in pixels (0 if not created)
  [[nodiscard]] int getHeight() const;

  /// @brief Set the free-form message text in the leftmost part
  void setMessage(const std::wstring& message);

  /// @brief Refresh every fixed part
  void update(const fview::StatusData& data);

  /// @brief Width of UTF-8 text in the status bar's font, in pixels
  [[nodiscard]] int textWidth(const std::string& text) const;

  /// @brief Room for text in the message part now, in pixels -- what a message is fitted to
  [[nodiscard]] int messageWidth() const;

private:
  void updateParts();

  HWND _hwndStatusBar{nullptr};
  HWND _hwndParent{nullptr};
};
