// AppPaths.cpp
// Settings/bookmarks path resolution. The Windows branch was moved verbatim
// from guiwin32/WinMain.cpp getSettingsPath().

#include "AppPaths.h"

#include <cstdlib>
#include <spdlog/spdlog.h>

#ifdef _WIN32
#include <windows.h>
#include <shlobj.h>
#endif

namespace fview
{

std::filesystem::path configDirectory(const EnvLookup& getEnv)
{
  if (auto xdg{getEnv("XDG_CONFIG_HOME")}; xdg.has_value() && !xdg->empty())
  {
    return std::filesystem::path{*xdg} / "fview";
  }
  if (auto home{getEnv("HOME")}; home.has_value() && !home->empty())
  {
    return std::filesystem::path{*home} / ".config" / "fview";
  }
  return {};
}

AppPaths getAppPaths()
{
  // Fall-back values double as the debug-build and no-known-folder answers:
  // plain file names resolve in the current directory.
  AppPaths paths{.settingsFile = std::filesystem::path{"settings.json"},
                 .bookmarksFile = std::filesystem::path{"bookmarks.txt"},
                 .colorsFile = std::filesystem::path{"colors.json"}};

#ifndef NDEBUG
  // For debug builds we use files in the current directory. NDEBUG is the one
  // debug signal every toolchain here sets consistently (same test as
  // Manager.h's chunk size): MSVC Debug defines _DEBUG but GCC Debug defines
  // nothing, so testing DEBUG/_DEBUG silently gave Linux Debug builds the
  // release XDG paths.
  paths.settingsFile = std::filesystem::path{"debug-fview.json"};
  paths.bookmarksFile = std::filesystem::path{"debug-fview.txt"};
  paths.colorsFile = std::filesystem::path{"debug-colors.json"};
#elif defined(_WIN32)
  // Windows: %APPDATA%\FView\settings.json
  // Always return the canonical AppData path even if the file does not exist yet;
  // SettingsManager::save creates parent directories on first write.
  wchar_t* appDataPath{nullptr};
  if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_RoamingAppData, 0, nullptr, &appDataPath)))
  {
    paths.settingsFile = std::filesystem::path{appDataPath} / L"FView" / L"settings.json";
    paths.bookmarksFile = std::filesystem::path{appDataPath} / L"FView" / L"bookmarks.txt";
    paths.colorsFile = std::filesystem::path{appDataPath} / L"FView" / L"colors.json";
    CoTaskMemFree(appDataPath);
    SPDLOG_DEBUG("Using settings path=[{}]", paths.settingsFile.string());
  }
  else
  {
    // SHGetKnownFolderPath failed (unusual) — fall back to a local file so settings
    // are still persisted rather than dropped silently.
    auto lastError{GetLastError()};
    SPDLOG_WARN("SHGetKnownFolderPath failed with error={} (0x{:X}), falling back to local settings.json",
                lastError, lastError);
  }
#else
  // Linux: XDG base directories, falling back to the current directory when
  // neither XDG_CONFIG_HOME nor HOME is set (containers, odd service setups).
  const auto directory{configDirectory([](const char* name) -> std::optional<std::string>
                                       {
                                         const char* value{std::getenv(name)};
                                         if (value == nullptr)
                                         {
                                           return std::nullopt;
                                         }
                                         return std::string{value};
                                       })};
  if (!directory.empty())
  {
    paths.settingsFile = directory / "settings.json";
    paths.bookmarksFile = directory / "bookmarks.txt";
    paths.colorsFile = directory / "colors.json";
    SPDLOG_DEBUG("Using settings path=[{}]", paths.settingsFile.string());
  }
  else
  {
    SPDLOG_WARN("Neither XDG_CONFIG_HOME nor HOME is set, falling back to local settings.json");
  }
#endif

  return paths;
}

}  // namespace fview
