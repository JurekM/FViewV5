// RecentFiles.h
// The most-recently-used list policy, shared by both GUIs. Lifted out of
// guiwin32/MenuController (which keeps a forwarder under its original name) when
// the Qt GUI became the second consumer: dedupe, promote and cap are the same
// rules on every platform, and a second copy of them would drift.
//
// Menu construction stays platform-specific and stays out of here — this file
// owns the list, not its presentation.

#pragma once

#include <string>
#include <vector>

namespace fview
{

/// @brief How many paths are persisted in Settings::recentFiles.
/// @details Deliberately larger than any menu shows. Missing paths are dropped
///          when the user tries to open them, and the surplus then scrolls up
///          into the visible entries instead of the menu going short.
inline constexpr size_t MAX_SAVED_RECENT_FILES{20};

/// @brief Put `utf8Path` at the front of `recentFiles`, most-recent-first.
/// @details Re-opening a listed file promotes it rather than adding a second
///          entry — without that, repeatedly opening one file would evict every
///          other path through the cap. The list is truncated to
///          MAX_SAVED_RECENT_FILES.
void addRecentFile(std::vector<std::string>& recentFiles, const std::string& utf8Path);

}  // namespace fview
