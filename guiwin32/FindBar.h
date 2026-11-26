#pragma once

#include <windows.h>
#include <string>

/// @brief Thin wrapper around the IDD_FIND_BAR child dialog.
///
/// Docked at the bottom of MainWindow.  The bar is hidden by default.
/// show() / hide() make it visible; focusEdit() moves keyboard focus to
/// the search edit.
///
/// The Previous / Next / Mark All / Close buttons post WM_COMMAND with
/// ID_EDIT_FIND_PREV / _NEXT / _MARK_ALL / _CLOSE to the parent window, the same
/// commands Shift+F3 / F3 / Escape reach, so MainWindow handles a click and a key
/// on one path. Their tooltips name those keys.
class FindBar
{
public:
  FindBar() = default;
  ~FindBar();

  // Non-copyable, non-movable (owns an HWND)
  FindBar(const FindBar&)            = delete;
  FindBar& operator=(const FindBar&) = delete;
  FindBar(FindBar&&)                 = delete;
  FindBar& operator=(FindBar&&)      = delete;

  /// @brief Create the child dialog.
  /// @param hInstance  Application instance handle.
  /// @param hwndParent Parent window that will receive WM_COMMAND notifications.
  /// @return true on success.
  [[nodiscard]] bool create(HINSTANCE hInstance, HWND hwndParent);

  /// @return The dialog HWND, or nullptr before create().
  [[nodiscard]] HWND getHwnd() const { return _hwnd; }

  /// @return true if the bar is currently visible.
  [[nodiscard]] bool isVisible() const;

  /// @brief The bar's height in pixels at its current DPI: the template's height in dialog
  ///        units, mapped through the bar's own font.
  /// @details Not GetWindowRect. After a DPI change Windows rescales a child dialog's
  ///          controls but not the child window, so its old height read back clipped the
  ///          grown controls' bottom third.
  [[nodiscard]] int preferredHeight() const;

  /// Make the bar visible (ShowWindow SW_SHOW).
  void show();

  /// Hide the bar (ShowWindow SW_HIDE).
  void hide();

  /// Move keyboard focus to the search edit and select all text.
  void focusEdit();

  /// @return Current text in the search edit box (UTF-16).
  [[nodiscard]] std::wstring getQuery() const;

  /// @return true if the "Match case" checkbox is checked.
  [[nodiscard]] bool isCaseSensitive() const;

  /// @brief A search runs: Stop is the one control enabled. Not running: the reverse, and
  ///        the progress field is emptied.
  void setRunning(bool running);

  /// @brief The progress field's text: "42%", or empty.
  void setProgress(const std::wstring& text);
  /// @brief Fill the bar as the command line's --find and --match-case ask.
  void setSearch(const std::wstring& query, bool caseSensitive);

  /// @brief Flip "Match case", as its Alt+C mnemonic does while focus is in the bar.
  void toggleMatchCase();


private:
  static INT_PTR CALLBACK dialogProc(HWND hwnd, UINT msg,
                                     WPARAM wParam, LPARAM lParam);

  HWND _hwnd{nullptr};
};
