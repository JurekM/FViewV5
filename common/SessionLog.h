#pragma once

#include <chrono>
#include <cstddef>
#include <filesystem>
#include <optional>
#include <string_view>

#include <spdlog/common.h>

namespace fview
{

/// @brief How long a session's log is kept. At startup every GUI deletes the logs older
/// than this, so "it happened this morning, and I have restarted since" still has its log.
constexpr std::chrono::hours SESSION_LOG_RETENTION{24};

/// @brief The level a session starts at without --log-level: "Normal" for users, one step
/// more in the in-house Debug build.
#ifdef NDEBUG
constexpr spdlog::level::level_enum DEFAULT_SESSION_LOG_LEVEL{spdlog::level::info};
#else
constexpr spdlog::level::level_enum DEFAULT_SESSION_LOG_LEVEL{spdlog::level::debug};
#endif

/// @brief A log level by its spdlog name: trace, debug, info, warn, error, critical, off
/// (also spdlog's own "warning" and "err").
/// @returns nullopt for anything else. spdlog::level::from_str() returns `off` for a name
/// it does not know, so a typo in --log-level would silently have turned logging off.
[[nodiscard]] std::optional<spdlog::level::level_enum> parseLogLevel(std::string_view name);

/// @brief Delete the session logs -- the GUI's and the CLI's, Release and Debug
/// (fview_, fview-debug_, fviewcli_, fviewcli-debug_ ... .log) -- in @p directory
/// last written more than
/// @p maxAge ago.
/// @details Each process writes its own file, so several instances never share one; and
/// nothing else is touched. A delete that fails is ignored: on Windows it means the file
/// is still open in a running instance. On Linux an open file can be deleted, so an
/// instance idle for longer than @p maxAge loses its log — accepted, rather than lock
/// files for it.
/// @returns how many logs were deleted.
std::size_t pruneSessionLogs(const std::filesystem::path& directory,
                             std::chrono::hours maxAge = SESSION_LOG_RETENTION);

/// @brief The level the startup lines are written at: the more verbose of @p requested and
/// info, or off when off was asked for. A session run at warn or error still opens with who,
/// where and how — the version, system and command line that make the rest of its log
/// readable, and that say the level was lowered. Only off means nothing at all.
[[nodiscard]] spdlog::level::level_enum startupLogLevel(spdlog::level::level_enum requested);

/// @brief Open this process's log and make it spdlog's default logger, at
/// startupLogLevel(@p level) until applySessionLogLevel() sets @p level itself.
/// @details `<temp>/fview_<UTC yyyymmdd_hhmmss>_<pid>.log`, after deleting old ones
/// (pruneSessionLogs()); the process id keeps two instances started in the same second
/// apart. Debug builds write `fview-debug_...` in the same place, under the same cleanup
/// — they used to write ./debug-fview.log, which meant development never exercised the
/// naming or the cleanup users get. (Debug *settings* stay in ./debug-fview.json: those
/// protect a developer's real settings from half-finished code.) If the file cannot be opened,
/// logging goes to a null logger for the session. Call once, first thing: anything logged
/// before it goes to spdlog's console default, which a GUI process does not have.
/// @param program names the file -- `fview_...` for the GUI, `fviewcli_...` for the CLI --
/// and the header line; both programs' files share the folder and the cleanup.
/// @param appendTo `--log <path>`: append to this file instead, never cleaned up -- one file
/// can collect many runs, each opening with its header line. Empty = a session file.
/// At level off nothing is opened: logging goes to a null logger and the path is empty.
/// Every log opens with a header line, "===== <program> <build> (pid <n>) =====", so runs
/// appended to one file can be told apart.
/// @returns the log's path, or an empty path if it could not be opened.
std::filesystem::path openSessionLog(spdlog::level::level_enum level,
                                     std::string_view program = "fview",
                                     const std::filesystem::path& appendTo = {});

/// @brief Log the session's own setup, once at startup: the build (Debug reads 4 KB chunks,
/// Release 4 MB, and they behave differently by design), the level, and where this log is.
/// Whether --log-level chose the level is in the "Option:" lines (CommandLine::log()).
/// Platform details are the GUIs' to add.
void logSessionDetails();

/// @brief End of the startup lines: from here on the session logs at the level it was given.
/// Each GUI calls it once its startup is written (paths, settings, screen, font) and before
/// it opens a file.
void applySessionLogLevel();

/// @brief The level the session started at — what Help > Detailed Logging returns to.
[[nodiscard]] spdlog::level::level_enum sessionStartLevel();

/// @brief Whether the session currently logs debug detail: Help > Detailed Logging's tick.
[[nodiscard]] bool isDetailedLogging();

/// @brief Help > Detailed Logging, for this session only. On: debug. Off: the level the
/// session started at, or info if that was itself debug or finer, since "off" has to
/// change something. Logs the switch, so a log shows where its detail starts and stops.
void setDetailedLogging(bool enabled);

/// @brief The path openSessionLog() opened; empty before it runs or if it failed.
[[nodiscard]] const std::filesystem::path& sessionLogPath();

}  // namespace fview
