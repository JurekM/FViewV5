// CommandLine.h
// The command line of both programs -- the GUIs and the CLI -- parsed in one place: one table
// of options, one typed result.
// A program constructs one from its arguments -- UTF-8, without its own name -- and reads what
// they asked for and what was wrong with them; it never parses an argument itself:
//
//   const fview::CommandLine commandLine{args, fview::Program::Gui};
//   if (commandLine.helpRequested) { show(commandLine.helpText()); }
//   commandLine.log();
//
// The fields are public and plain, read freely; declaring the object const is what keeps them
// as parsed. The option table and every step of the parse are private to CommandLine.cpp.

#pragma once

#include <cstdint>
#include <string>
#include <utility>
#include <vector>

#include <spdlog/common.h>

#include "Formatter.h"  // FormatterOptions

namespace fview
{

/// Which program is parsing. Each option in the table says, for each program, whether it acts
/// on it, accepts and ignores it -- so one command line runs both, for testing -- or does not
/// know it, which is a problem.
enum class Program : unsigned
{
  Gui = 1,
  Cli = 2,
};

/// What the command line asked for. Empty or 0 means absent; the one default -- the log
/// level -- is the program's, set before any argument is read.
class CommandLine
{
public:
  /// @brief Parse @p args -- UTF-8, without the program's own name -- for @p program.
  /// Never fails: mistakes are recorded in `problems`.
  CommandLine(const std::vector<std::string>& args, Program program);

  /// @brief The usage text for this program, generated from the option table.
  [[nodiscard]] std::string helpText() const;

  /// @brief One line, as `python --version` prints: "fview 5.0.0", or for a build that is
  ///        not an official release "fview 5.0.0 dev-1367 ...".
  [[nodiscard]] std::string versionText() const;

  /// @brief Log the parse once the log is open: each option recognised, then each problem at
  ///        warn. Both GUIs call it right after their "Command line:" line.
  void log() const;

  // Both programs
  /// The GUI's default is DEFAULT_SESSION_LOG_LEVEL; the CLI's is off -- it logs only when
  /// asked, by -l or by --log, which alone means the default level.
  spdlog::level::level_enum logLevel{spdlog::level::info};
  std::string logFile{};         ///< --log: append to this file instead of a session file
  bool helpRequested{false};
  std::string helpTopic{};       ///< --help=<formatter>: the CLI's per-formatter help
  bool versionRequested{false};

  // Both programs: the input and how it is formatted
  std::string file{};             ///< the GUI may have none; the CLI must have one
  std::string formatter{};        ///< lower-cased, and a formatter that exists
  std::string unknownFormatter{}; ///< -f named one that does not: the GUI says what it uses
                                  ///< instead, the CLI stops

  // GUI
  bool doRegister{false};
  bool doUnregister{false};
  std::vector<uint64_t> faultOffsets{};  ///< --fault-at, Debug builds only

  // CLI: where the output goes, how it is
  // formatted, and what to output -- start, find, filter and limit, applied in that order.
  std::string output{};           ///< -o: a file; empty = stdout
  std::string config{};           ///< a settings file, or "gui" for the GUI's own
  FormatterOptions overrides{};   ///< --set=name:type=value, repeatable
  uint64_t position{0};           ///< 1. start at the line containing this byte...
  bool positionFromEnd{false};    ///<    counted back from the end ("-4K")
  uint64_t line{0};               ///<    ...or at this formatted line, from 1...
  bool lineFromEnd{false};        ///<    counted back from the end ("-100": the last 100)
  std::string find{};             ///<    then on to the first line containing this,
  size_t before{0};               ///<    then N lines up, from any start
  std::string matching{};         ///< 2. write only the lines containing this
  bool matchCase{false};          ///<    case-sensitive find and matching
  size_t count{0};                ///< 3. stop after N lines written; 0 = no limit
  uint64_t bytes{0};              ///<    or N source bytes; 0 = no limit

  /// Each option recognised, with its value as the program will use it -- for the log.
  std::vector<std::pair<std::string, std::string>> recognised{};
  /// Each option this program accepts and ignores, with its value as given -- for the log.
  std::vector<std::pair<std::string, std::string>> ignored{};
  /// Each mistake, worded for the user: the GUI shows them, the CLI stops on them.
  std::vector<std::string> problems{};

private:
  Program _program{Program::Gui};
};

}  // namespace fview
