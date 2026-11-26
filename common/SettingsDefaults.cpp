#include "Settings.h"
#include <nlohmann/json.hpp>

namespace fview
{

Settings Settings::createDefaults()
{
  Settings settings;
  settings.version = 2;

  // The shipped display and page palettes, layer order and alphas all live with the
  // model itself -- there is nothing left to spell out per element here.
  settings.appearance = style::createDefaultAppearance();

  // Layout: the screen's arrangement and the sheet's. Everything either struct does not
  // name here is its own member initializer, which is where the defaults live now --
  // spelling them twice is how createDefaults() and the from_json fallbacks drift apart.
  settings.layout = LayoutSettings{};

  // Nothing to say about the printer until a tray is chosen: empty means the driver
  // decides, which is what a fresh install must do rather than naming someone else's tray.
  settings.printer = PrinterSettings{};

  // Default formatter (but no settings yet - will be populated on first use via round-trip)
  settings.autowrap = false;
  settings.defaultFormatter = "text";
  settings.formatting.clear();  // Start with empty map

  // No titles by default
  settings.titles.clear();

  return settings;
}

} // namespace fview
