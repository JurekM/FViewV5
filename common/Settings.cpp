#include "Settings.h"
#include "ColorSchemes.h"
#include "JsonRead.h"
#include "Manager.h"
#include <nlohmann/json.hpp>
#include <cstdio>
#include <string>

using json = nlohmann::json;

namespace fview
{

void to_json(json& jsn, const Margins& margins)
{
  jsn = json{{"top", margins.top}, {"bottom", margins.bottom},
             {"left", margins.left}, {"right", margins.right}};
}

void from_json(const json& jsn, Margins& margins)
{
  // Fall back to Margins{}'s own member initializers rather than repeating literals, so a
  // missing key can never drift from createDefaults().
  static const Margins DEFAULTS{};
  margins = DEFAULTS;
  detail::readIfValid(jsn, "top",    margins.top);
  detail::readIfValid(jsn, "bottom", margins.bottom);
  detail::readIfValid(jsn, "left",   margins.left);
  detail::readIfValid(jsn, "right",  margins.right);
}

void to_json(json& jsn, const BandText& band)
{
  jsn = json{{"show", band.show}, {"text", band.text}};
}

void from_json(const json& jsn, BandText& band)
{
  detail::readIfValid(jsn, "show", band.show);
  detail::readIfValid(jsn, "text", band.text);
}

void to_json(json& jsn, const DisplayLayout& display)
{
  jsn = json{
    {"showGutter", display.showGutter},
    {"showTitles", display.showTitles},
    {"topMargin", display.topMargin},
    {"showHorizontalScrollBar", display.showHorizontalScrollBar}
  };
}

void from_json(const json& jsn, DisplayLayout& display)
{
  // readIfValid throughout this file: a wrong-typed value is ignored, never thrown -- see
  // common/JsonRead.h for why one throw used to cost the whole settings file.
  detail::readIfValid(jsn, "showGutter", display.showGutter);
  detail::readIfValid(jsn, "showTitles", display.showTitles);
  detail::readIfValid(jsn, "topMargin", display.topMargin);
  detail::readIfValid(jsn, "showHorizontalScrollBar", display.showHorizontalScrollBar);
}

void to_json(json& jsn, const SheetLayout& page)
{
  jsn = json{
    {"margins", page.margins},
    {"size", page.size},
    {"orientation", page.orientation},
    {"header", page.header},
    {"footer", page.footer},
    {"showTitles", page.showTitles},
    {"showPrintAreaBox", page.showPrintAreaBox}
  };
}

void from_json(const json& jsn, SheetLayout& page)
{
  // Nested blocks overlay rather than replace: readIfValid decodes into a copy SEEDED from
  // the target, so a partial "margins" or "header" block leaves the fields it omits alone.
  // (value() would default-construct a fresh T -- same reasoning as Surface's reader.)
  detail::readIfValid(jsn, "margins", page.margins);
  detail::readIfValid(jsn, "size", page.size);
  detail::readIfValid(jsn, "orientation", page.orientation);
  detail::readIfValid(jsn, "header", page.header);
  detail::readIfValid(jsn, "footer", page.footer);
  detail::readIfValid(jsn, "showTitles", page.showTitles);
  detail::readIfValid(jsn, "showPrintAreaBox", page.showPrintAreaBox);
}

void to_json(json& jsn, const LayoutSettings& layout)
{
  jsn = json{{"display", layout.display}, {"page", layout.page}};
}

void from_json(const json& jsn, LayoutSettings& layout)
{
  detail::readIfValid(jsn, "display", layout.display);
  detail::readIfValid(jsn, "page", layout.page);
}

void to_json(json& jsn, const PrinterSettings& printer)
{
  jsn = json{{"source", printer.source}};
}

void from_json(const json& jsn, PrinterSettings& printer)
{
  detail::readIfValid(jsn, "source", printer.source);
}

// Helper: Convert FormattingSettings to/from JSON
void to_json(json& jsn, const FormattingSettings& formatting)
{
  jsn = formatting.options;  // Directly serialize options map
}

void from_json(const json& jsn, FormattingSettings& formatting)
{
  // Load options as map<string, string>
  if (jsn.is_object())
  {
    formatting.options = jsn.get<std::map<std::string, std::string>>();
  }
  else
  {
    formatting.options.clear();
  }
}

// Helper: Convert Title to/from JSON
void to_json(json& jsn, const Title& line)
{
  jsn = json{{"text", line.text}};
}

void from_json(const json& jsn, Title& line)
{
  line.text.clear();
  detail::readIfValid(jsn, "text", line.text);
}

namespace
{

/// One surface's type: what settings.json keeps of it. Its colours are the colours file's.
json surfaceType(const style::Surface& surface)
{
  return json{{"font", surface.font}, {"lineSpacing", surface.lineSpacing}};
}

/// The appearance as settings.json holds it: type only, in the same shape as before, so the
/// colours file and this one read as two halves of one document.
json appearanceType(const style::Appearance& appearance)
{
  return json{{"display", {{"body", surfaceType(appearance.display.body)}}},
              {"page", {{"body", surfaceType(appearance.page.body)},
                        {"furniture", surfaceType(appearance.page.furniture)}}}};
}

}  // namespace

// Settings::toJson
json Settings::toJson() const
{
  json jsn{
    {"version", version},
    {"appearance", appearanceType(appearance)},
    {"layout", layout},
    {"titles", titles},
    {"autowrap", autowrap},
    {"defaultFormatter", defaultFormatter},
    {"formatting", formatting},
    {"recentFiles", recentFiles},
    {"printer", printer}
  };

  return jsn;
}

// Settings::fromJson
Settings Settings::fromJson(const json& jsn)
{
  Settings settings;

  settings.version = 2;
  settings.autowrap = false;
  settings.defaultFormatter = "text";
  detail::readIfValid(jsn, "version", settings.version);
  detail::readIfValid(jsn, "autowrap", settings.autowrap);
  detail::readIfValid(jsn, "defaultFormatter", settings.defaultFormatter);
  // A value this build cannot honour degrades to the default rather than being applied
  // blindly: a settings file is not portable between systems. An unknown
  // formatter otherwise fails every open, on every later launch.
  if (!Manager::createFormatter(settings.defaultFormatter))
  {
    settings.defaultFormatter = "text";
  }


  // Each section starts from its default and is overlaid by readIfValid, so a malformed
  // section -- "recentFiles": [1, 2], "titles": "x" -- falls back ALONE instead of
  // throwing, which SettingsManager::load() used to turn into "discard the whole file".
  // from_json(Appearance&) seeds the shipped defaults itself; seeding here as well covers
  // the absent key.
  settings.appearance = style::createDefaultAppearance();
  detail::readIfValid(jsn, "appearance", settings.appearance);
  // Colours come from the colours file alone (loadColorsInto()). Colours found in
  // settings.json are not read, and vanish on the next save.
  adoptColors(style::createDefaultAppearance(), settings.appearance);

  settings.layout = LayoutSettings{};
  detail::readIfValid(jsn, "layout", settings.layout);

  settings.formatting = std::map<std::string, FormattingSettings>{};
  detail::readIfValid(jsn, "formatting", settings.formatting);

  // An old document's "titleGroups" is not read: it is a shape this version does not have.
  settings.titles = std::vector<Title>{};
  detail::readIfValid(jsn, "titles", settings.titles);

  detail::readIfValid(jsn, "recentFiles", settings.recentFiles);
  detail::readIfValid(jsn, "printer", settings.printer);

  return settings;
}

// Settings::createDefaults - Implementation in SettingsDefaults.cpp

namespace
{
/// The default formatter's saved options, "name:type=value" separated by spaces; the
/// formatter fills in defaults for any it lacks (the display's own line shows those).
std::string formatterOptions(const Settings& settings)
{
  const auto found{settings.formatting.find(settings.defaultFormatter)};
  if (found == settings.formatting.end() || found->second.options.empty())
  {
    return "defaults";
  }
  std::string text{};
  for (const auto& [key, value] : found->second.options)
  {
    text += (text.empty() ? "" : " ") + key + "=" + value;
  }
  return text;
}
}  // namespace

std::string summarizeForLog(const Settings& settings)
{
  const auto& body{settings.appearance.display.body};
  const auto& display{settings.layout.display};
  auto onOff = [](bool value) { return value ? "on" : "off"; };
  char size[16]{};
  std::snprintf(size, sizeof(size), "%.1f", static_cast<double>(body.font.size));
  char spacing[16]{};
  std::snprintf(spacing, sizeof(spacing), "%.2f", static_cast<double>(body.lineSpacing));
  return std::string{"formatter="} + settings.defaultFormatter
         + " autowrap=" + onOff(settings.autowrap)
         + " gutter=" + onOff(display.showGutter)
         + " titles=" + onOff(display.showTitles) + " (" + std::to_string(settings.titles.size()) + ")"
         + " font='" + (body.font.family.empty() ? "automatic" : body.font.family) + "' " + size + "pt"
         + " weight=" + std::to_string(body.font.weight)
         + " lineSpacing=" + spacing
         + " recentFiles=" + std::to_string(settings.recentFiles.size())
         + "; " + settings.defaultFormatter + " options: " + formatterOptions(settings);
}

std::string summarizePageForLog(const SheetLayout& page, const PrinterSettings& printer)
{
  char margins[96]{};
  std::snprintf(margins, sizeof(margins), "L=%.2f T=%.2f R=%.2f B=%.2f",
                static_cast<double>(page.margins.left), static_cast<double>(page.margins.top),
                static_cast<double>(page.margins.right), static_cast<double>(page.margins.bottom));
  auto orDefault = [](const std::string& value) { return value.empty() ? std::string{"default"} : value; };
  return "size=" + orDefault(page.size) + " orientation=" + orDefault(page.orientation)
         + " margins(in) " + margins + " source=" + orDefault(printer.source);
}

} // namespace fview
