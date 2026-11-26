// GotoDialog.h
// Modal "go to offset" dialog — Qt counterpart of guiwin32/dialogs/GotoDialog.
// Accepts decimal or 0x-prefixed hex (up to 24 characters); OK stays disabled
// while the field doesn't parse.

#pragma once

#include <cstdint>
#include <optional>

class QWidget;

/// Parse a goto offset with the shared parser (common/SizeParse.h) -- "4096", "1.5MB", "9G",
/// "0x1F40", "-4K" from the end -- resolved against @p fileSize. Windows' dialog does the same.
[[nodiscard]] bool parseGotoOffset(const char* text, uint64_t fileSize, uint64_t& out);

/// Show the modal dialog. Returns the accepted offset, or nullopt on cancel.
[[nodiscard]] std::optional<uint64_t> showGotoDialog(QWidget* parent, uint64_t fileSize,
                                                     uint64_t initialOffset);
