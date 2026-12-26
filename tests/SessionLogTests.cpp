#include <gtest/gtest.h>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <string>

#include <spdlog/spdlog.h>

#include "SessionLog.h"
#include "Settings.h"

using namespace fview;

TEST(SessionLogTests, ParseLogLevel_AcceptsEverySpdlogName)
{
  EXPECT_EQ(spdlog::level::trace, parseLogLevel("trace"));
  EXPECT_EQ(spdlog::level::debug, parseLogLevel("debug"));
  EXPECT_EQ(spdlog::level::info, parseLogLevel("info"));
  EXPECT_EQ(spdlog::level::warn, parseLogLevel("warn"));
  EXPECT_EQ(spdlog::level::warn, parseLogLevel("warning"));
  EXPECT_EQ(spdlog::level::err, parseLogLevel("error"));
  EXPECT_EQ(spdlog::level::err, parseLogLevel("err"));
  EXPECT_EQ(spdlog::level::critical, parseLogLevel("critical"));
  EXPECT_EQ(spdlog::level::off, parseLogLevel("off"));
}

// spdlog::level::from_str() answers `off` for a name it does not know, which would turn a
// typo in --log-level into no log at all.
TEST(SessionLogTests, ParseLogLevel_RejectsAnythingElse)
{
  EXPECT_FALSE(parseLogLevel(""));
  EXPECT_FALSE(parseLogLevel("detailed"));
  EXPECT_FALSE(parseLogLevel("DEBUG"));
  EXPECT_FALSE(parseLogLevel("debug "));
}

// Help > Detailed Logging. The tests never open a session log, so the start level is the
// default, info; the global level is restored because TestMain turns logging off.
TEST(SessionLogTests, DetailedLogging_SwitchesBetweenDebugAndTheStartLevel)
{
  const auto saved{spdlog::get_level()};
  spdlog::set_level(sessionStartLevel());
  EXPECT_FALSE(isDetailedLogging());

  setDetailedLogging(true);
  EXPECT_TRUE(isDetailedLogging());
  EXPECT_EQ(spdlog::level::debug, spdlog::get_level());

  setDetailedLogging(false);
  EXPECT_FALSE(isDetailedLogging());
  EXPECT_EQ(sessionStartLevel(), spdlog::get_level());

  spdlog::set_level(saved);
}

// The startup and "Settings changed" line: what the user sees, including the formatter
// options a Settings OK changes and nothing else at info would show.
TEST(SessionLogTests, SettingsSummary_IncludesTheDefaultFormattersOptions)
{
  Settings settings{Settings::createDefaults()};
  settings.defaultFormatter = "text";
  settings.autowrap = true;
  settings.formatting["text"].options["tab-width:int"] = "4";

  const std::string summary{summarizeForLog(settings)};
  EXPECT_NE(std::string::npos, summary.find("formatter=text")) << summary;
  EXPECT_NE(std::string::npos, summary.find("autowrap=on")) << summary;
  EXPECT_NE(std::string::npos, summary.find("tab-width:int=4")) << summary;
}

// The "Page Setup:" line, both platforms: an empty field is the driver's choice and says so.
TEST(SessionLogTests, PageSummary_NamesEveryFieldAndTheDriverDefaults)
{
  SheetLayout page{};
  page.size = "A4";
  page.margins = Margins{.left = 0.4F, .top = 0.5F, .right = 0.25F, .bottom = 1.0F};
  const PrinterSettings printer{};

  const std::string summary{summarizePageForLog(page, printer)};
  EXPECT_NE(std::string::npos, summary.find("size=A4")) << summary;
  EXPECT_NE(std::string::npos, summary.find("orientation=default")) << summary;
  EXPECT_NE(std::string::npos, summary.find("L=0.40 T=0.50 R=0.25 B=1.00")) << summary;
  EXPECT_NE(std::string::npos, summary.find("source=default")) << summary;
}

// A session run at warn or error still opens with its startup lines; only off is silent,
// and a more verbose request is not made quieter for the startup.
TEST(SessionLogTests, StartupLogLevel_IsInfoOrMoreVerbose_UnlessOff)
{
  EXPECT_EQ(spdlog::level::info, startupLogLevel(spdlog::level::err));
  EXPECT_EQ(spdlog::level::info, startupLogLevel(spdlog::level::warn));
  EXPECT_EQ(spdlog::level::info, startupLogLevel(spdlog::level::critical));
  EXPECT_EQ(spdlog::level::info, startupLogLevel(spdlog::level::info));
  EXPECT_EQ(spdlog::level::debug, startupLogLevel(spdlog::level::debug));
  EXPECT_EQ(spdlog::level::trace, startupLogLevel(spdlog::level::trace));
  EXPECT_EQ(spdlog::level::off, startupLogLevel(spdlog::level::off));
}

namespace
{

class PruneSessionLogsTests : public ::testing::Test
{
protected:
  void SetUp() override
  {
    std::filesystem::remove_all(_dir);
    std::filesystem::create_directories(_dir);
  }

  void TearDown() override
  {
    std::error_code ignored{};
    std::filesystem::remove_all(_dir, ignored);
  }

  std::filesystem::path make(const std::string& name, std::chrono::hours age)
  {
    const auto path{_dir / name};
    std::ofstream{path} << "x\n";
    std::filesystem::last_write_time(path, std::filesystem::file_time_type::clock::now() - age);
    return path;
  }

  std::filesystem::path _dir{"prune_session_logs_test"};
};

}  // namespace

TEST_F(PruneSessionLogsTests, DeletesOnlySessionLogsOlderThanTheLimit)
{
  const auto old{make("fview_20260930_101500_1234.log", std::chrono::hours{25})};
  const auto recent{make("fview_20261001_101500_5678.log", std::chrono::hours{23})};
  const auto otherOld{make("someone-else.log", std::chrono::hours{100})};
  const auto notALog{make("fview_notes.txt", std::chrono::hours{100})};
  const auto oldDebug{make("fview-debug_20260930_101500_4321.log", std::chrono::hours{25})};
  const auto oldCli{make("fviewcli_20260930_101500_1111.log", std::chrono::hours{25})};
  const auto oldCliDebug{make("fviewcli-debug_20260930_101500_2222.log", std::chrono::hours{25})};
  const auto oldGuiName{make("fviewGui_20260930_101500_3333.log", std::chrono::hours{100})};

  EXPECT_EQ(4U, pruneSessionLogs(_dir, std::chrono::hours{24}));

  EXPECT_FALSE(std::filesystem::exists(old));
  EXPECT_FALSE(std::filesystem::exists(oldDebug)) << "a Debug build's log, same folder and rule";
  EXPECT_FALSE(std::filesystem::exists(oldCli)) << "the CLI's, same folder and rule";
  EXPECT_FALSE(std::filesystem::exists(oldCliDebug));
  EXPECT_TRUE(std::filesystem::exists(oldGuiName)) << "the GUI's old name: left alone, as agreed";
  EXPECT_TRUE(std::filesystem::exists(recent)) << "younger than the limit";
  EXPECT_TRUE(std::filesystem::exists(otherOld)) << "not ours";
  EXPECT_TRUE(std::filesystem::exists(notALog)) << "not ours";
}

TEST_F(PruneSessionLogsTests, MissingDirectory_DeletesNothingAndDoesNotThrow)
{
  EXPECT_EQ(0U, pruneSessionLogs(_dir / "does-not-exist"));
}
