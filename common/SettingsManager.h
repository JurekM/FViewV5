// SettingsManager.h
// Stateless settings file I/O operations

#pragma once

#include "Settings.h"
#include <filesystem>

namespace fview
{

/// @brief Stateless settings file loader/saver
/// @details Does not cache settings in memory. Each load() reads from disk.
/// Multiple instances can run concurrently - no shared state.
class SettingsManager
{
public:
  /// @brief Load settings from specified file path
  /// @param path File path to load settings from
  /// @return Settings object (defaults if file missing or invalid)
  /// @note Never throws - returns defaults on any error
  [[nodiscard]] static Settings load(const std::filesystem::path& path);

  /// @brief Save settings to specified file path
  /// @param settings Settings object to save
  /// @param path File path to save settings to
  /// @return true on success, false on failure
  /// @note Creates parent directories if needed
  [[nodiscard]] static bool save(const Settings& settings,
                                 const std::filesystem::path& path);

private:
  /// @brief Load and parse JSON from file
  /// @return JSON object if successful, nullopt on error
  [[nodiscard]] static std::optional<nlohmann::json> loadJson(
    const std::filesystem::path& path);

  /// @brief Write JSON to file
  /// @return true on success, false on failure
  [[nodiscard]] static bool saveJson(const nlohmann::json& jsn,
                                     const std::filesystem::path& path);
};

} // namespace fview
