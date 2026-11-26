// ExportDialog.h
// Modal "export to file" dialog — Qt counterpart of guiwin32/dialogs/ExportDialog.
// Four range modes, matching guiwin32/dialogs/ExportDialog.rc: entire file, from
// the current position, the selection, or the bookmarked lines.

#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>

class QString;
class QWidget;

/// What the user chose. Mirrors guiwin32's ExportParams, including the byte and
/// line limits: no range mode sets them today, but fview::ExportConfig honours
/// them and a future custom-range mode would fill them in.
struct ExportParams
{
  std::string outputPath{};       ///< UTF-8 output path
  uint64_t    startOffset{0};     ///< 0 = top of file
  uint64_t    bytesToProcess{0};  ///< 0 = no byte limit
  size_t      linesToProcess{0};  ///< 0 = no line limit
  bool        bookmarkedLines{false};  ///< only the bookmarked lines; the range above is unused
};

/// Show the modal dialog.
/// @param currentFilePath  the open file, used to seed the save dialog's directory
/// @param visibleOffset    top-of-viewport offset; "from current position" is
///                         disabled when it is 0, since it would mean "entire file"
/// @param selectionStart   selection start, meaningful only when selectionBytes != 0
/// @param selectionBytes   selection length; 0 disables the "selection" mode
/// @param bookmarkCount    how many bookmarks there are; 0 disables "bookmarked lines"
/// @returns the chosen parameters, or nullopt on cancel.
[[nodiscard]] std::optional<ExportParams> showExportDialog(QWidget* parent,
                                                           const QString& currentFilePath,
                                                           uint64_t visibleOffset,
                                                           uint64_t selectionStart,
                                                           uint64_t selectionBytes,
                                                           size_t bookmarkCount);
