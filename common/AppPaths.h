// AppPaths.h
// Shared resolver for the settings, bookmarks and colours file locations — the one
// place in common/ with a platform #ifdef (in the .cpp). Release builds:
// Windows %APPDATA%\FView\...; Linux $XDG_CONFIG_HOME/fview/... falling back
// to ~/.config/fview/.... Debug builds (both platforms): ./debug-fview.json,
// ./debug-fview.txt and ./debug-colors.json in the current directory.
//
// Directories are NOT created here — SettingsManager::save() creates parent
// directories on first write.

#pragma once

#include <filesystem>
#include <functional>
#include <optional>
#include <string>

namespace fview
{

struct AppPaths
{
  std::filesystem::path settingsFile{};   // settings.json
  std::filesystem::path bookmarksFile{};  // bookmarks.txt
  /// colors.json: the current colours, beside settings.json (ColorSchemes.h). Named schemes
  /// are the .colors files in the same folder.
  std::filesystem::path colorsFile{};
};

/// @brief Resolve the platform's settings/bookmarks file paths (see above).
[[nodiscard]] AppPaths getAppPaths();

/// @brief Environment lookup: returns the variable's value or nullopt when unset.
using EnvLookup = std::function<std::optional<std::string>(const char*)>;

/// @brief The XDG config-directory logic with an injected environment, so it
/// is testable on every platform: $XDG_CONFIG_HOME/fview, else
/// $HOME/.config/fview, else empty (caller falls back to local files).
/// An empty variable counts as unset, per the XDG base-directory spec.
[[nodiscard]] std::filesystem::path configDirectory(const EnvLookup& getEnv);

}  // namespace fview
