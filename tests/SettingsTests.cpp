#include <gtest/gtest.h>
#include "Settings.h"
#include <nlohmann/json.hpp>

using namespace fview;
using json = nlohmann::json;

// Forward declare conversion functions from Settings.cpp.
// Appearance and its parts are declared by StyleModel.h, which Settings.h includes.
namespace fview {
  void to_json(json& jsn, const LayoutSettings& layout);
  void from_json(const json& jsn, LayoutSettings& layout);
  void to_json(json& jsn, const FormattingSettings& formatting);
  void from_json(const json& jsn, FormattingSettings& formatting);
  void to_json(json& jsn, const Title& line);
  void from_json(const json& jsn, Title& line);
}

//=============================================================================
// Layout, formatting and title-line settings
//
// The appearance types that used to be tested here -- FontStyle, ColorStyle,
// DecorationStyle, ElementStyle, AppearanceSettings -- no longer exist. Their
// replacement is covered by StyleModelTests and StyleComposerTests.
//=============================================================================

TEST(LayoutSettingsTests, DefaultConstruction)
{
  const LayoutSettings layout;
  // Off by default: the gutter is a diagnostic aid, not something a first-time reader
  // of a text file should have to turn off.
  EXPECT_FALSE(layout.display.showGutter);
  EXPECT_EQ(layout.display.topMargin, 5);
}

TEST(LayoutSettingsTests, JsonRoundTrip)
{
  LayoutSettings original{};
  original.display = DisplayLayout{.showGutter = false,
                                   .topMargin = 20, .showHorizontalScrollBar = true,
                                   .showTitles = false};
  original.page.size = "Legal";
  original.page.header.text = "{filepath}";

  const json jsn = original;
  const LayoutSettings restored = jsn.get<LayoutSettings>();

  EXPECT_EQ(original, restored);
}

TEST(LayoutSettingsTests, TheTwoMediaAreSeparateBlocks)
{
  // The point of the layout: one axis, split by medium, so a setting is
  // found by asking which medium and then whether it is ink or arrangement.
  const json jsn = LayoutSettings{};
  ASSERT_TRUE(jsn.contains("display"));
  ASSERT_TRUE(jsn.contains("page"));
  EXPECT_TRUE(jsn["display"].contains("showGutter"));
  EXPECT_TRUE(jsn["page"].contains("margins"));
  EXPECT_TRUE(jsn["page"]["margins"].contains("top"));
  EXPECT_TRUE(jsn["page"].contains("header"));
  EXPECT_TRUE(jsn["page"]["header"].contains("text"));
  // ... and nothing about the sheet leaks into the screen's block, or the reverse.
  EXPECT_FALSE(jsn["display"].contains("margins"));
  EXPECT_FALSE(jsn["page"].contains("showGutter"));
}

TEST(LayoutSettingsTests, ShowTitlesIsTwoIndependentFlags)
{
  // One set of titles, two renderings. Wanting a heading pinned while
  // you scroll is a different wish from wanting it repeated on every printed page, so
  // these must never collapse into one value however alike they look.
  LayoutSettings layout{};
  layout.display.showTitles = true;
  layout.page.showTitles = false;

  const LayoutSettings restored = json(layout).get<LayoutSettings>();
  EXPECT_TRUE(restored.display.showTitles);
  EXPECT_FALSE(restored.page.showTitles);
}

//=============================================================================
// FormattingSettings Tests
//=============================================================================

TEST(FormattingSettingsTests, JsonRoundTrip)
{
  FormattingSettings original;
  original.options = {
    {"wrap:bool", "false"},
    {"autowrap:bool", "false"},
    {"width:int", "80"},
    {"tab-width:int", "4"},
    {"encoding:str", "utf-8"}
  };

  const json jsn = original;
  FormattingSettings restored = jsn.get<FormattingSettings>();

  EXPECT_EQ(restored.options["wrap:bool"], "false");
  EXPECT_EQ(restored.options["autowrap:bool"], "false");
  EXPECT_EQ(restored.options["width:int"], "80");
  EXPECT_EQ(restored.options["tab-width:int"], "4");
  EXPECT_EQ(restored.options["encoding:str"], "utf-8");
}

//=============================================================================
// Title Tests
//=============================================================================

TEST(TitleTests, JsonRoundTrip)
{
  std::vector<Title> original{};
  original.push_back(Title{.text = "Header 1"});
  original.push_back(Title{.text = "Header 2"});

  const json jsn = original;
  const auto restored{jsn.get<std::vector<Title>>()};

  ASSERT_EQ(restored.size(), 2U);
  EXPECT_EQ(restored[0].text, "Header 1");
  EXPECT_EQ(restored[1].text, "Header 2");
}

TEST(TitleTests, PreCollapseDocumentsLoseTheirGroupsRatherThanBreaking)
{
  // Title lines once lived in named groups, which no UI could create, so a document
  // carrying them describes data no user has; the loader ignores the old key rather than migrating a shape this version no longer has. What must NOT
  // happen is the whole document being rejected — that would cost the user every other
  // setting they own.
  json jsn = Settings::createDefaults().toJson();
  jsn.erase("titles");
  jsn["titleGroups"] = json::array({json{{"name", "old"},
                                             {"lines", json::array({json{{"text", "Legacy"},
                                                                         {"offset", 3}}})}}});

  const Settings settings{Settings::fromJson(jsn)};

  EXPECT_TRUE(settings.titles.empty());
  EXPECT_EQ(settings.version, 2);
  EXPECT_EQ(settings.defaultFormatter, Settings::createDefaults().defaultFormatter);
}

TEST(TitleTests, AnOffsetLeftOverFromAnOlderDocumentIsIgnored)
{
  // Title::offset no longer exists; neither print engine ever read it. An old
  // document still carrying it must load, with the field simply dropped.
  const json jsn = json::array({json{{"text", "Kept"}, {"offset", 7}}});
  const auto restored{jsn.get<std::vector<Title>>()};

  ASSERT_EQ(restored.size(), 1U);
  EXPECT_EQ(restored[0].text, "Kept");
}

//=============================================================================
// Settings Tests
//=============================================================================

TEST(SettingsTests, CreateDefaults)
{
  const Settings settings = Settings::createDefaults();

  EXPECT_EQ(settings.version, 2);

  // The appearance defaults are the model's own -- StyleModelTests owns their
  // content. What matters here is that createDefaults() reaches for them at all,
  // rather than leaving a value-initialised Appearance behind.
  EXPECT_EQ(settings.appearance, style::createDefaultAppearance());

  // The family ships empty on purpose: it means "resolve from the platform chain",
  // so a fresh install is usable without opening a settings dialog.
  EXPECT_TRUE(settings.appearance.display.body.font.family.empty());

  // Should have default formatter but no settings yet (populated on first use)
  EXPECT_EQ(settings.defaultFormatter, "text");     // Default formatter
  EXPECT_TRUE(settings.formatting.empty());         // No settings until formatter is used

  // Should have valid layout
  EXPECT_FALSE(settings.layout.display.showGutter);
}

TEST(SettingsTests, ToJsonFromJson_RoundTrip)
{
  Settings original = Settings::createDefaults();

  original.titles.push_back(Title{.text = "Test Header"});

  const json jsn = original.toJson();
  const Settings restored = Settings::fromJson(jsn);

  EXPECT_EQ(restored.version, original.version);
  EXPECT_EQ(restored.layout, original.layout);
  EXPECT_EQ(restored.formatting, original.formatting);
  ASSERT_EQ(restored.titles.size(), original.titles.size());
  EXPECT_EQ(restored.titles.front().text, "Test Header");
}

TEST(SettingsTests, ToJson_ProducesValidStructure)
{
  const Settings settings = Settings::createDefaults();
  json jsn = settings.toJson();

  // Check top-level keys
  EXPECT_TRUE(jsn.contains("version"));
  EXPECT_TRUE(jsn.contains("appearance"));
  EXPECT_TRUE(jsn.contains("layout"));
  EXPECT_TRUE(jsn.contains("defaultFormatter"));
  EXPECT_TRUE(jsn.contains("formatting"));
  EXPECT_TRUE(jsn.contains("titles"));
  EXPECT_TRUE(jsn.contains("printer"));
  // The flat print block is gone: its ink went to appearance.page, its arrangement to
  // layout.page, and its tray to printer. Nothing writes the old key any more.
  EXPECT_FALSE(jsn.contains("printSettings"));

  // Check appearance structure: two surfaces groups, not a default + element map
  EXPECT_TRUE(jsn["appearance"].contains("display"));
  EXPECT_TRUE(jsn["appearance"].contains("page"));
  EXPECT_TRUE(jsn["appearance"]["display"].contains("body"));
  EXPECT_TRUE(jsn["appearance"]["page"].contains("furniture"));

  // Check formatting structure (map of formatter settings)
  EXPECT_TRUE(jsn["formatting"].is_object());
  EXPECT_TRUE(jsn["defaultFormatter"].is_string());
  EXPECT_EQ(jsn["defaultFormatter"], "text");
}

TEST(SettingsTests, FromJson_HandlesNullActiveTitleGroup)
{
  // The appearance block is incidental here -- this test is about the title group --
  // so it is left absent rather than spelled out. from_json seeds the shipped defaults.
  const json jsn{{"version", 2},
               {"layout", {{"display", {{"showGutter", true}, {"gutterWidth", 120}, {"topMargin", 5}}}}},
               {"formatters", json::array()},
               {"titles", json::array()}};

  const Settings settings = Settings::fromJson(jsn);
  EXPECT_TRUE(settings.titles.empty());
}

TEST(SettingsTests, FromJson_HandlesMissingOptionalFields)
{
  // "gutterWidth" is kept in these literals deliberately: older files
  // still carry it, and loading one must ignore the key rather than reject the document.
  // The appearance block is incidental here -- this test is about the title group --
  // so it is left absent rather than spelled out. from_json seeds the shipped defaults.
  const json jsn{
      {"version", 2},
      {"layout", {{"display", {{"showGutter", true}, {"gutterWidth", 120}, {"topMargin", 5}}}}},
      {"formatters", json::array()},
      {"titles", json::array()}
  };

  const Settings settings = Settings::fromJson(jsn);
  EXPECT_TRUE(settings.titles.empty());
}

TEST(SettingsTests, JsonOutput_IsHumanReadable)
{
  const Settings settings = Settings::createDefaults();
  const json jsn = settings.toJson();

  const std::string output = jsn.dump(2); // Pretty print with 2-space indent

  // Should be readable
  EXPECT_GT(output.size(), 100);
  EXPECT_NE(output.find("version"), std::string::npos);
  EXPECT_NE(output.find("appearance"), std::string::npos);
  // The appearance block holds type only -- the colours have a file of
  // their own (ColorSchemes.h) -- so its legible keys are the font's and the spacing's,
  // and no element is named in it.
  EXPECT_NE(output.find("lineSpacing"), std::string::npos);
  EXPECT_NE(output.find("family"), std::string::npos);
  EXPECT_EQ(output.find("searchMatch"), std::string::npos);
}


//=============================================================================
// The sheet's arrangement — SheetLayout
//
// The page's ink is in appearance.page (covered by StyleModelTests), its arrangement
// here, and the paper tray in PrinterSettings below. No migration was written and none is
// wanted: the version gate stays at 2 and only the new shape is read or written,
// so a document from before the reshape silently takes defaults for what moved.
//=============================================================================

TEST(SheetLayoutTests, JsonRoundTrip)
{
  SheetLayout page{};
  page.header.text = "{filepath}";
  page.footer.text = "Page {page}";
  page.footer.show = false;
  page.size = "Legal";
  page.orientation = "landscape";
  page.margins.top = 0.4F;

  const json jsn = page;
  const SheetLayout back = jsn.get<SheetLayout>();
  EXPECT_EQ(back, page);
  EXPECT_EQ(back.header.text, "{filepath}");
  EXPECT_FALSE(back.footer.show);
  EXPECT_EQ(back.size, "Legal");
  EXPECT_FLOAT_EQ(back.margins.top, 0.4F);
}

TEST(SheetLayoutTests, MissingFieldsUseDefaults)
{
  const SheetLayout page = json::object().get<SheetLayout>();
  EXPECT_EQ(page.header.text, "{filename}");
  EXPECT_TRUE(page.header.show);
  EXPECT_EQ(page.footer.text, "Page {page} of {pages}");
}

// Regression, carried over from the flat shape: a document missing the margins must fall
// back to exactly what a fresh createDefaults() produces. The two must never disagree.
TEST(SheetLayoutTests, MissingMarginsMatchCreateDefaults)
{
  const SheetLayout page = json::object().get<SheetLayout>();
  const Margins expected{Settings::createDefaults().layout.page.margins};

  EXPECT_FLOAT_EQ(page.margins.left,   expected.left);
  EXPECT_FLOAT_EQ(page.margins.top,    expected.top);
  EXPECT_FLOAT_EQ(page.margins.right,  expected.right);
  EXPECT_FLOAT_EQ(page.margins.bottom, expected.bottom);
}

// The reader must overlay, not replace: a document naming one margin keeps the defaults
// for the other three rather than zeroing them. value() would default-construct a fresh
// Margins and deserialize into that, which is the bug this guards.
TEST(SheetLayoutTests, PartialMarginsLeaveTheOthersAlone)
{
  const SheetLayout defaults{};
  json jsn = json::object();
  jsn["margins"] = json{{"top", 0.9F}};

  const SheetLayout page = jsn.get<SheetLayout>();
  EXPECT_FLOAT_EQ(page.margins.top,    0.9F);
  EXPECT_FLOAT_EQ(page.margins.left,   defaults.margins.left);
  EXPECT_FLOAT_EQ(page.margins.right,  defaults.margins.right);
  EXPECT_FLOAT_EQ(page.margins.bottom, defaults.margins.bottom);
}

TEST(SheetLayoutTests, PartialHeaderLeavesTheRestAlone)
{
  json jsn = json::object();
  jsn["header"] = json{{"show", false}};

  const SheetLayout page = jsn.get<SheetLayout>();
  EXPECT_FALSE(page.header.show);
  EXPECT_EQ(page.header.text, "{filename}") << "text must survive a show-only document";
}

TEST(SheetLayoutTests, ShowPrintAreaBox_DefaultsToFalseAndRoundTrips)
{
  EXPECT_FALSE(SheetLayout{}.showPrintAreaBox);

  SheetLayout page{};
  page.showPrintAreaBox = true;
  EXPECT_TRUE(json(page).get<SheetLayout>().showPrintAreaBox);
}

TEST(SheetLayoutTests, PageAttributes_DefaultToEmptyAndRoundTrip)
{
  // Empty means "whatever the driver offers", which is what keeps a fresh install from
  // forcing A4 onto a Letter printer — and what lets a continuous-feed printer, which has
  // no sheet size at all, leave the field alone and let its own form govern.
  const SheetLayout defaults{};
  EXPECT_TRUE(defaults.size.empty());
  EXPECT_TRUE(defaults.orientation.empty());

  SheetLayout page{};
  page.size = "Legal";
  page.orientation = "landscape";

  const SheetLayout back = json(page).get<SheetLayout>();
  EXPECT_EQ(back.size, "Legal");
  EXPECT_EQ(back.orientation, "landscape");
}

//=============================================================================
// The machine — PrinterSettings
//=============================================================================

TEST(PrinterSettingsTests, DefaultsToEmptyAndRoundTrips)
{
  EXPECT_TRUE(PrinterSettings{}.source.empty());

  PrinterSettings printer{};
  printer.source = "7151";
  EXPECT_EQ(json(printer).get<PrinterSettings>().source, "7151");
}

TEST(PrinterSettingsTests, HoldsOnlyWhatChangesNothingAboutThePage)
{
  // The rule the section exists for. Paper size and orientation decide the sheet every
  // band is measured from, so they live in layout.page; the tray reaches setPaperSource()
  // and dmDefaultSource and never enters computePageLayout(), so it lives here. A reader
  // can then predict behaviour: change layout.page and the page changes, change printer
  // and it does not.
  const json jsn = PrinterSettings{};
  EXPECT_FALSE(jsn.contains("size"));
  EXPECT_FALSE(jsn.contains("orientation"));
  EXPECT_FALSE(jsn.contains("margins"));
  EXPECT_TRUE(jsn.contains("source"));
}

//=============================================================================
// Line spacing lives on the surface it applies to
//=============================================================================

TEST(SurfaceSpacingTests, EachMediumKeepsItsOwn)
{
  // Not one shared value: screen wants air, paper wants density, and they are supposed to
  // differ. The concept appears once in the model; the values stay two.
  const Settings settings = Settings::createDefaults();
  EXPECT_FLOAT_EQ(settings.appearance.display.body.lineSpacing, 1.2F);
  EXPECT_FLOAT_EQ(settings.appearance.page.body.lineSpacing, 1.0F);
}

TEST(SurfaceSpacingTests, RoundTripsWithItsSurface)
{
  Settings original = Settings::createDefaults();
  original.appearance.display.body.lineSpacing = 1.75F;
  original.appearance.page.body.lineSpacing = 0.9F;

  const Settings restored = Settings::fromJson(original.toJson());
  EXPECT_FLOAT_EQ(restored.appearance.display.body.lineSpacing, 1.75F);
  EXPECT_FLOAT_EQ(restored.appearance.page.body.lineSpacing, 0.9F);
}

// ---------------------------------------------------------------------------------------
// A wrong-typed value is ignored, never fatal. SettingsManager::load() turns any exception
// into "use the defaults", so without this one bad leaf anywhere -- "size": "big" --
// would discard the whole file. Each test damages one value in an otherwise-customised
// document and checks both that the damaged value falls back AND that its neighbours
// survive, which is the part the old behaviour lost.
namespace
{
// Callers write `json jsn = customised();`, not braces: nlohmann turns `json x{y}` into a
// ONE-ELEMENT ARRAY holding y, the one place this codebase's brace-init rule does not apply.
json customised()
{
  Settings settings{Settings::createDefaults()};
  settings.autowrap = true;
  settings.defaultFormatter = "hex";
  settings.layout.display.topMargin = 9;
  settings.recentFiles = {"/tmp/a.txt"};
  return settings.toJson();
}

void expectNeighboursSurvived(const Settings& loaded)
{
  EXPECT_TRUE(loaded.autowrap);
  EXPECT_EQ(loaded.defaultFormatter, "hex");
  EXPECT_EQ(loaded.layout.display.topMargin, 9);
}
}  // namespace

TEST(SettingsTests, WrongTypedFontSize_IsIgnored)
{
  json jsn = customised();
  jsn["appearance"]["display"]["body"]["font"]["size"] = "big";
  Settings loaded{};
  ASSERT_NO_THROW(loaded = Settings::fromJson(jsn));
  EXPECT_EQ(loaded.appearance.display.body.font.size,
            Settings::createDefaults().appearance.display.body.font.size);
  expectNeighboursSurvived(loaded);
}

TEST(SettingsTests, FontBlockThatIsNotAnObject_IsIgnored)
{
  json jsn = customised();
  jsn["appearance"]["display"]["body"]["font"] = 42;
  Settings loaded{};
  ASSERT_NO_THROW(loaded = Settings::fromJson(jsn));
  expectNeighboursSurvived(loaded);
}

TEST(SettingsTests, WrongTypedElementColour_IsIgnored)
{
  json jsn = customised();
  jsn["appearance"]["display"]["body"]["elements"]["text"]["foreground"] = 5;
  Settings loaded{};
  ASSERT_NO_THROW(loaded = Settings::fromJson(jsn));
  expectNeighboursSurvived(loaded);
}

TEST(SettingsTests, WrongTypedLineSpacing_IsIgnored)
{
  json jsn = customised();
  jsn["appearance"]["display"]["body"]["lineSpacing"] = "wide";
  Settings loaded{};
  ASSERT_NO_THROW(loaded = Settings::fromJson(jsn));
  expectNeighboursSurvived(loaded);
}

TEST(SettingsTests, WrongTypedLayoutFlag_KeepsItsSiblings)
{
  json jsn = customised();
  jsn["layout"]["display"]["showGutter"] = "yes";
  Settings loaded{};
  ASSERT_NO_THROW(loaded = Settings::fromJson(jsn));
  EXPECT_FALSE(loaded.layout.display.showGutter);
  expectNeighboursSurvived(loaded);   // topMargin is showGutter's sibling
}

TEST(SettingsTests, WrongTypedMargin_IsIgnored)
{
  json jsn = customised();
  jsn["layout"]["page"]["margins"]["top"] = "half an inch";
  Settings loaded{};
  ASSERT_NO_THROW(loaded = Settings::fromJson(jsn));
  expectNeighboursSurvived(loaded);
}

TEST(SettingsTests, WrongTypedTopLevelScalar_IsIgnored)
{
  json jsn = customised();
  jsn["autowrap"] = "on";
  Settings loaded{};
  ASSERT_NO_THROW(loaded = Settings::fromJson(jsn));
  EXPECT_FALSE(loaded.autowrap);
  EXPECT_EQ(loaded.defaultFormatter, "hex");
}

TEST(SettingsTests, MalformedRecentFiles_FallsBackAlone)
{
  json jsn = customised();
  jsn["recentFiles"] = json::array({1, 2});
  Settings loaded{};
  ASSERT_NO_THROW(loaded = Settings::fromJson(jsn));
  EXPECT_TRUE(loaded.recentFiles.empty());
  expectNeighboursSurvived(loaded);
}

TEST(SettingsTests, MalformedTitles_FallBackAlone)
{
  json jsn = customised();
  jsn["titles"] = "not a list";
  Settings loaded{};
  ASSERT_NO_THROW(loaded = Settings::fromJson(jsn));
  EXPECT_TRUE(loaded.titles.empty());
  expectNeighboursSurvived(loaded);
}

TEST(SettingsTests, MalformedFormattingOptions_FallBackAlone)
{
  json jsn = customised();
  jsn["formatting"] = json{{"text", {{"wrap:bool", 5}}}};
  Settings loaded{};
  ASSERT_NO_THROW(loaded = Settings::fromJson(jsn));
  expectNeighboursSurvived(loaded);
}
