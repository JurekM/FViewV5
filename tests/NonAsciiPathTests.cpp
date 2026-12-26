// Non-ASCII file and directory names, end to end through every backend path that
// touches the file system: opening, exporting, bookmarks, settings and the log file.
//
// The backend carries paths as UTF-8 std::string and hands them to narrow APIs
// (std::ifstream, std::filesystem::path from std::string, spdlog's fopen). On Windows
// those read char* in the process code page, so these tests pass there only because
// every Windows executable -- this one included -- embeds windows/fview.manifest,
// which sets the code page to UTF-8. Without it they fail: a name outside the code
// page throws, and one inside it silently becomes a different name.
//
// Fixtures are created through char8_t paths, which are UTF-8 on every platform and
// every code page, so a failure here is the code under test and never the setup.

#include <gtest/gtest.h>

#include <chrono>
#include <filesystem>
#include <fstream>
#include <string>
#include <thread>
#include <vector>

#include <spdlog/sinks/basic_file_sink.h>
#include <spdlog/spdlog.h>

#include "ExportJob.h"
#include "ExportRange.h"
#include "Manager.h"
#include "SettingsManager.h"
#include "StdBookmarkStore.h"

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

using namespace fview;

namespace
{
// Polish and a Józek-style name fit cp1250/cp1252 and fail by becoming a different
// name; Cyrillic and CJK fit almost no ANSI code page and fail by throwing.
const std::vector<std::u8string> NAMES{
  u8"Józek.txt",
  u8"Zażółć gęślą jaźń.txt",
  u8"Привет.txt",
  u8"中文.txt",
};

std::string utf8(const std::filesystem::path& path)
{
  const std::u8string text{path.u8string()};
  return {text.begin(), text.end()};
}

void writeFile(const std::filesystem::path& path, const std::string& content)
{
  std::ofstream file{path, std::ios::binary};
  file << content;
}

std::string readFile(const std::filesystem::path& path)
{
  std::ifstream file{path, std::ios::binary};
  return {std::istreambuf_iterator<char>{file}, std::istreambuf_iterator<char>{}};
}

class NonAsciiPathTests : public ::testing::Test
{
protected:
  void SetUp() override
  {
    // The directory itself is non-ASCII too: it stands in for a user profile such as
    // C:\Users\Józek, which is where settings, bookmarks and the log live.
    _dir = std::filesystem::temp_directory_path() / u8"fview-Józek-Привет-中文";
    std::filesystem::remove_all(_dir);
    std::filesystem::create_directories(_dir);
  }

  void TearDown() override
  {
    std::error_code error;
    std::filesystem::remove_all(_dir, error);
  }

  std::filesystem::path _dir{};
};

}  // namespace

TEST_F(NonAsciiPathTests, Manager_OpensAndReadsNonAsciiFileNames)
{
  for (const auto& name : NAMES)
  {
    const std::filesystem::path file{_dir / name};
    SCOPED_TRACE(utf8(file));
    writeFile(file, "first line\nsecond line\n");

    const FileInfo info{Manager::getFileInfo(utf8(file), "auto")};
    EXPECT_TRUE(info.exists);
    EXPECT_EQ(info.fileSize, 23U);

    Manager manager;
    const FileInfo started{manager.start(utf8(file), "auto", "text", {}, 0, 0, 0)};
    ASSERT_TRUE(started.exists) << started.errorMessage;
    const auto blocks{manager.getNext()};
    ASSERT_FALSE(blocks.empty());
    ASSERT_TRUE(blocks.front());
    ASSERT_FALSE(blocks.front()->lines.empty());
    EXPECT_EQ(blocks.front()->getLine(0).text, "first line");
  }
}

TEST_F(NonAsciiPathTests, ExportJob_ReadsAndWritesNonAsciiPaths)
{
  const std::filesystem::path input{_dir / u8"Привет.txt"};
  // A subdirectory that does not exist yet, so create_directories() is exercised too.
  const std::filesystem::path output{_dir / u8"wynik-中文" / u8"Zażółć.txt"};
  writeFile(input, "one\ntwo\nthree\n");

  ExportConfig config;
  config.inputPath = utf8(input);
  config.outputPath = utf8(output);
  config.formatterName = "text";

  ExportJob job{std::move(config)};
  job.start();
  constexpr int TIMEOUT_MS{10000};
  for (int elapsed{0}; job.isRunning() && elapsed < TIMEOUT_MS; elapsed += 10)
  {
    std::this_thread::sleep_for(std::chrono::milliseconds(10));
  }
  ASSERT_FALSE(job.isRunning()) << "ExportJob did not finish within timeout";

  ASSERT_TRUE(std::filesystem::exists(output));
  EXPECT_NE(readFile(output).find("three"), std::string::npos);
}

// fviewcli's way: the input opened by its UTF-8 name, -o opened as a std::ofstream from its
// UTF-8 name, and the shared walk between them.
TEST_F(NonAsciiPathTests, CliExport_WritesNonAsciiOutputPath)
{
  const std::filesystem::path input{_dir / u8"中文.txt"};
  const std::filesystem::path output{_dir / u8"Józek-Привет.txt"};
  writeFile(input, "alpha\nbeta\n");

  Manager manager;
  const FileInfo started{manager.start(utf8(input), "auto", "text", {}, 0, 0, 0)};
  ASSERT_TRUE(started.exists) << started.errorMessage;

  {
    // NOLINTNEXTLINE(hicpp-signed-bitwise): the standard library declares openmode signed
    std::ofstream out{utf8(output), std::ios::binary | std::ios::trunc};
    ASSERT_TRUE(out.is_open());
    const ExportResult result{exportRange(manager, {}, out)};
    EXPECT_EQ(2U, result.linesWritten);
  }
  ASSERT_TRUE(std::filesystem::exists(output));
  EXPECT_EQ("alpha\nbeta\n", readFile(output));
}

TEST_F(NonAsciiPathTests, Bookmarks_PersistForANonAsciiFileInANonAsciiStore)
{
  // The Windows GUI hands BookmarkStore a wide path for the viewed file; the store keys
  // its entries by that path as text.
  const std::filesystem::path viewed{_dir / u8"Zażółć-Привет.log"};
  const std::filesystem::path store{_dir / u8"zakładki.txt"};

  {
    StdBookmarkStore bookmarks;
    bookmarks.setFile(viewed, store);
    bookmarks.setPersistence(true);
    bookmarks.toggle(1024, 2048);
  }

  StdBookmarkStore reloaded;
  reloaded.setFile(viewed, store);
  EXPECT_EQ(reloaded.count(), 1U);
  EXPECT_TRUE(reloaded.isBookmarked(1024, 1025));
}

TEST_F(NonAsciiPathTests, Settings_SaveAndLoadInANonAsciiDirectory)
{
  const std::filesystem::path settingsFile{_dir / u8"FView" / u8"settings.json"};
  const std::string recent{utf8(_dir / u8"中文.txt")};

  Settings settings{Settings::createDefaults()};
  settings.recentFiles = {recent};
  ASSERT_TRUE(SettingsManager::save(settings, settingsFile));

  const Settings loaded{SettingsManager::load(settingsFile)};
  ASSERT_EQ(loaded.recentFiles.size(), 1U);
  EXPECT_EQ(loaded.recentFiles.front(), recent);
}

TEST_F(NonAsciiPathTests, LogFile_OpensAtANonAsciiPath)
{
  // The same call the Windows GUI makes in configureLogging(): spdlog takes the log
  // path as a narrow string and opens it with fopen.
  const std::filesystem::path logFile{_dir / u8"Józek-Привет.log"};
  {
    auto logger{spdlog::basic_logger_mt("non-ascii-path-test", logFile.string())};
    logger->set_level(spdlog::level::info);  // TestMain turns the global level off
    logger->info("hello");
    logger->flush();
    spdlog::drop("non-ascii-path-test");
  }

  ASSERT_TRUE(std::filesystem::exists(logFile));
  EXPECT_NE(readFile(logFile).find("hello"), std::string::npos);
}

#ifdef _WIN32
TEST(NonAsciiPathProcessTests, ProcessCodePage_IsUtf8)
{
  // Everything above depends on this. If it fails, windows/fview.manifest is not
  // embedded in this executable, or has lost its activeCodePage element.
  EXPECT_EQ(GetACP(), static_cast<UINT>(CP_UTF8));
}
#endif
