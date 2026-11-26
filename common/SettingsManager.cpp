// SettingsManager.cpp
// Stateless settings file I/O implementation

#include "SettingsManager.h"
#include <fstream>
#include <spdlog/spdlog.h>

namespace fview
{

Settings SettingsManager::load(const std::filesystem::path& path)
{
  // Try to load JSON from file
  auto jsonOpt{loadJson(path)};
  if (!jsonOpt.has_value())
  {
    SPDLOG_INFO("Settings file not found or invalid: '{}', using defaults", path.string());
    return Settings::createDefaults();
  }

  SPDLOG_TRACE("Loaded JSON from settings file '{}': {}", path.string(), jsonOpt->dump(1));

  // Version gate: only version 2 documents are read. There is no migration from v1 and
  // deliberately so -- the style model it described no longer exists, so a partially
  // honoured v1 document would mean settings the user never chose. Discard it, use
  // defaults, and write version 2 on the next save.
  constexpr int SUPPORTED_VERSION{2};
  const nlohmann::json& document{jsonOpt.value()};
  // find() rather than operator[] or value(): operator[] would insert a null into the
  // document, and value() throws when the key exists with the wrong type -- which is
  // exactly one of the cases this gate has to reject quietly.
  const auto version{document.find("version")};
  if (version == document.end() || !version->is_number_integer() ||
      version->get<int>() != SUPPORTED_VERSION)
  {
    SPDLOG_WARN("Settings file '{}' is not version {}, using defaults", path.string(),
                SUPPORTED_VERSION);
    return Settings::createDefaults();
  }

  // Try to parse Settings from JSON
  try
  {
    Settings settings{Settings::fromJson(jsonOpt.value())};
    SPDLOG_INFO("Settings loaded successfully from: '{}'", path.string());
    return settings;
  }
  catch (const std::exception& ex)
  {
    SPDLOG_ERROR("Failed to parse settings from '{}': {}, using defaults", path.string(), ex.what());
    return Settings::createDefaults();
  }
}

bool SettingsManager::save(const Settings& settings, const std::filesystem::path& path)
{
  try
  {
    // Create parent directories if needed
    if (path.has_parent_path())
    {
      std::filesystem::create_directories(path.parent_path());
    }

    // This must be an assignment because otherwise nlohmann-json prior to 3.12
    // creates an incorrect value which cannot be read back.
    const nlohmann::json jsn = settings.toJson();

    // Write to file
    if (!saveJson(jsn, path))
    {
      SPDLOG_ERROR("Failed to write settings to: '{}'", path.string());
      return false;
    }

    SPDLOG_INFO("Settings saved successfully to: '{}'", path.string());
    return true;
  }
  catch (const std::exception& ex)
  {
    SPDLOG_ERROR("Failed to save settings to '{}': {}", path.string(), ex.what());
    return false;
  }
}

std::optional<nlohmann::json> SettingsManager::loadJson(const std::filesystem::path& path)
{
  try
  {
    // Check if file exists
    if (!std::filesystem::exists(path))
    {
      SPDLOG_DEBUG("Settings file does not exist: '{}'", path.string());
      return std::nullopt;
    }

    // Open file
    std::ifstream file(path);
    if (!file.is_open())
    {
      SPDLOG_WARN("Failed to open settings file: '{}'", path.string());
      return std::nullopt;
    }

    // Parse JSON
    nlohmann::json jsn;
    file >> jsn;

    return jsn;
  }
  catch (const std::exception& ex)
  {
    SPDLOG_ERROR("Failed to load JSON from '{}': {}", path.string(), ex.what());
    return std::nullopt;
  }
}

bool SettingsManager::saveJson(const nlohmann::json& jsn, const std::filesystem::path& path)
{
  try
  {
    // Open file for writing
    std::ofstream file(path);
    if (!file.is_open())
    {
      SPDLOG_DEBUG("Failed to open file for writing: '{}'", path.string());
      return false;
    }

    // Write JSON with indentation for readability
    file << jsn.dump(2);

    return true;
  }
  catch (const std::exception& ex)
  {
    SPDLOG_DEBUG("Failed to write JSON to '{}': {}", path.string(), ex.what());
    return false;
  }
}

} // namespace fview
