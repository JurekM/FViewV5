#include "CommandLine.h"

#include <algorithm>
#include <cctype>
#include <charconv>
#include <limits>
#include <optional>
#include <string_view>

#include <spdlog/spdlog.h>

#include "BuildInfo.h"
#include "FaultInjectingChunkReader.h"  // parseFaultOffsets
#include "Manager.h"                    // createFormatter
#include "SessionLog.h"
#include "SizeParse.h"                 // parseLogLevel, DEFAULT_SESSION_LOG_LEVEL

namespace fview
{

namespace
{
/// Whether an option takes a value. Independent of its type, which is the field's.
enum class Presence
{
  None,      ///< a flag: --register
  Required,  ///< --log-level=debug or --log-level debug
  Optional,  ///< --help or --help=hex; only the = form takes the value
};

/// What applying a value came to: the value as the program will use it, for the log, or a
/// problem worded for the user.
struct Applied
{
  std::string shown{};
  std::string problem{};
};

using Apply = Applied (*)(CommandLine&, std::string_view);

struct OptionSpec
{
  std::string_view longName{};
  std::string_view shortName{};  ///< empty when there is none
  Presence presence{};
  unsigned programs{0};           ///< the programs that act on it, and list it in --help
  unsigned ignoredBy{0};          ///< the programs that accept it and do nothing with it
  std::string_view valueName{};  ///< for the help: "--formatter <name>"
  std::string_view description{};
  Apply apply{};
};

constexpr unsigned NONE{0};
constexpr unsigned GUI{static_cast<unsigned>(Program::Gui)};
constexpr unsigned CLI{static_cast<unsigned>(Program::Cli)};

std::string lower(std::string_view text)
{
  std::string result{text};
  std::transform(result.begin(), result.end(), result.begin(),
                 [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
  return result;
}

std::string inQuotes(std::string_view text)
{
  return "\"" + std::string{text} + "\"";
}

/// A size, as fview::parseSize() reads one everywhere: "9G", "1.5MB", "0x1F40", and with
/// @p fromEnd, "-4K" counting back from the end.
Applied parseSizeOption(std::string_view option, std::string_view text, uint64_t& out,
                        bool* fromEnd = nullptr)
{
  const auto size{parseSize(text, fromEnd != nullptr)};
  if (!size)
  {
    return {.problem = std::string{option} + ": " + inQuotes(text)
                       + " is not a size; e.g. 4096, 1.5MB, 9G, 0x1F40"
                       + (fromEnd != nullptr ? ", or -4K from the end" : "")};
  }
  out = size->bytes;
  if (fromEnd != nullptr)
  {
    *fromEnd = size->fromEnd;
  }
  return {.shown = (size->fromEnd ? "-" : "") + std::to_string(size->bytes)};
}

/// A line number, from 1; a negative one counts back from the end: "-100" is the last 100.
Applied parseLine(std::string_view text, uint64_t& out, bool& fromEnd)
{
  const bool negative{!text.empty() && text.front() == '-'};
  const std::string_view digits{negative ? text.substr(1) : text};
  uint64_t number{0};
  const auto [end, error]{std::from_chars(digits.data(), digits.data() + digits.size(), number)};
  if (error != std::errc{} || end != digits.data() + digits.size() || digits.empty() || number == 0)
  {
    return {.problem = "--line: " + inQuotes(text)
                       + " is not a line number; lines count from 1, and -100 is the last 100"};
  }
  out = number;
  fromEnd = negative;
  return {.shown = std::string{text}};
}

/// A whole number of lines.
Applied parseCount(std::string_view option, std::string_view text, size_t& out)
{
  size_t count{0};
  const auto [end, error]{std::from_chars(text.data(), text.data() + text.size(), count)};
  if (error != std::errc{} || end != text.data() + text.size() || text.empty())
  {
    return {.problem = std::string{option} + ": " + inQuotes(text) + " is not a whole number"};
  }
  out = count;
  return {.shown = std::to_string(count)};
}

// The one table. Each entry's apply function is where its type lives: it converts the text,
// checks it, and stores it in a typed field of CommandLine.
const std::vector<OptionSpec>& optionTable()
{
  static const std::vector<OptionSpec> TABLE{
    {.longName = "--formatter", .shortName = "-f", .presence = Presence::Required,
     .programs = GUI | CLI, .ignoredBy = NONE, .valueName = "<name>",
     .description = "Formatter: text, hex or strings",
     .apply = [](CommandLine& parsed, std::string_view value) -> Applied
     {
       const std::string name{lower(value)};
       if (Manager::createFormatter(name))
       {
         parsed.formatter = name;
         return {.shown = name};
       }
       // Not a problem of the parser's: the GUI says it, with the formatter it uses instead.
       parsed.unknownFormatter = name;
       return {.shown = name + " (unknown)"};
     }},
    {.longName = "--log-level", .shortName = "-l", .presence = Presence::Required,
     .programs = GUI | CLI, .ignoredBy = NONE, .valueName = "<level>",
     .description = "trace, debug, info, warn, error, critical or off",
     .apply = [](CommandLine& parsed, std::string_view value) -> Applied
     {
       if (const auto level{parseLogLevel(lower(value))})
       {
         parsed.logLevel = *level;
         const auto levelName{spdlog::level::to_string_view(*level)};
         return {.shown = std::string{levelName.data(), levelName.size()}};
       }
       return {.problem = "--log-level: " + inQuotes(value)
                          + " is not a level (trace, debug, info, warn, error, critical, off)"};
     }},
    {.longName = "--log", .shortName = "", .presence = Presence::Required, .programs = GUI | CLI,
     .ignoredBy = NONE, .valueName = "<file>",
     .description = "Append the log to this file, never cleaned up",
     .apply = [](CommandLine& parsed, std::string_view value) -> Applied
     {
       parsed.logFile = value;
       return {.shown = parsed.logFile};
     }},
    {.longName = "--register", .shortName = "", .presence = Presence::None, .programs = GUI,
     .ignoredBy = CLI, .valueName = "",
     .description = "Add FView to the desktop's Open With list, then exit",
     .apply = [](CommandLine& parsed, std::string_view) -> Applied
     {
       parsed.doRegister = true;
       return {};
     }},
    {.longName = "--unregister", .shortName = "", .presence = Presence::None, .programs = GUI,
     .ignoredBy = CLI, .valueName = "",
     .description = "Remove FView from the Open With list, then exit",
     .apply = [](CommandLine& parsed, std::string_view) -> Applied
     {
       parsed.doUnregister = true;
       return {};
     }},
#ifndef NDEBUG
    {"--fault-at", "", Presence::Required, GUI, CLI, "<offset,...>",
     "Debug builds: make every read covering one of these byte offsets fail",
     [](CommandLine& cl, std::string_view value) -> Applied
     {
       if (auto offsets{parseFaultOffsets(value)})
       {
         cl.faultOffsets = std::move(*offsets);
         return {.shown = std::string{value}};
       }
       return {.problem = "--fault-at: " + inQuotes(value)
                          + " is not a list of decimal offsets; no faults injected"};
     }},
#endif
    {.longName = "--output", .shortName = "-o", .presence = Presence::Required, .programs = CLI,
     .ignoredBy = GUI, .valueName = "<file>", .description = "Write to this file instead of stdout",
     .apply = [](CommandLine& parsed, std::string_view value) -> Applied
     {
       parsed.output = value;
       return {.shown = parsed.output};
     }},
    {.longName = "--config", .shortName = "", .presence = Presence::Required, .programs = CLI,
     .ignoredBy = GUI, .valueName = "<file|gui>",
     .description = "Options from a settings file; gui: the viewer's",
     .apply = [](CommandLine& parsed, std::string_view value) -> Applied
     {
       parsed.config = value;
       return {.shown = parsed.config};
     }},
    {.longName = "--set", .shortName = "", .presence = Presence::Required, .programs = CLI,
     .ignoredBy = GUI, .valueName = "<name:type=value>",
     .description = "Set a formatter option; repeatable",
     .apply = [](CommandLine& parsed, std::string_view value) -> Applied
     {
       const size_t equals{value.find('=')};
       const std::string_view key{value.substr(0, equals)};
       if (equals == std::string_view::npos || key.find(':') == std::string_view::npos)
       {
         return {.problem = "--set: " + inQuotes(value) + " is not name:type=value, e.g. wrap:bool=true"};
       }
       parsed.overrides[std::string{key}] = std::string{value.substr(equals + 1)};
       return {.shown = std::string{value}};
     }},
    // What to output, in the order it is applied. The start --
    // --position or --line, then --find and --before -- is the viewer's too: it opens there.
    // Filter and limit are fviewcli's alone, and the viewer accepts and ignores them.
    {.longName = "--position", .shortName = "", .presence = Presence::Required,
     .programs = GUI | CLI, .ignoredBy = NONE, .valueName = "<size>",
     .description = "Start at the line with this byte; -4K: from end",
     .apply = [](CommandLine& parsed, std::string_view value)
     { return parseSizeOption("--position", value, parsed.position, &parsed.positionFromEnd); }},
    {.longName = "--line", .shortName = "", .presence = Presence::Required, .programs = GUI | CLI,
     .ignoredBy = NONE, .valueName = "<n>",
     .description = "Start at this line; -100 counts from the end",
     .apply = [](CommandLine& parsed, std::string_view value) { return parseLine(value, parsed.line, parsed.lineFromEnd); }},
    {.longName = "--find", .shortName = "", .presence = Presence::Required, .programs = GUI | CLI,
     .ignoredBy = NONE, .valueName = "<text>",
     .description = "Then on to the first line containing this",
     .apply = [](CommandLine& parsed, std::string_view value) -> Applied
     {
       parsed.find = value;
       return {.shown = parsed.find};
     }},
    {.longName = "--before", .shortName = "", .presence = Presence::Required, .programs = GUI | CLI,
     .ignoredBy = NONE, .valueName = "<n>", .description = "Then move the start N lines up",
     .apply = [](CommandLine& parsed, std::string_view value) { return parseCount("--before", value, parsed.before); }},
    {.longName = "--matching", .shortName = "", .presence = Presence::Required, .programs = CLI,
     .ignoredBy = GUI, .valueName = "<text>", .description = "Write only the lines containing this",
     .apply = [](CommandLine& parsed, std::string_view value) -> Applied
     {
       parsed.matching = value;
       return {.shown = parsed.matching};
     }},
    {.longName = "--match-case", .shortName = "", .presence = Presence::None, .programs = GUI | CLI,
     .ignoredBy = NONE, .valueName = "", .description = "Case-sensitive --find and --matching",
     .apply = [](CommandLine& parsed, std::string_view) -> Applied
     {
       parsed.matchCase = true;
       return {};
     }},
    {.longName = "--count", .shortName = "", .presence = Presence::Required, .programs = CLI,
     .ignoredBy = GUI, .valueName = "<n>", .description = "Stop after N lines written",
     .apply = [](CommandLine& parsed, std::string_view value) { return parseCount("--count", value, parsed.count); }},
    {.longName = "--bytes", .shortName = "", .presence = Presence::Required, .programs = CLI,
     .ignoredBy = GUI, .valueName = "<size>",
     .description = "Stop before the first line N bytes past the start",
     .apply = [](CommandLine& parsed, std::string_view value) { return parseSizeOption("--bytes", value, parsed.bytes); }},
    {.longName = "--help", .shortName = "-h", .presence = Presence::Optional, .programs = GUI | CLI,
     .ignoredBy = NONE, .valueName = "", .description = "Show this help and exit",
     .apply = [](CommandLine& parsed, std::string_view value) -> Applied
     {
       parsed.helpRequested = true;
       parsed.helpTopic = lower(value);
       return {.shown = parsed.helpTopic};
     }},
    {.longName = "--version", .shortName = "", .presence = Presence::None, .programs = GUI | CLI,
     .ignoredBy = NONE, .valueName = "", .description = "Show the version and exit",
     .apply = [](CommandLine& parsed, std::string_view) -> Applied
     {
       parsed.versionRequested = true;
       return {};
     }},
  };
  return TABLE;
}

/// The option @p name, if @p program acts on it or accepts it; nullptr if it does not know it.
const OptionSpec* findOption(std::string_view name, Program program)
{
  for (const OptionSpec& spec : optionTable())
  {
    if (((spec.programs | spec.ignoredBy) & static_cast<unsigned>(program)) != 0
        && (name == spec.longName || (!spec.shortName.empty() && name == spec.shortName)))
    {
      return &spec;
    }
  }
  return nullptr;
}

// A '-' followed by a digit is a value, never an option: "--line -100" works as "--line=-100"
// does. No option may have a digit for a short name.
bool looksLikeOption(std::string_view arg)
{
  return 1 < arg.size() && arg.front() == '-' && std::isdigit(static_cast<unsigned char>(arg[1])) == 0;
}

std::string_view programName(Program program)
{
  return program == Program::Cli ? "fviewcli" : "fview";
}

void takePositionals(CommandLine& parsed, const std::vector<std::string>& positionals, Program program)
{
  if (program == Program::Gui)
  {
    if (!positionals.empty())
    {
      parsed.file = positionals.front();
      parsed.recognised.emplace_back("file", parsed.file);
    }
    // The shell has already split an unquoted name with spaces and thrown away how many
    // there were, so the pieces cannot be joined back correctly: say so instead.
    for (size_t i{1}; i < positionals.size(); ++i)
    {
      parsed.problems.push_back("Unexpected argument " + inQuotes(positionals[i])
                            + ", ignored \xE2\x80\x94 put quotes around a file name that contains spaces");
    }
    return;
  }

  if (positionals.empty())
  {
    if (!parsed.helpRequested && !parsed.versionRequested)
    {
      parsed.problems.emplace_back("No input: name a file or a URL");
    }
  }
  else
  {
    parsed.file = positionals.front();
    parsed.recognised.emplace_back("file", parsed.file);
  }
  for (size_t i{1}; i < positionals.size(); ++i)
  {
    parsed.problems.push_back("Unexpected argument " + inQuotes(positionals[i])
                          + " \xE2\x80\x94 put quotes around a file name that contains spaces");
  }
}

/// Options that do not go together, for both programs: the viewer opens at the start too.
void checkCombinations(CommandLine& parsed)
{
  // Two starts: by byte or by line, not both. Given, not merely non-zero -- 0 is a position.
  const auto given{[&parsed](std::string_view name)
                   {
                     return std::any_of(parsed.recognised.begin(), parsed.recognised.end(),
                                        [name](const auto& option) { return option.first == name; });
                   }};
  if (given("--position") && given("--line"))
  {
    parsed.problems.emplace_back("--position and --line both say where to start: give one");
  }
}
}  // namespace

CommandLine::CommandLine(const std::vector<std::string>& args, Program program)
  : _program{program}
{
  CommandLine& parsed{*this};
  // The one default. The GUI always logs; the CLI only when asked.
  parsed.logLevel = program == Program::Cli ? spdlog::level::off : DEFAULT_SESSION_LOG_LEVEL;
  // The GUI starts anyway and says what it left out; the CLI stops, so nothing is "ignored".
  const std::string leftOut{program == Program::Gui ? ", ignored" : ""};

  std::vector<std::string> positionals{};
  bool optionsEnded{false};
  for (size_t i{0}; i < args.size(); ++i)
  {
    const std::string_view arg{args[i]};
    if (!optionsEnded && arg == "--")
    {
      optionsEnded = true;
      continue;
    }
    if (optionsEnded || !looksLikeOption(arg))
    {
      positionals.emplace_back(arg);
      continue;
    }

    const size_t equals{arg.find('=')};
    const std::string_view name{arg.substr(0, equals)};
    const std::optional<std::string_view> inlineValue{
      equals == std::string_view::npos ? std::nullopt : std::optional{arg.substr(equals + 1)}};

    const OptionSpec* spec{findOption(name, program)};
    if (spec == nullptr)
    {
      parsed.problems.push_back("Unknown option " + inQuotes(arg) + leftOut);
      continue;
    }

    std::string_view value{};
    switch (spec->presence)
    {
    case Presence::None:
      if (inlineValue)
      {
        parsed.problems.push_back(std::string{spec->longName} + " takes no value: " + inQuotes(arg) + leftOut);
        continue;
      }
      break;
    case Presence::Required:
      if (inlineValue)
      {
        value = *inlineValue;
      }
      else if (i + 1 < args.size() && !looksLikeOption(args[i + 1]))
      {
        value = args[++i];
      }
      else
      {
        parsed.problems.push_back(std::string{spec->longName} + " needs a value " + std::string{spec->valueName}
                              + leftOut);
        continue;
      }
      break;
    case Presence::Optional:
      value = inlineValue.value_or(std::string_view{});
      break;
    }

    // Accepted and ignored: the value is taken, so it is not read as the file, and logged.
    if ((spec->programs & static_cast<unsigned>(program)) == 0)
    {
      parsed.ignored.emplace_back(std::string{spec->longName}, std::string{value});
      continue;
    }

    const Applied applied{spec->apply(parsed, value)};
    if (applied.problem.empty())
    {
      parsed.recognised.emplace_back(std::string{spec->longName}, applied.shown);
    }
    else
    {
      parsed.problems.push_back(applied.problem);
    }
  }

  takePositionals(parsed, positionals, program);
  checkCombinations(parsed);

  // --log alone asks for a log, at the default level; -l says which.
  const bool levelGiven{std::any_of(parsed.recognised.begin(), parsed.recognised.end(),
                                    [](const auto& option) { return option.first == "--log-level"; })};
  if (!parsed.logFile.empty() && !levelGiven)
  {
    parsed.logLevel = DEFAULT_SESSION_LOG_LEVEL;
  }
}

// How fviewcli chooses what to output --
// --find and --before are part of the start, only --count and --bytes limit, and ERROR lines
// count toward --count. Every line fits 80 columns.
constexpr std::string_view CLI_GUIDE{R"(
How fviewcli chooses what to output

Every position and count is in formatted lines: what the viewer shows. With the
text formatter and wrap off, that is a line of the file; with wrap on, a piece
of a long line cut to the wrap width; in a hex dump, one row of bytes.

1. Where to start. At the top of the file, unless one of these says otherwise:
     --position 9G     the line containing byte 9 GB; -4K counts from the end
     --line 1200       line 1,200; --line -100 starts 100 lines before the end
   Give one or the other, not both. Two options then move the start:
     --find TEXT       on, to the first line containing TEXT. If none does,
                       nothing is written and the exit code is 1.
     --before N        up N lines, to show the lead-up to where it landed --
                       after --find, or after a start alone.

2. What to write. Every line from the start to the end of the file, or:
     --matching TEXT   only the lines containing TEXT
   --find and --matching ignore case unless --match-case is given.

3. When to stop. Only these limit the output; a start never does:
     --count N         after N lines written (with --matching, N that match)
     --bytes SIZE      before the first line starting SIZE or more past the
                       start; a line is written whole or not at all
   So --line -1000 --find X runs from the match to the end of the file, not to
   the end of those 1,000 lines.

A part of the file that cannot be read is written as one line beginning
"ERROR:", which counts toward --count, and the run carries on.

Examples:
  fviewcli --count 20 app.log
      the first 20 lines
  fviewcli --line -20 app.log
      the last 20 lines
  fviewcli --position 9G --before 10 --count 50 app.log
      50 lines, starting 10 lines before the one at 9 GB
  fviewcli --find Exception --before 5 --count 20 app.log
      the first Exception with the 5 lines before it, 20 lines in all
  fviewcli --line -1000 --find Exception app.log
      from the first Exception in the last 1,000 lines, to the end
  fviewcli --matching ERROR --count 10 app.log
      the first 10 lines containing ERROR
  fviewcli --set wrap:bool=true --matching "error message" page.html
      of a page written on one line, only the wrapped pieces that mention it

Sizes: 4096, 9G, 4K, 1.5MB, 500kb, 0x1F40. K, M, G and T in any case, with or
without a B; a fraction is rounded down to a whole byte.

Exit codes: 0 written, 1 nothing found, 2 error, 3 written with read errors.

Each formatter's options: --help=<formatter>, e.g. --help=hex.
Documentation: https://github.com/JurekM/FViewV5
)"};

std::string CommandLine::helpText() const
{
  const Program program{_program};
  std::vector<std::pair<std::string, std::string_view>> rows{};
  size_t width{0};
  for (const OptionSpec& spec : optionTable())
  {
    if ((spec.programs & static_cast<unsigned>(program)) == 0)
    {
      continue;
    }
    std::string left{spec.shortName.empty() ? "    " : std::string{spec.shortName} + ", "};
    left += spec.longName;
    if (!spec.valueName.empty())
    {
      left += " " + std::string{spec.valueName};
    }
    width = std::max(width, left.size());
    rows.emplace_back(std::move(left), spec.description);
  }

  std::string text{"Usage: " + std::string{programName(program)}
                   + (program == Program::Cli ? " [options] <file | url>\n"
                                              : " [options] [file]\n")};
  if (program == Program::Cli)
  {
    text += "\nWrites the input, formatted as the viewer shows it, to stdout or a file.\n";
  }
  text += "\nOptions:\n";
  for (const auto& [left, description] : rows)
  {
    text += "  " + left + std::string(width - left.size() + 2, ' ') + std::string{description} + "\n";
  }
  if (program == Program::Cli)
  {
    text += CLI_GUIDE;
  }
  return text;
}

std::string CommandLine::versionText() const
{
  return std::string{programName(_program)} + " " + buildDescription();
}

void CommandLine::log() const
{
  for (const auto& [name, value] : recognised)
  {
    if (value.empty())
    {
      SPDLOG_INFO("Option: {}", name);
    }
    else
    {
      SPDLOG_INFO("Option: {} = {}", name, value);
    }
  }
  for (const auto& [name, value] : ignored)
  {
    SPDLOG_INFO("Option: {}{}{} (ignored by {})", name, value.empty() ? "" : " = ", value,
                programName(_program));
  }
  for (const std::string& problem : problems)
  {
    SPDLOG_WARN("Command line: {}", problem);
  }
}

}  // namespace fview
