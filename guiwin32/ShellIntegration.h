#pragma once
#include <windows.h>

namespace fview {

/// Write HKCU context-menu entry so Explorer shows "Open with FView" for all files.
/// Returns ERROR_SUCCESS on success, otherwise a Win32 error code.
LSTATUS registerShellEntry();

/// Remove the HKCU context-menu entry written by registerShellEntry().
/// Returns ERROR_SUCCESS on success (including key-not-found), otherwise a Win32 error code.
LSTATUS unregisterShellEntry();

} // namespace fview
