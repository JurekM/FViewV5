#pragma once

#include <cstdint>
#include <cstddef>
#include <string>
#include <windows.h>

/// @brief Parameters returned by ExportDialog::show() on success.
struct ExportParams
{
  std::string outputPath{};          ///< UTF-8 output file path
  uint64_t    startOffset{0};      ///< 0 = top of file
  uint64_t    bytesToProcess{0};   ///< 0 = no byte limit
  size_t      linesToProcess{0};   ///< 0 = no line limit
  bool        bookmarkedLines{false};  ///< only the bookmarked lines; the range above is unused
};

/// @brief Modal dialog for configuring a file export.
/// @details Static show() factory — same pattern as SettingsDialog.
class ExportDialog
{
public:
  /// @brief Show export dialog.
  /// @param parent         Parent window handle.
  /// @param currentFilePath UTF-16 path of the currently open file (used as dialog title hint).
  /// @param fileSize       Total file size in bytes.
  /// @param visibleOffset  Top-of-viewport byte offset (used for "From current position").
  /// @param selectionStart Start byte offset of current selection (0 if none).
  /// @param selectionBytes Byte count of current selection (0 if none).
  /// @param bookmarkCount  How many bookmarks there are ("Bookmarked lines" needs one).
  /// @param params         Populated on return when the user clicks OK.
  /// @return true if OK was pressed, false if cancelled.
  static bool show(HWND parent,
                   const std::wstring& currentFilePath,
                   uint64_t fileSize,
                   uint64_t visibleOffset,
                   uint64_t selectionStart,
                   uint64_t selectionBytes,
                   size_t bookmarkCount,
                   ExportParams& params);

private:
  ExportDialog(const std::wstring& currentFilePath,
               uint64_t fileSize,
               uint64_t visibleOffset,
               uint64_t selectionStart,
               uint64_t selectionBytes,
               size_t bookmarkCount,
               ExportParams& params);

  static INT_PTR CALLBACK dialogProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp);

  void onInitDialog(HWND hwnd);
  void onCommand(WPARAM wp, LPARAM lp);
  void onOK();
  void onCancel();
  void onBrowse();
  void updateRangeControls();

  HWND _hwnd{nullptr};

  const std::wstring& _currentFilePath;
  uint64_t            _fileSize{0};
  uint64_t            _visibleOffset{0};
  uint64_t            _selectionStart{0};
  uint64_t            _selectionBytes{0};
  size_t              _bookmarkCount{0};
  ExportParams&       _params;
};
