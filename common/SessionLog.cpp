#include "SessionLog.h"

#include <algorithm>
#include <array>
#include <ctime>
#include <memory>
#include <string>
#include <system_error>
#include <utility>

#include "BuildInfo.h"
#include "Manager.h"

#include <spdlog/sinks/basic_file_sink.h>
#include <spdlog/sinks/null_sink.h>
#include <spdlog/spdlog.h>

#ifdef _WIN32
#include <process.h>
#else
#include <unistd.h>
#endif

namespace fview
{
namespace
{
// Both programs and both builds log to the same place, under the same cleanup; the program
// and the build are in the name, so a folder listing tells them apart.
constexpr std::array<std::string_view, 2> PROGRAMS{"fview", "fviewcli"};
constexpr std::string_view RELEASE_SUFFIX{"_"};
constexpr std::string_view DEBUG_SUFFIX{"-debug_"};
#ifdef NDEBUG
constexpr std::string_view BUILD_SUFFIX{RELEASE_SUFFIX};
#else
constexpr std::string_view BUILD_SUFFIX{DEBUG_SUFFIX};
#endif
constexpr std::string_view LOG_EXTENSION{".log"};

/// What openSessionLog() decided, for the functions that report it later.
struct SessionState
{
  std::filesystem::path logPath{};
  spdlog::level::level_enum startLevel{spdlog::level::info};
};

SessionState& session()
{
  static SessionState state{};
  return state;
}

int processId()
{
#ifdef _WIN32
  return _getpid();
#else
  return static_cast<int>(getpid());
#endif
}

/// "yyyymmdd_hhmmss" in UTC, so names sort in start order whatever the time zone.
std::string utcStamp()
{
  const std::time_t now{std::time(nullptr)};
  std::tm utc{};
#ifdef _WIN32
  static_cast<void>(gmtime_s(&utc, &now));  // on failure utc stays zero, and the name still sorts
#else
  gmtime_r(&now, &utc);
#endif
  std::array<char, 32> stamp{};
  const size_t length{std::strftime(stamp.data(), stamp.size(), "%Y%m%d_%H%M%S", &utc)};
  return std::string{stamp.data(), length};
}

std::filesystem::path chooseLogPath(std::string_view program)
{
  std::error_code errorCode{};
  const std::filesystem::path directory{std::filesystem::temp_directory_path(errorCode)};
  if (errorCode)
  {
    return {};
  }
  pruneSessionLogs(directory);
  return directory / (std::string{program} + std::string{BUILD_SUFFIX} + utcStamp() + "_"
                      + std::to_string(processId()) + std::string{LOG_EXTENSION});
}
}  // namespace

std::optional<spdlog::level::level_enum> parseLogLevel(std::string_view name)
{
  using spdlog::level::level_enum;
  constexpr std::array<std::pair<std::string_view, level_enum>, 9> NAMES{{
    {"trace", level_enum::trace},
    {"debug", level_enum::debug},
    {"info", level_enum::info},
    {"warn", level_enum::warn},
    {"warning", level_enum::warn},
    {"error", level_enum::err},
    {"err", level_enum::err},
    {"critical", level_enum::critical},
    {"off", level_enum::off},
  }};
  for (const auto& [text, level] : NAMES)
  {
    if (text == name)
    {
      return level;
    }
  }
  return std::nullopt;
}

std::size_t pruneSessionLogs(const std::filesystem::path& directory, std::chrono::hours maxAge)
{
  std::size_t deleted{0};
  std::error_code errorCode{};
  const auto now{std::filesystem::file_time_type::clock::now()};
  for (std::filesystem::directory_iterator entry{directory, errorCode}, end{};
       !errorCode && entry != end; entry.increment(errorCode))
  {
    const std::string name{entry->path().filename().string()};
    const bool ours{std::any_of(PROGRAMS.begin(), PROGRAMS.end(), [&name](std::string_view program)
    {
      const std::string release{std::string{program} + std::string{RELEASE_SUFFIX}};
      const std::string debug{std::string{program} + std::string{DEBUG_SUFFIX}};
      return name.starts_with(release) || name.starts_with(debug);
    })};
    if (!ours || !name.ends_with(LOG_EXTENSION))
    {
      continue;
    }
    std::error_code fileError{};
    const auto written{std::filesystem::last_write_time(entry->path(), fileError)};
    if (!fileError && maxAge < now - written && std::filesystem::remove(entry->path(), fileError))
    {
      ++deleted;
    }
  }
  return deleted;
}

spdlog::level::level_enum startupLogLevel(spdlog::level::level_enum requested)
{
  if (requested == spdlog::level::off)
  {
    return spdlog::level::off;
  }
  return (std::min)(requested, spdlog::level::info);
}

void applySessionLogLevel()
{
  if (spdlog::get_level() != session().startLevel)
  {
    SPDLOG_INFO("Startup written; logging continues at {}",
                spdlog::level::to_string_view(session().startLevel));
  }
  spdlog::set_level(session().startLevel);
}

std::filesystem::path openSessionLog(spdlog::level::level_enum level, std::string_view program,
                                     const std::filesystem::path& appendTo)
{
  session().startLevel = level;
  session().logPath.clear();
  if (level != spdlog::level::off)
  {
    session().logPath = appendTo.empty() ? chooseLogPath(program) : appendTo;
  }

  std::shared_ptr<spdlog::logger> logger{};
  if (!session().logPath.empty())
  {
    try
    {
      // A session file is new; a --log file is the user's and only ever appended to.
      logger = spdlog::basic_logger_mt(std::string{program}, session().logPath.string(),
                                       /*truncate=*/appendTo.empty());
    }
    catch (const spdlog::spdlog_ex&)
    {
      session().logPath.clear();
    }
  }
  if (!logger)
  {
    logger = std::make_shared<spdlog::logger>(std::string{program},
                                              std::make_shared<spdlog::sinks::null_sink_mt>());
  }

  spdlog::set_default_logger(logger);
  spdlog::set_pattern("[%Y-%m-%d %H:%M:%S.%e] %L [%t] [%s:%#] %v");
  spdlog::set_level(startupLogLevel(level));
  // Warnings and errors reach the disk at once, so a crash right after one still leaves it
  // in the log; everything else within a second.
  spdlog::flush_on(spdlog::level::warn);
  spdlog::flush_every(std::chrono::seconds(1));
  // The first line of every run: in a --log file that collects many, where each one begins.
  SPDLOG_INFO("===== {} {} (pid {}) =====", program, buildDescription(), processId());
  // The version alone does not say which binary wrote a log; the commit and time do.
  SPDLOG_INFO("Build: {} {}{}", buildCommit(), buildTimestamp(), isOfficialBuild() ? ", official" : "");
  return session().logPath;
}

void logSessionDetails()
{
#ifdef NDEBUG
  constexpr std::string_view BUILD{"Release"};
#else
  constexpr std::string_view BUILD{"Debug"};
#endif
  constexpr size_t CHUNK_KB{Manager::DEFAULT_CHUNK_SIZE / 1024};
  SPDLOG_INFO("Build: {}, {} {} chunks", BUILD, CHUNK_KB < 1024 ? CHUNK_KB : CHUNK_KB / 1024,
              CHUNK_KB < 1024 ? "KB" : "MB");
  SPDLOG_INFO("Logging: {} to {}", spdlog::level::to_string_view(session().startLevel),
              session().logPath.empty() ? std::string{"nowhere"} : session().logPath.string());
}

spdlog::level::level_enum sessionStartLevel()
{
  return session().startLevel;
}

bool isDetailedLogging()
{
  return spdlog::get_level() <= spdlog::level::debug;
}

void setDetailedLogging(bool enabled)
{
  if (enabled)
  {
    spdlog::set_level(spdlog::level::debug);
    SPDLOG_INFO("Detailed logging on");
  }
  else
  {
    SPDLOG_INFO("Detailed logging off");
    spdlog::set_level(spdlog::level::debug < session().startLevel ? session().startLevel
                                                                  : spdlog::level::info);
  }
}

const std::filesystem::path& sessionLogPath()
{
  return session().logPath;
}

}  // namespace fview
