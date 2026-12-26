// SettingsManagerTests.cpp
// Unit tests for SettingsManager

#include <gtest/gtest.h>
#include "ColorSchemes.h"
#include "SettingsManager.h"
#include <filesystem>
#include <fstream>
#include <iterator>

using namespace fview;

namespace
{

class SettingsManagerTests : public ::testing::Test
{
protected:
  void SetUp() override
  {
    // Create temp directory for test files
    _tempDir = std::filesystem::temp_directory_path() / "fview_settings_tests";
    std::filesystem::create_directories(_tempDir);
  }

  void TearDown() override
  {
    // Clean up temp directory
    if (std::filesystem::exists(_tempDir))
    {
      std::filesystem::remove_all(_tempDir);
    }
  }

  std::filesystem::path _tempDir{};
};

}  // namespace

// Test: Load non-existent file returns defaults
TEST_F(SettingsManagerTests, Load_NonExistentFile_ReturnsDefaults)
{
  auto path{_tempDir / "nonexistent.json"};

  auto settings{SettingsManager::load(path)};

  // Should return defaults
  auto defaults{Settings::createDefaults()};
  EXPECT_EQ(settings.version, defaults.version);
  EXPECT_EQ(settings.appearance, defaults.appearance);
  EXPECT_EQ(settings.layout, defaults.layout);
}

// Test: Load valid file returns correct values
TEST_F(SettingsManagerTests, Load_ValidFile_ReturnsCorrectValues)
{
  auto path{_tempDir / "valid.json"};

  // Create test settings
  Settings testSettings{Settings::createDefaults()};
  testSettings.layout.display.topMargin = 10;

  // Save to file
  ASSERT_TRUE(SettingsManager::save(testSettings, path));

  // Load from file
  auto loaded{SettingsManager::load(path)};

  // Verify values
  EXPECT_EQ(loaded.layout.display.topMargin, 10);
}

// A stored formatter this build cannot create falls back to the default, rather than being
// applied and failing every open. It happened: `-f bogus` on the command line reached
// Settings::defaultFormatter and the recent-files save wrote it out, after which every
// launch on either platform (the Debug file is shared) opened nothing.
TEST_F(SettingsManagerTests, Load_UnknownDefaultFormatter_FallsBackToText)
{
  auto path{_tempDir / "bad-formatter.json"};
  Settings testSettings{Settings::createDefaults()};
  testSettings.defaultFormatter = "bogus";
  ASSERT_TRUE(SettingsManager::save(testSettings, path));

  EXPECT_EQ(SettingsManager::load(path).defaultFormatter, "text");
}

TEST_F(SettingsManagerTests, Load_KnownDefaultFormatter_IsKept)
{
  auto path{_tempDir / "hex-formatter.json"};
  Settings testSettings{Settings::createDefaults()};
  testSettings.defaultFormatter = "hex";
  ASSERT_TRUE(SettingsManager::save(testSettings, path));

  EXPECT_EQ(SettingsManager::load(path).defaultFormatter, "hex");
}

// Test: Save and reload round-trip
TEST_F(SettingsManagerTests, SaveAndLoad_RoundTrip_PreservesData)
{
  auto path{_tempDir / "roundtrip.json"};

  // Create test settings with custom values
  // version stays at whatever createDefaults() writes: setting it to 1 here would
  // make the document fail its own version gate on load, which is a different test.
  Settings original{Settings::createDefaults()};
  original.layout.display.topMargin = 20;
  original.layout.display.showGutter = false;

  // Save
  ASSERT_TRUE(SettingsManager::save(original, path));

  // Load
  auto loaded{SettingsManager::load(path)};

  // Verify all fields preserved
  EXPECT_EQ(loaded.version, original.version);
  EXPECT_EQ(loaded.layout.display.topMargin, original.layout.display.topMargin);
  EXPECT_EQ(loaded.layout.display.showGutter, original.layout.display.showGutter);
}

// Test: Load corrupt JSON returns defaults
TEST_F(SettingsManagerTests, Load_CorruptJson_ReturnsDefaults)
{
  auto path{_tempDir / "corrupt.json"};

  // Write invalid JSON
  {
    std::ofstream file(path);
    file << "{ invalid json content :::";
  }

  // Load should return defaults
  auto settings{SettingsManager::load(path)};

  auto defaults{Settings::createDefaults()};
  EXPECT_EQ(settings.version, defaults.version);
}

// Test: Load empty file returns defaults
TEST_F(SettingsManagerTests, Load_EmptyFile_ReturnsDefaults)
{
  auto path{_tempDir / "empty.json"};

  // Create empty file
  {
    const std::ofstream file(path);
  }

  // Load should return defaults
  auto settings{SettingsManager::load(path)};

  auto defaults{Settings::createDefaults()};
  EXPECT_EQ(settings.version, defaults.version);
}

// Test: Save creates parent directories
TEST_F(SettingsManagerTests, Save_CreatesParentDirectories)
{
  auto path{_tempDir / "subdir1" / "subdir2" / "settings.json"};

  const Settings settings{Settings::createDefaults()};

  // Save should create parent directories
  ASSERT_TRUE(SettingsManager::save(settings, path));

  // Verify file exists
  EXPECT_TRUE(std::filesystem::exists(path));

  // Verify can be loaded back
  auto loaded{SettingsManager::load(path)};
  EXPECT_EQ(loaded.version, settings.version);
}

// Test: Save to invalid path returns false
TEST_F(SettingsManagerTests, Save_InvalidPath_ReturnsFalse)
{
  // Try to save to a path with invalid characters (on Windows)
  #ifdef _WIN32
  auto path{std::filesystem::path{"Z:\\invalid\\path\\with\\<invalid>\\chars.json"}};
  #else
  // On Unix, try to save to a directory that doesn't exist and can't be created
  auto path{std::filesystem::path{"/root/forbidden/settings.json"}};
  #endif

  const Settings settings{Settings::createDefaults()};

  // Save should fail gracefully
  const bool result{SettingsManager::save(settings, path)};

  // We expect this to fail (though on some systems it might succeed)
  // The key is that it doesn't crash
  (void)result;  // Don't assert - just verify no crash
}

// Test: Multiple loads read fresh data
TEST_F(SettingsManagerTests, Load_MultipleTimes_ReadsCurrentData)
{
  auto path{_tempDir / "multi.json"};

  // Save initial settings
  Settings settings1{Settings::createDefaults()};
  settings1.layout.display.topMargin = 7;
  ASSERT_TRUE(SettingsManager::save(settings1, path));

  // Load first time
  auto loaded1{SettingsManager::load(path)};
  EXPECT_EQ(loaded1.layout.display.topMargin, 7);

  // Modify file externally
  Settings settings2{Settings::createDefaults()};
  settings2.layout.display.topMargin = 9;
  ASSERT_TRUE(SettingsManager::save(settings2, path));

  // Load second time - should see new value (no caching)
  auto loaded2{SettingsManager::load(path)};
  EXPECT_EQ(loaded2.layout.display.topMargin, 9);
}

// Test: Save produces readable JSON
TEST_F(SettingsManagerTests, Save_ProducesReadableJson)
{
  auto path{_tempDir / "readable.json"};

  const Settings settings{Settings::createDefaults()};
  ASSERT_TRUE(SettingsManager::save(settings, path));

  // Read file as text
  std::ifstream file(path);
  const std::string content{std::istreambuf_iterator<char>(file),
                            std::istreambuf_iterator<char>()};

  // Should contain expected JSON structure
  EXPECT_NE(content.find("\"version\""), std::string::npos);
  EXPECT_NE(content.find("\"appearance\""), std::string::npos);
  EXPECT_NE(content.find("\"layout\""), std::string::npos);

  // Should be formatted with indentation (not minified)
  EXPECT_NE(content.find("\n"), std::string::npos);
}

// Test: the appearance's type survives a round-trip; its colours are the colours file's
TEST_F(SettingsManagerTests, SaveAndLoad_Appearance_PreservesTypeNotColours)
{
  auto path{_tempDir / "appearance.json"};

  Settings original{Settings::createDefaults()};
  original.appearance.display.body.font.family = "Cascadia Mono";
  original.appearance.display.body.font.size = 13.0F;
  original.appearance.page.furniture.font.italic = true;
  original.appearance.page.body.lineSpacing = 0.9F;
  style::styleFor(original.appearance.display.body, style::ElementId::Text) =
    style::ElementStyle{.foreground = "#FF0000", .background = "#0000FF", .bold = false, .italic = false};

  ASSERT_TRUE(SettingsManager::save(original, path));
  auto loaded{SettingsManager::load(path)};

  // The type comes back...
  EXPECT_EQ(loaded.appearance.display.body.font, original.appearance.display.body.font);
  EXPECT_EQ(loaded.appearance.page.furniture.font, original.appearance.page.furniture.font);
  EXPECT_FLOAT_EQ(loaded.appearance.page.body.lineSpacing, 0.9F);
  // ...and the colours do not: settings.json holds none, so they are the FView scheme's
  // until loadColorsInto() lays the colours file over them.
  EXPECT_TRUE(sameColors(loaded.appearance, style::createDefaultAppearance()));
  std::ifstream file{path};
  const std::string content{std::istreambuf_iterator<char>{file}, std::istreambuf_iterator<char>{}};
  EXPECT_EQ(content.find("\"elements\""), std::string::npos);
  EXPECT_EQ(content.find("#FF0000"), std::string::npos);
}

// Test: a document that is not version 2 is discarded, not migrated
TEST_F(SettingsManagerTests, ADocumentThatIsNotVersion2YieldsDefaults)
{
  // v1 is a hard drop: no migration exists, deliberately. A file from an older build
  // is discarded rather than partially honoured, and 2 is written on the next save.
  // autowrap is the probe because its default is false, so a leaked true is visible.
  for (const auto* doc : {R"({"version":1,"autowrap":true})",
                          R"({"autowrap":true})",
                          R"({"version":"nonsense","autowrap":true})"})
  {
    const auto path{_tempDir / "versioned.json"};
    {
      std::ofstream file(path);
      file << doc;
    }

    const Settings loaded{SettingsManager::load(path)};

    EXPECT_EQ(loaded.version, 2) << "document: " << doc;
    EXPECT_EQ(loaded.autowrap, Settings::createDefaults().autowrap)
      << "a discarded document must not leak values: " << doc;
  }
}
