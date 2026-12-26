// ColorSchemesTests.cpp
// The colours file and named schemes (common/ColorSchemes.h).

#include <gtest/gtest.h>

#include <filesystem>
#include <fstream>
#include <string>

#include "ColorSchemes.h"
#include "Settings.h"
#include "StyleModel.h"

using namespace fview;
using namespace fview::style;
using nlohmann::json;

namespace
{

class ColorSchemesTests : public ::testing::Test
{
protected:
  void SetUp() override
  {
    _folder = std::filesystem::temp_directory_path() / "fview_color_scheme_tests";
    std::filesystem::remove_all(_folder);
    std::filesystem::create_directories(_folder);
  }

  void TearDown() override { std::filesystem::remove_all(_folder); }

  [[nodiscard]] std::filesystem::path write(const std::string& name, const std::string& content) const
  {
    const std::filesystem::path path{_folder / name};
    std::ofstream{path} << content;
    return path;
  }

  std::filesystem::path _folder{};
};

/// A document setting one colour, for the tests that change one thing about it.
/// Copied by assignment, never with braces: before nlohmann 3.12, json x{other} makes an
/// array holding other, which is what Ubuntu's package still does.
[[nodiscard]] json oneColour()
{
  return json::parse(R"({"display": {"body": {"elements": {"text": {"foreground": "#123456"}}}}})");
}

/// What colorsFromJson() makes of @p document, and what it said if it refused.
struct Parsed
{
  std::optional<Appearance> colors{};
  std::string problem{};
};

[[nodiscard]] Parsed parse(const json& document)
{
  Parsed parsed{};
  parsed.colors = colorsFromJson(document, parsed.problem);
  return parsed;
}

}  // namespace

TEST_F(ColorSchemesTests, AWrittenFileReadsBackTheSameColours)
{
  const Appearance winter{builtInAppearance(BuiltInScheme::Winter)};
  const std::filesystem::path path{_folder / "colors.json"};
  ASSERT_TRUE(writeColors(winter, path));

  const ColorsRead read{readColors(path)};
  EXPECT_EQ(read.outcome, ColorsRead::Outcome::Loaded) << read.problem;
  EXPECT_TRUE(sameColors(read.colors, winter));
}

TEST_F(ColorSchemesTests, AColoursFileHoldsInkNotType)
{
  const json document = colorsToJson(createDefaultAppearance());
  const std::string text{document.dump()};
  EXPECT_EQ(text.find("\"font\""), std::string::npos);
  EXPECT_EQ(text.find("\"lineSpacing\""), std::string::npos);
  EXPECT_NE(text.find("\"elements\""), std::string::npos);
  EXPECT_NE(text.find("\"backgroundAlpha\""), std::string::npos);
  EXPECT_TRUE(document["page"].contains("furniture"));
}

TEST_F(ColorSchemesTests, NoFileIsTheFViewSchemeAndNotAProblem)
{
  const ColorsRead read{readColors(_folder / "colors.json")};
  EXPECT_EQ(read.outcome, ColorsRead::Outcome::Missing);
  EXPECT_TRUE(read.problem.empty());
  EXPECT_TRUE(sameColors(read.colors, createDefaultAppearance()));
}

TEST_F(ColorSchemesTests, AMissingKeyTakesTheFViewValue)
{
  const Parsed parsed{parse(oneColour())};
  ASSERT_TRUE(parsed.colors) << parsed.problem;
  Appearance expected{createDefaultAppearance()};
  styleFor(expected.display.body, ElementId::Text).foreground = "#123456";
  EXPECT_TRUE(sameColors(*parsed.colors, expected));
}

TEST_F(ColorSchemesTests, AnUnknownKeyIsIgnored)
{
  json document = oneColour();
  document["display"]["body"]["elements"]["sparkle"] = {{"foreground", 7}};
  document["display"]["body"]["elements"]["text"]["glow"] = "much";
  document["display"]["body"]["layers"]["backgroundAlpha"]["text"] = "not an overlay";
  document["season"] = "winter";
  const Parsed parsed{parse(document)};
  EXPECT_TRUE(parsed.colors) << parsed.problem;
}

TEST_F(ColorSchemesTests, TypeInAColoursFileIsNotRead)
{
  json document = oneColour();
  document["display"]["body"]["font"] = {{"family", "Comic Sans MS"}, {"size", 30}};
  document["display"]["body"]["lineSpacing"] = 3.0;
  const Parsed parsed{parse(document)};
  ASSERT_TRUE(parsed.colors) << parsed.problem;
  EXPECT_EQ(parsed.colors->display.body.font, createDefaultAppearance().display.body.font);
  EXPECT_FLOAT_EQ(parsed.colors->display.body.lineSpacing, createDefaultAppearance().display.body.lineSpacing);
}

TEST_F(ColorSchemesTests, AnyBadValueRejectsTheWholeFileAndSaysWhere)
{
  const auto rejected{[](const json& document, const std::string& where)
                      {
                        const Parsed parsed{parse(document)};
                        EXPECT_FALSE(parsed.colors) << where;
                        EXPECT_NE(parsed.problem.find(where), std::string::npos) << parsed.problem;
                      }};
  json wrongType = oneColour();
  wrongType["display"]["body"]["elements"]["text"]["foreground"] = 5;
  rejected(wrongType, "display.body.elements.text.foreground");

  json notAColour = oneColour();
  notAColour["page"]["body"]["elements"]["error"]["background"] = "#12";
  rejected(notAColour, "page.body.elements.error.background");

  json notAFlag = oneColour();
  notAFlag["display"]["body"]["elements"]["title"]["bold"] = "yes";
  rejected(notAFlag, "display.body.elements.title.bold");

  json tooStrong = oneColour();
  tooStrong["display"]["body"]["layers"]["backgroundAlpha"]["bookmark"] = 1.5;
  rejected(tooStrong, "display.body.layers.backgroundAlpha.bookmark");

  json notAnObject = oneColour();
  notAnObject["page"] = "plain";
  rejected(notAnObject, "page");

  rejected(json::array(), "not a JSON object");
}

TEST_F(ColorSchemesTests, AFileThatIsNotJsonIsRejected)
{
  const ColorsRead read{readColors(write("broken.colors", "{ \"display\": "))};
  EXPECT_EQ(read.outcome, ColorsRead::Outcome::Rejected);
  EXPECT_FALSE(read.problem.empty());
  EXPECT_TRUE(sameColors(read.colors, createDefaultAppearance()));
}

TEST_F(ColorSchemesTests, LoadingColoursIntoSettingsKeepsTheirType)
{
  ASSERT_TRUE(writeColors(builtInAppearance(BuiltInScheme::Winter), _folder / "colors.json"));
  Settings settings{Settings::createDefaults()};
  settings.appearance.display.body.font.family = "Cascadia Mono";

  EXPECT_TRUE(loadColorsInto(settings, _folder / "colors.json").empty());
  EXPECT_TRUE(sameColors(settings.appearance, builtInAppearance(BuiltInScheme::Winter)));
  EXPECT_EQ(settings.appearance.display.body.font.family, "Cascadia Mono");
}

TEST_F(ColorSchemesTests, ARejectedColoursFileLeavesTheFViewSchemeAndANote)
{
  Settings settings{Settings::createDefaults()};
  adoptColors(builtInAppearance(BuiltInScheme::Winter), settings.appearance);

  const std::string note{loadColorsInto(settings, write("colors.json", "[1, 2]"))};
  EXPECT_NE(note.find("colors.json"), std::string::npos) << note;
  EXPECT_TRUE(sameColors(settings.appearance, createDefaultAppearance()));
}

TEST_F(ColorSchemesTests, TheBuiltInsComeFirstThenTheFilesByName)
{
  static_cast<void>(write("zebra.colors", "{}"));
  static_cast<void>(write("70's heavy metal.colors", "{}"));
  static_cast<void>(write("Arctic.COLORS", "{}"));
  static_cast<void>(write("Winter.colors", "{}"));
  static_cast<void>(write("colors.json", "{}"));
  static_cast<void>(write("notes.txt", "{}"));

  const std::vector<SchemeChoice> choices{availableSchemes(_folder)};
  std::vector<std::string> labels{};
  for (const SchemeChoice& choice : choices)
  {
    labels.push_back(schemeLabel(choice));
  }
  const std::vector<std::string> expected{"FView (built-in, default)", "Winter (built-in)",
                                          "70's heavy metal", "Arctic", "Winter", "zebra"};
  EXPECT_EQ(labels, expected);
  // The file named like a built-in is a file: it is read from disk, not from the program.
  EXPECT_FALSE(choices[4].builtIn);
  EXPECT_EQ(choices[4].file.filename(), "Winter.colors");
}

TEST_F(ColorSchemesTests, AFolderThatCannotBeListedStillOffersTheBuiltIns)
{
  EXPECT_EQ(availableSchemes(_folder / "absent").size(), BUILT_IN_SCHEMES.size());
}

TEST_F(ColorSchemesTests, ABuiltInAlwaysLoads)
{
  const SchemeChoice winter{availableSchemes(_folder)[1]};
  const ColorsRead read{readScheme(winter)};
  EXPECT_EQ(read.outcome, ColorsRead::Outcome::Loaded);
  EXPECT_TRUE(sameColors(read.colors, builtInAppearance(BuiltInScheme::Winter)));
}

TEST_F(ColorSchemesTests, ASchemeThatWillNotLoadIsNamedInTheStatusLine)
{
  static_cast<void>(write("bad.colors", "nope"));
  const SchemeChoice bad{availableSchemes(_folder).back()};
  const ColorsRead read{readScheme(bad)};
  EXPECT_EQ(read.outcome, ColorsRead::Outcome::Rejected);
  EXPECT_EQ(schemeNotLoadedText(bad, read).rfind("Color scheme 'bad' not loaded: ", 0), 0U);
}

TEST_F(ColorSchemesTests, SchemesLiveBesideTheColoursFile)
{
  EXPECT_EQ(schemeFolder("debug-colors.json"), std::filesystem::path{"."});
  EXPECT_EQ(schemeFolder(_folder / "colors.json"), _folder);
}
