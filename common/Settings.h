#pragma once

#include <map>
#include <string>
#include <vector>
#include <nlohmann/json.hpp>

#include "StyleModel.h"

namespace fview
{

/// Page margins, in inches.
/// @details Kept where the sheet is described rather than under `printer`: they are the
///          most layout-affecting value in the set, they carry no device vocabulary, and
///          the stored margin IS the printed margin -- clamped at the dialog boundary
///          where the user can see it, never re-clamped at print time.
struct Margins
{
  float left{0.5F};
  float top{0.5F};
  float right{0.25F};
  float bottom{0.25F};

  auto operator<=>(const Margins&) const = default;
};

/// A running header or footer: whether it shows, and what it says.
/// @details The text lives here rather than on `appearance.page.furniture` because it is
///          content, not appearance -- "{filename}" is not part of how anything looks.
///          Furniture styles the band; this says what goes in it, which is the same split
///          the body already has.
struct BandText
{
  bool show{true};
  std::string text{};

  auto operator<=>(const BandText&) const = default;
};

/// The screen's arrangement.
/// @details At namespace scope rather than nested inside LayoutSettings, where it would
///          read better, because `common/ScrollModel.h` forward-declares it to avoid
///          pulling Settings.h (and nlohmann/json.hpp behind it) into a core display
///          header -- and a nested type cannot be forward-declared.
struct DisplayLayout
{
  bool showGutter{false};   // a diagnostic aid; off unless asked for
  // No gutter width: it is computed from the font (10 hex digits plus margins), so the
  // offset always fits at any zoom. A stored width was never drawn -- every paint replaced
  // it -- so there is none.
  int topMargin{5};
  bool showHorizontalScrollBar{true};
  /// Pin the titles above the scrolling body. Separate from `Page::showTitles`: one
  /// set of titles, two renderings, and wanting a heading on screen while you scroll is
  /// a different wish from wanting it repeated on every printed page.
  bool showTitles{false};

  auto operator<=>(const DisplayLayout&) const = default;
};

/// The sheet's arrangement.
/// @details Named for the sheet because `PageLayout` is taken by the computed band
///          geometry in `common/PrintLayout.h`; the settings key is still "page", which is
///          what pairs it with `appearance.page`. Namespace scope for the same reason as
///          DisplayLayout above, so the two stay symmetric.
struct SheetLayout
{
  Margins margins{};

  /// The sheet this document prints on. Empty means "whatever the driver offers", so a
  /// fresh install never forces A4 onto a Letter printer -- and a continuous-feed
  /// printer, which has no sheet size, simply leaves it empty and lets the driver's form
  /// govern. The value is the driver's own form name, which is device vocabulary and NOT
  /// portable between systems; the concept is, which is why it sits here rather than in
  /// PrinterSettings. Validation differs per platform: Windows scans DC_PAPERNAMES,
  /// Linux scans QPageSize::PageSizeId (Qt has key(id) but no inverse lookup).
  std::string size{};
  /// "portrait" | "landscape", the one page attribute whose spelling IS portable.
  /// Empty means the driver decides.
  std::string orientation{};

  BandText header{.show = true, .text = "{filename}"};
  BandText footer{.show = true, .text = "Page {page} of {pages}"};

  /// Repeat the captured titles above the body of every page. See Display::showTitles
  /// for why this is a second flag rather than the same one.
  bool showTitles{false};
  /// Faint outline of the print area on every page. Off by default: the print test page
  /// is the geometry tool. Edited on the Print tab.
  bool showPrintAreaBox{false};

  auto operator<=>(const SheetLayout&) const = default;
};

/// How each medium is arranged. The other axis is `style::Appearance`, which says how each
/// medium looks; both are split by medium the same way, so any setting is found by asking
/// which medium and then whether it is ink or arrangement.
struct LayoutSettings
{
  DisplayLayout display{};
  SheetLayout page{};

  auto operator<=>(const LayoutSettings&) const = default;
};

/// The attached machine.
/// @details Only values that change NOTHING about the printed page belong here -- that is
///          the rule the section is for, and it gives a reader something that predicts
///          behaviour: change something in `layout.page` and the page changes; change
///          something here and it does not. Paper source is the only member today:
///          checked, it reaches setPaperSource() and dmDefaultSource and never enters
///          computePageLayout(). Page size and orientation do the opposite, so they are
///          not here however much they feel like printer settings.
///
///          Thin at one key, and deliberately a bet on growth: the session DEVMODE already
///          carries duplex, quality and tray, none of them persisted, and this is where
///          they would land.
struct PrinterSettings
{
  /// The platform's own tray value, in decimal on Qt. Empty means the driver decides.
  /// Applied unvalidated on Linux -- QPrinter::supportedPaperSources() is Windows-only
  /// (qprinter.h:141) -- and checked against DC_BINS on Windows, which has the API.
  std::string source{};

  auto operator<=>(const PrinterSettings&) const = default;
};

// Formatting settings with type-suffixed options
struct FormattingSettings
{
  std::map<std::string, std::string> options{};  // "name:type" -> "value"
  // Note: formatterType is the map key in Settings::formatting, not stored here

  auto operator<=>(const FormattingSettings&) const = default;
};

/// One line printed above the body on every page.
/// @details A struct rather than a bare std::string so that
///          `std::vector<Title>` stays the type every print path already passes around.
///          Both print engines stack titles at fixed intervals, so there is no offset.
struct Title
{
  std::string text{};

  auto operator<=>(const Title&) const = default;
};

// Complete application settings
struct Settings
{
  int version{2};             // Settings file format version
  /// @brief Type and ink together, as everything that draws reads them.
  /// @details Persisted in two files: settings.json holds the type (each surface's font and
  ///          line spacing), the colours file the ink (ColorSchemes.h). toJson() writes the
  ///          type only, and fromJson() sets the ink to the FView scheme, so a colour can
  ///          reach this struct only through the colours file.
  style::Appearance appearance{};
  LayoutSettings layout{};
  bool autowrap{false};
  std::string defaultFormatter{"text"};
  std::map<std::string, FormattingSettings> formatting{};
  /// The titles printed above the body, captured from a selection via
  /// View > Save Selection as Titles. One set, not named sets: the group model this
  /// replaced was never reachable from any UI on either platform, so no user could hold data
  /// in it.
  std::vector<Title> titles{};
  std::vector<std::string> recentFiles{};  // UTF-8 paths, most-recent first, max ID_MRU_MAX
  PrinterSettings printer{};

  // JSON serialization
  [[nodiscard]] nlohmann::json toJson() const;
  [[nodiscard]] static Settings fromJson(const nlohmann::json& jsn);

  // Factory methods
  [[nodiscard]] static Settings createDefaults();

  auto operator<=>(const Settings&) const = default;
};

/// @brief The settings that change what the user sees, in one line for the startup log —
/// in place of the whole document, which runs to hundreds of lines and is logged at trace.
[[nodiscard]] std::string summarizeForLog(const Settings& settings);

/// @brief What Page Setup chose, in one line: size, orientation, margins (inches) and tray.
/// Shared so the "Page Setup:" line reads the same on both platforms.
[[nodiscard]] std::string summarizePageForLog(const SheetLayout& page, const PrinterSettings& printer);

// JSON serialization function declarations (for ADL)
// Appearance serializes through fview::style's own functions (StyleModel.h).
void to_json(nlohmann::json& jsn, const DisplayLayout& display);
void from_json(const nlohmann::json& jsn, DisplayLayout& display);

void to_json(nlohmann::json& jsn, const SheetLayout& page);
void from_json(const nlohmann::json& jsn, SheetLayout& page);

void to_json(nlohmann::json& jsn, const LayoutSettings& layout);
void from_json(const nlohmann::json& jsn, LayoutSettings& layout);

void to_json(nlohmann::json& jsn, const FormattingSettings& formatting);
void from_json(const nlohmann::json& jsn, FormattingSettings& formatting);

void to_json(nlohmann::json& jsn, const Title& line);
void from_json(const nlohmann::json& jsn, Title& line);

void to_json(nlohmann::json& jsn, const Margins& margins);
void from_json(const nlohmann::json& jsn, Margins& margins);

void to_json(nlohmann::json& jsn, const BandText& band);
void from_json(const nlohmann::json& jsn, BandText& band);

void to_json(nlohmann::json& jsn, const PrinterSettings& printer);
void from_json(const nlohmann::json& jsn, PrinterSettings& printer);

} // namespace fview
