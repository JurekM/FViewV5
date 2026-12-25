// main.cpp -- fviewcli: FView's formatters on the command line.
// Reads top to bottom as what it does; the parse is common/CommandLine.h's, the walk common/ExportRange.h's -- the GUIs'
// Export uses it too.

#include <chrono>
#include <exception>
#include <filesystem>
#include <iostream>
#include <string>
#include <vector>

#include <spdlog/spdlog.h>

#ifdef _WIN32
#include <windows.h>
#endif

#include <AppPaths.h>
#include <CommandLine.h>
#include <ExportRange.h>
#include <FormatterOptionsImpl.h>
#include <Manager.h>
#include <ReadErrorTally.h>
#include <SessionLog.h>
#include <SettingsManager.h>

#include "Output.h"

namespace
{
// grep's convention, which scripts already understand, plus one for read errors.
constexpr int EXIT_WRITTEN{0};
constexpr int EXIT_NOTHING_FOUND{1};
constexpr int EXIT_ERROR{2};
constexpr int EXIT_READ_ERRORS{3};

/// How a run ended: the exit code, and one line for the log's closing "Done:".
struct Outcome
{
  int code{EXIT_WRITTEN};
  std::string summary{};
};

Outcome fail(const std::string& message)
{
  std::cerr << "fviewcli: " << message << "\n";
  return {.code = EXIT_ERROR, .summary = "error: " + message};
}

/// --help=<formatter>: the formatter's options and their defaults.
std::string formatterHelp(const std::string& name)
{
  const auto formatter{fview::Manager::createFormatter(name)};
  if (!formatter)
  {
    return "Unknown formatter \"" + name + "\". Formatters: text, hex, strings\n";
  }
  fview::FormatterOptions options{formatter->getOptions()};
  fview::optionNames::removeRuntimeOptions(options);  // "*" keys are the GUI's, injected at run time
  std::string text{"Options of the " + name + " formatter, for --set (default in brackets):\n"};
  for (const auto& [key, value] : options)
  {
    text += "  " + key + std::string(key.size() < 24 ? 24 - key.size() : 1, ' ') + "[" + value + "]\n";
  }
  return text;
}

/// Where the manual would be: fview.html beside this executable.
std::filesystem::path manualPath()
{
#ifdef _WIN32
  std::wstring path(MAX_PATH, L'\0');
  path.resize(GetModuleFileNameW(nullptr, path.data(), static_cast<DWORD>(path.size())));
  const std::filesystem::path executable{path};
#else
  std::error_code error{};
  const std::filesystem::path executable{std::filesystem::read_symlink("/proc/self/exe", error)};
#endif
  return executable.parent_path() / "fview.html";
}

/// --help=manual: the manual's path, for a browser -- a command-line tool does not start one.
int manualHelp()
{
  const std::filesystem::path path{manualPath()};
  if (!std::filesystem::exists(path))
  {
    std::cerr << "fviewcli: the manual is not installed; it would be " << path.string() << "\n";
    return EXIT_ERROR;
  }
  std::cout << path.string() << "\n";
  return EXIT_WRITTEN;
}

/// The formatter's options: its built-in defaults, a settings file's when --config names one
/// ("gui" for the viewer's own, read and never written), then each --set.
bool formatterOptions(const fview::CommandLine& commandLine, const std::string& formatter,
                      fview::FormatterOptions& options, std::string& error)
{
  if (!commandLine.config.empty())
  {
    const std::filesystem::path path{commandLine.config == "gui" ? fview::getAppPaths().settingsFile
                                                                 : std::filesystem::path{commandLine.config}};
    if (!std::filesystem::exists(path))
    {
      error = "--config: " + path.string() + " does not exist";
      return false;
    }
    const fview::Settings settings{fview::SettingsManager::load(path)};
    if (const auto it{settings.formatting.find(formatter)}; it != settings.formatting.end())
    {
      options = it->second.options;
    }
  }
  for (const auto& [key, value] : commandLine.overrides)
  {
    options[key] = value;
  }
  return true;
}

/// Everything after the parse: the formatter, the input, the output and the walk.
Outcome run(const fview::CommandLine& commandLine)
{
  // A mistake on the command line stops it (the GUIs only report theirs).
  if (!commandLine.problems.empty())
  {
    for (const std::string& problem : commandLine.problems)
    {
      std::cerr << "fviewcli: " << problem << "\n";
    }
    std::cerr << "Try 'fviewcli --help'.\n";
    return {.code = EXIT_ERROR, .summary = "error: " + commandLine.problems.front()};
  }
  if (!commandLine.unknownFormatter.empty())
  {
    return fail("unknown formatter \"" + commandLine.unknownFormatter + "\"; formatters: text, hex, strings");
  }

  const std::string formatter{commandLine.formatter.empty() ? std::string{"text"} : commandLine.formatter};
  fview::FormatterOptions options{};
  if (std::string error{}; !formatterOptions(commandLine, formatter, options, error))
  {
    return fail(error);
  }

  // The input first: the output is not created for an input that cannot be read.
  fview::Manager manager{};
  const auto info{manager.start(commandLine.file, "auto", formatter, options, 0, 0, 0)};
  if (!info.exists)
  {
    return fail(commandLine.file + ": " + (info.errorMessage.empty() ? "cannot be read" : info.errorMessage));
  }
  SPDLOG_INFO("Input: {}, {} bytes, formatter {}", commandLine.file, info.fileSize, formatter);

  Output output{};
  if (std::string error{}; !output.open(commandLine.output, error))
  {
    return fail(error);
  }
  SPDLOG_INFO("Output: {}", commandLine.output.empty() ? std::string{"stdout"} : commandLine.output);
  const fview::ExportResult result{fview::exportRange(manager, fview::rangeFrom(commandLine), output.stream())};
  if (std::string error{}; !output.close(error) || !result.error.empty())
  {
    return fail(error.empty() ? result.error : error);
  }

  // What the run did, at info: a log of many runs then reads as what each did, not only as
  // reads at debug.
  // The start as it was asked for, and where it landed.
  const fview::ExportRange range{fview::rangeFrom(commandLine)};
  if (result.startPastEnd)
  {
    fview::StartResult start{};
    start.linesInFile = result.linesInFile;
    const std::string pastEnd{fview::startPastEndText(range, start, info.fileSize)};
    std::cerr << "fviewcli: " << pastEnd << "\n";
    SPDLOG_INFO("Start: {}", pastEnd);
    return {.code = EXIT_NOTHING_FOUND, .summary = "0 lines written, " + pastEnd};
  }
  const std::string asked{fview::describeStart(range)};
  SPDLOG_INFO("Start: {}offset {}", asked.empty() ? "" : asked + ", ", result.start);
  if (!commandLine.find.empty())
  {
    if (result.foundAt)
    {
      SPDLOG_INFO("Find: \"{}\" found at offset {}", commandLine.find, *result.foundAt);
    }
    else
    {
      SPDLOG_INFO("Find: \"{}\" not found", commandLine.find);
    }
  }

  std::string summary{std::to_string(result.linesWritten)
                      + (result.linesWritten == 1 ? " line written" : " lines written")};
  if (const std::string errors{fview::summarizeReadErrors(result.readErrors)}; !errors.empty())
  {
    std::cerr << "fviewcli: " << errors << "\n";
    SPDLOG_WARN("Read errors: {}", errors);
    summary += ", " + errors;
  }
  if (!result.found)
  {
    return {.code = EXIT_NOTHING_FOUND, .summary = summary + ", nothing found"};
  }
  return {.code = result.readErrors.any() ? EXIT_READ_ERRORS : EXIT_WRITTEN, .summary = summary};
}

/// Everything main does; main only keeps an exception from escaping it.
int runProgram(int argc, char* argv[])
{
  // UTF-8 arguments: on Windows the manifest's code page makes argv UTF-8 (windows/fview.manifest).
  const std::vector<std::string> args(argv + 1, argv + argc);
  const fview::CommandLine commandLine{args, fview::Program::Cli};
  if (commandLine.helpRequested && commandLine.helpTopic == "manual")
  {
    return manualHelp();
  }
  if (commandLine.helpRequested)
  {
    std::cout << (commandLine.helpTopic.empty() ? commandLine.helpText()
                                                : formatterHelp(commandLine.helpTopic));
    return EXIT_WRITTEN;
  }
  if (commandLine.versionRequested)
  {
    std::cout << commandLine.versionText() << "\n";
    return EXIT_WRITTEN;
  }

  // No log unless asked: -l for a session file in the temp folder, --log to append to a file
  // of the user's. At level off nothing is opened. A log never goes to stderr, which is the
  // user's -- only its path does, at the end.
  const std::filesystem::path logPath{fview::openSessionLog(commandLine.logLevel, "fviewcli",
                                                            commandLine.logFile)};
  std::string raw{"fviewcli"};
  for (const std::string& arg : args)
  {
    raw += " " + arg;
  }
  SPDLOG_INFO("Command line: {}", raw);
  commandLine.log();
  fview::logSessionDetails();
  fview::applySessionLogLevel();

  const auto started{std::chrono::steady_clock::now()};
  const Outcome outcome{run(commandLine)};
  const auto elapsed{std::chrono::duration_cast<std::chrono::milliseconds>(
                       std::chrono::steady_clock::now() - started).count()};
  // The last line of every run: in a --log file that collects many, how each one ended.
  SPDLOG_INFO("Done: {}; exit code {}, {} ms", outcome.summary, outcome.code, elapsed);
  spdlog::default_logger()->flush();
  if (!logPath.empty())
  {
    std::cerr << "fviewcli: log in " << logPath.string() << "\n";
  }
  return outcome.code;
}
}  // namespace

// An exception that escaped would end the program with no message on Windows and an exit code
// fviewcli does not document (0xC0000409 there, SIGABRT on Linux). Report it as the error it is.
// clang-tidy follows a throw through runProgram() without seeing the catch (...) that ends it.
int main(int argc, char* argv[])  // NOLINT(bugprone-exception-escape)
{
  try
  {
    return runProgram(argc, argv);
  }
  catch (const std::exception& ex)
  {
    std::cerr << "fviewcli: " << ex.what() << "\n";
  }
  catch (...)
  {
    std::cerr << "fviewcli: unexpected error\n";
  }
  return EXIT_ERROR;
}
