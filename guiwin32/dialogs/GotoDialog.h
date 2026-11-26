#pragma once

#include <windows.h>
#include <cstdint>

/// @brief Shows the "Go to Offset" modal dialog.
/// @param hParent   Parent window handle
/// @param hInstance Application instance
/// @param fileSize  Current file size (shown as context in the dialog)
/// @param initial   Offset to pre-populate the edit field with
/// @param result    Receives the parsed offset when the user clicks OK
/// @return true if the user confirmed, false if cancelled
bool showGotoDialog(HWND hParent, HINSTANCE hInstance,
                    uint64_t fileSize, uint64_t initial,
                    uint64_t& result);
