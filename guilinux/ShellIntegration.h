// ShellIntegration.h
// Desktop-entry registration — Qt counterpart of guiwin32/ShellIntegration.
//
// Windows writes an HKCU verb under Software\Classes\*\shell\FView so Explorer
// offers "Open with FView" for every file. The Linux equivalent is a .desktop
// entry in the user's application directory plus a MIME association, which is
// what a file manager reads to build its "Open With" list.
//
// Both functions are best-effort about refreshing the desktop database: a
// missing update-desktop-database is not a failure, it only means the file
// manager notices on its next rescan.

#pragma once

#include <filesystem>

namespace fview
{

/// Path of the .desktop file these functions write and remove:
/// $XDG_DATA_HOME/applications/fview.desktop, defaulting to
/// ~/.local/share/applications/fview.desktop.
[[nodiscard]] std::filesystem::path desktopEntryPath();

/// Write the desktop entry, pointing Exec at the running executable.
/// @returns true on success; logs and returns false otherwise.
[[nodiscard]] bool registerShellEntry();

/// Remove the desktop entry. Succeeds when the file is already absent, matching
/// the Win32 version's treatment of a missing key.
[[nodiscard]] bool unregisterShellEntry();

}  // namespace fview
