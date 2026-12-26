// ColorSchemes.cpp

#include "ColorSchemes.h"

#include <algorithm>
#include <cctype>
#include <fstream>
#include <system_error>

#include <spdlog/spdlog.h>

#include "Settings.h"
#include "Utilities.h"

namespace fview
{

namespace
{

using nlohmann::json;
using style::Appearance;
using style::ElementId;
using style::Surface;

[[nodiscard]] json surfaceColors(const Surface& surface)
{
  json elements = json::object();
  for (size_t index{0}; index < style::ELEMENT_COUNT; ++index)
  {
    elements[style::nameOf(static_cast<ElementId>(index))] = surface.elements[index];
  }
  return json{{"elements", elements}, {"layers", surface.layers}};
}

/// Reads one surface's colours strictly: a present key of the wrong type, or a value that does
/// not parse, is a rejection and says where. An unknown key is not read at all.
class StrictReader
{
public:
  explicit StrictReader(std::string& problem) : _problem{problem} {}

  [[nodiscard]] bool surface(const json& jsn, const std::string& where, Surface& target)
  {
    if (!jsn.is_object())
    {
      return reject(where, "is not an object");
    }
    if (const auto elements{jsn.find("elements")}; elements != jsn.end())
    {
      if (!elements->is_object())
      {
        return reject(where + ".elements", "is not an object");
      }
      for (const auto& [name, value] : elements->items())
      {
        if (const auto element{style::elementFromName(name)}; element)
        {
          if (!this->element(value, where + ".elements." + name, style::styleFor(target, *element)))
          {
            return false;
          }
        }
      }
    }
    if (const auto layers{jsn.find("layers")}; layers != jsn.end())
    {
      if (!layers->is_object())
      {
        return reject(where + ".layers", "is not an object");
      }
      return strengths(*layers, where + ".layers", "textAlpha", target.layers.textAlpha)
             && strengths(*layers, where + ".layers", "backgroundAlpha", target.layers.backgroundAlpha);
    }
    return true;
  }

private:
  [[nodiscard]] bool reject(const std::string& where, const std::string& what)
  {
    _problem = where + " " + what;
    return false;
  }

  [[nodiscard]] bool element(const json& jsn, const std::string& where, style::ElementStyle& target)
  {
    if (!jsn.is_object())
    {
      return reject(where, "is not an object");
    }
    return colour(jsn, where, "foreground", target.foreground)
           && colour(jsn, where, "background", target.background)
           && flag(jsn, where, "bold", target.bold)
           && flag(jsn, where, "italic", target.italic);
  }

  [[nodiscard]] bool colour(const json& jsn, const std::string& where, const char* key, std::string& target)
  {
    const auto value{jsn.find(key)};
    if (value == jsn.end())
    {
      return true;
    }
    if (!value->is_string() || !parseHexColor(value->get<std::string>()))
    {
      return reject(where + "." + key, "is not a colour (#RRGGBB): " + value->dump());
    }
    target = value->get<std::string>();
    return true;
  }

  [[nodiscard]] bool flag(const json& jsn, const std::string& where, const char* key, bool& target)
  {
    const auto value{jsn.find(key)};
    if (value == jsn.end())
    {
      return true;
    }
    if (!value->is_boolean())
    {
      return reject(where + "." + key, "is not true or false: " + value->dump());
    }
    target = value->get<bool>();
    return true;
  }

  [[nodiscard]] bool strengths(const json& jsn, const std::string& where, const char* key,
                               std::array<float, style::ELEMENT_COUNT>& target)
  {
    const auto table{jsn.find(key)};
    if (table == jsn.end())
    {
      return true;
    }
    if (!table->is_object())
    {
      return reject(where + "." + key, "is not an object");
    }
    for (const auto& [name, value] : table->items())
    {
      const auto element{style::elementFromName(name)};
      if (!element || !style::isOverlay(*element))
      {
        continue;
      }
      if (!value.is_number() || value.get<double>() < 0.0 || 1.0 < value.get<double>())
      {
        return reject(where + "." + key + "." + name, "is not a strength from 0 to 1: " + value.dump());
      }
      target[static_cast<size_t>(*element)] = value.get<float>();
    }
    return true;
  }

  std::string& _problem;
};

/// The object at @p key, or nullptr when it is absent. Present and not an object is a rejection.
[[nodiscard]] bool child(const json& jsn, const char* key, const std::string& where, const json*& found,
                         std::string& problem)
{
  found = nullptr;
  const auto value{jsn.find(key)};
  if (value == jsn.end())
  {
    return true;
  }
  if (!value->is_object())
  {
    problem = where + key + " is not an object";
    return false;
  }
  found = &*value;
  return true;
}

void copyColors(const Surface& from, Surface& into)
{
  into.elements = from.elements;
  into.layers = from.layers;
}

[[nodiscard]] bool sameSurfaceColors(const Surface& one, const Surface& two)
{
  return one.elements == two.elements && one.layers == two.layers;
}

[[nodiscard]] std::string lowered(std::string text)
{
  std::transform(text.begin(), text.end(), text.begin(),
                 [](unsigned char character) { return static_cast<char>(std::tolower(character)); });
  return text;
}

}  // namespace

json colorsToJson(const Appearance& appearance)
{
  return json{{"display", {{"body", surfaceColors(appearance.display.body)}}},
              {"page", {{"body", surfaceColors(appearance.page.body)},
                        {"furniture", surfaceColors(appearance.page.furniture)}}}};
}

std::optional<Appearance> colorsFromJson(const json& jsn, std::string& problem)
{
  if (!jsn.is_object())
  {
    problem = "the file is not a JSON object";
    return std::nullopt;
  }
  Appearance colors{style::createDefaultAppearance()};
  StrictReader reader{problem};

  const json* display{nullptr};
  const json* page{nullptr};
  if (!child(jsn, "display", "", display, problem) || !child(jsn, "page", "", page, problem))
  {
    return std::nullopt;
  }
  if (display != nullptr)
  {
    if (const auto body{display->find("body")};
        body != display->end() && !reader.surface(*body, "display.body", colors.display.body))
    {
      return std::nullopt;
    }
  }
  if (page != nullptr)
  {
    if (const auto body{page->find("body")};
        body != page->end() && !reader.surface(*body, "page.body", colors.page.body))
    {
      return std::nullopt;
    }
    if (const auto furniture{page->find("furniture")};
        furniture != page->end() && !reader.surface(*furniture, "page.furniture", colors.page.furniture))
    {
      return std::nullopt;
    }
  }
  return colors;
}

void adoptColors(const Appearance& from, Appearance& into)
{
  copyColors(from.display.body, into.display.body);
  copyColors(from.page.body, into.page.body);
  copyColors(from.page.furniture, into.page.furniture);
}

bool sameColors(const Appearance& one, const Appearance& two)
{
  return sameSurfaceColors(one.display.body, two.display.body)
         && sameSurfaceColors(one.page.body, two.page.body)
         && sameSurfaceColors(one.page.furniture, two.page.furniture);
}

ColorsRead readColors(const std::filesystem::path& path)
{
  ColorsRead read{};
  std::error_code error{};
  if (!std::filesystem::exists(path, error))
  {
    SPDLOG_INFO("Colors: no file at '{}', using the FView scheme", path.string());
    return read;
  }
  read.outcome = ColorsRead::Outcome::Rejected;
  try
  {
    std::ifstream file{path};
    if (!file.is_open())
    {
      read.problem = "cannot be opened";
    }
    else if (const auto colors{colorsFromJson(json::parse(file), read.problem)}; colors)
    {
      read.outcome = ColorsRead::Outcome::Loaded;
      read.colors = *colors;
    }
  }
  catch (const std::exception& ex)
  {
    // json::parse() names the line and column, which is what a hand editor needs.
    read.problem = ex.what();
  }
  if (read.outcome == ColorsRead::Outcome::Loaded)
  {
    SPDLOG_INFO("Colors loaded from '{}'", path.string());
  }
  else
  {
    SPDLOG_WARN("Colors not loaded from '{}': {}", path.string(), read.problem);
  }
  return read;
}

bool writeColors(const Appearance& appearance, const std::filesystem::path& path)
{
  try
  {
    if (path.has_parent_path())
    {
      std::filesystem::create_directories(path.parent_path());
    }
    std::ofstream file{path};
    if (!file.is_open())
    {
      SPDLOG_ERROR("Colors not saved: cannot write '{}'", path.string());
      return false;
    }
    file << colorsToJson(appearance).dump(2);
    SPDLOG_INFO("Colors saved to '{}'", path.string());
    return true;
  }
  catch (const std::exception& ex)
  {
    SPDLOG_ERROR("Colors not saved to '{}': {}", path.string(), ex.what());
    return false;
  }
}

std::string loadColorsInto(Settings& settings, const std::filesystem::path& path)
{
  const ColorsRead read{readColors(path)};
  adoptColors(read.colors, settings.appearance);
  if (read.outcome != ColorsRead::Outcome::Rejected)
  {
    return {};
  }
  return "Colors not loaded: " + path.filename().string() + ": " + read.problem
         + "; using the FView scheme";
}

std::vector<SchemeChoice> availableSchemes(const std::filesystem::path& folder)
{
  std::vector<SchemeChoice> choices{};
  for (const style::BuiltInScheme scheme : style::BUILT_IN_SCHEMES)
  {
    choices.push_back(SchemeChoice{.builtIn = scheme, .file = {}, .name = style::nameOf(scheme)});
  }

  std::vector<SchemeChoice> files{};
  std::error_code error{};
  for (std::filesystem::directory_iterator entry{folder, error}, end{}; !error && entry != end;
       entry.increment(error))
  {
    const std::filesystem::path& path{entry->path()};
    // Its own error code: one entry that cannot be examined must not end the listing.
    std::error_code entryError{};
    if (entry->is_regular_file(entryError) && lowered(path.extension().string()) == SCHEME_EXTENSION)
    {
      files.push_back(SchemeChoice{.builtIn = std::nullopt, .file = path, .name = path.stem().string()});
    }
  }
  if (error)
  {
    SPDLOG_DEBUG("Color schemes: cannot list '{}': {}", folder.string(), error.message());
  }
  std::sort(files.begin(), files.end(), [](const SchemeChoice& one, const SchemeChoice& two)
            { return lowered(one.name) < lowered(two.name); });
  choices.insert(choices.end(), files.begin(), files.end());
  return choices;
}

std::filesystem::path schemeFolder(const std::filesystem::path& colorsFile)
{
  // Debug's ./debug-colors.json has no parent: the current folder, as for the file itself.
  return colorsFile.has_parent_path() ? colorsFile.parent_path() : std::filesystem::path{"."};
}

std::string schemeLabel(const SchemeChoice& choice)
{
  if (!choice.builtIn)
  {
    return choice.name;
  }
  return choice.name + (*choice.builtIn == style::BuiltInScheme::FView ? " (built-in, default)" : " (built-in)");
}

ColorsRead readScheme(const SchemeChoice& choice)
{
  if (!choice.builtIn)
  {
    return readColors(choice.file);
  }
  SPDLOG_INFO("Colors: the built-in {} scheme", choice.name);
  return ColorsRead{.outcome = ColorsRead::Outcome::Loaded,
                    .colors = style::builtInAppearance(*choice.builtIn),
                    .problem = {}};
}

std::string schemeNotLoadedText(const SchemeChoice& choice, const ColorsRead& read)
{
  return "Color scheme '" + choice.name + "' not loaded: " + read.problem;
}

}  // namespace fview
