#include <gtest/gtest.h>

#include <algorithm>
#include <string>
#include <vector>

#include "BuildInfo.h"
#include "CommandLine.h"
#include "ExportRange.h"
#include "SessionLog.h"

using namespace fview;

namespace
{
bool hasProblem(const CommandLine& parsed, const std::string& fragment)
{
  return std::any_of(parsed.problems.begin(), parsed.problems.end(),
                     [&](const std::string& problem) { return problem.find(fragment) != std::string::npos; });
}
}  // namespace

// The same spellings for every option.
TEST(CommandLineTests, Spellings_AllMeanTheSame)
{
  for (const std::vector<std::string>& args : {std::vector<std::string>{"-f", "hex"},
                                              std::vector<std::string>{"-f=hex"},
                                              std::vector<std::string>{"--formatter", "hex"},
                                              std::vector<std::string>{"--formatter=HEX"}})
  {
    const CommandLine parsed{args, Program::Gui};
    EXPECT_EQ("hex", parsed.formatter) << args.front();
    EXPECT_TRUE(parsed.problems.empty()) << args.front();
  }
}

TEST(CommandLineTests, File_IsTheFirstPositional_ExtrasAreReportedWithTheQuotingHint)
{
  const CommandLine parsed{{"D:\\My", "Report.txt", "-f", "text"}, Program::Gui};
  EXPECT_EQ("D:\\My", parsed.file);
  EXPECT_EQ("text", parsed.formatter);
  ASSERT_EQ(1U, parsed.problems.size());
  EXPECT_TRUE(hasProblem(parsed, "Unexpected argument \"Report.txt\", ignored"));
  EXPECT_TRUE(hasProblem(parsed, "put quotes around a file name that contains spaces"));
}

TEST(CommandLineTests, DoubleDash_EndsOptions)
{
  const CommandLine parsed{{"--", "-odd-name.txt"}, Program::Gui};
  EXPECT_EQ("-odd-name.txt", parsed.file);
  EXPECT_TRUE(parsed.problems.empty());
}

// An option neither program knows is a problem. The other program's options are accepted
// and ignored instead (OneCommandLine_ForBothPrograms): never applied, never a problem.
TEST(CommandLineTests, UnknownOptions_AreReported)
{
  const CommandLine gui{{"--formaterr=hex", "--bytes=10", "-fhex", "-v"}, Program::Gui};
  EXPECT_TRUE(hasProblem(gui, "Unknown option \"--formaterr=hex\""));
  EXPECT_TRUE(hasProblem(gui, "Unknown option \"-fhex\"")) << "a value stuck to the flag";
  EXPECT_TRUE(hasProblem(gui, "Unknown option \"-v\""));
  EXPECT_FALSE(hasProblem(gui, "--bytes")) << "fviewcli's: accepted and ignored";
  EXPECT_EQ(0U, gui.bytes);
}

TEST(CommandLineTests, Values_MissingOrUnwanted_AreReported)
{
  const CommandLine missing{{"--log-level", "--register"}, Program::Gui};
  EXPECT_TRUE(hasProblem(missing, "--log-level needs a value"));
  EXPECT_TRUE(missing.doRegister) << "the option after it is not swallowed as its value";

  const CommandLine unwanted{{"--register=yes"}, Program::Gui};
  EXPECT_TRUE(hasProblem(unwanted, "--register takes no value"));
  EXPECT_FALSE(unwanted.doRegister);
}

// The log level is the one field with a default, and the default is the program's.
TEST(CommandLineTests, LogLevel_DefaultIsTheProgramsOwn_AndAnUnknownNameIsAProblem)
{
  EXPECT_EQ(DEFAULT_SESSION_LOG_LEVEL, CommandLine({}, Program::Gui).logLevel);
  EXPECT_EQ(spdlog::level::off, CommandLine({}, Program::Cli).logLevel) << "the CLI logs only when asked";
  EXPECT_EQ(DEFAULT_SESSION_LOG_LEVEL, CommandLine({"--log", "run.log"}, Program::Cli).logLevel)
    << "--log alone: the default level";
  EXPECT_EQ(spdlog::level::warn, CommandLine({"--log=run.log", "-l", "warn"}, Program::Cli).logLevel);
  EXPECT_EQ("run.log", CommandLine({"--log", "run.log"}, Program::Gui).logFile);
  EXPECT_EQ(spdlog::level::debug, CommandLine({"--log-level=DEBUG"}, Program::Gui).logLevel);
  EXPECT_EQ(spdlog::level::trace, CommandLine({"-l=trace"}, Program::Gui).logLevel);
  EXPECT_EQ(spdlog::level::err, CommandLine({"-l", "error"}, Program::Cli).logLevel);

  const CommandLine typo{{"--log-level=loud"}, Program::Gui};
  EXPECT_EQ(DEFAULT_SESSION_LOG_LEVEL, typo.logLevel) << "a typo never silences the log";
  EXPECT_TRUE(hasProblem(typo, "\"loud\" is not a level"));
}

// Not a parser problem: the GUI words it with the formatter it actually uses.
TEST(CommandLineTests, UnknownFormatter_IsSetApart_NotApplied)
{
  const CommandLine parsed{{"-f", "Bogus"}, Program::Gui};
  EXPECT_EQ("", parsed.formatter);
  EXPECT_EQ("bogus", parsed.unknownFormatter);
  EXPECT_TRUE(parsed.problems.empty());
}

// fviewcli: one input, -f as the GUI's, and the four steps.
TEST(CommandLineTests, Cli_InputOutputFormattingAndTheFourSteps)
{
  const CommandLine parsed{
    {"in.log", "-f", "HEX", "-o", "out.txt", "--config=gui", "--set=wrap:bool=true",
     "--position=1MB", "--find", "error", "--before=3", "--matching=disk", "--match-case",
     "--count=10", "--bytes", "2kb"},
    Program::Cli};
  EXPECT_TRUE(parsed.problems.empty()) << parsed.problems.front();
  EXPECT_EQ("in.log", parsed.file);
  EXPECT_EQ("hex", parsed.formatter);
  EXPECT_EQ("out.txt", parsed.output);
  EXPECT_EQ("gui", parsed.config);
  EXPECT_EQ("true", parsed.overrides.at("wrap:bool"));
  EXPECT_EQ(1048576U, parsed.position);
  EXPECT_EQ("error", parsed.find);
  EXPECT_EQ(3U, parsed.before);
  EXPECT_EQ("disk", parsed.matching);
  EXPECT_TRUE(parsed.matchCase);
  EXPECT_EQ(10U, parsed.count);
  EXPECT_EQ(2048U, parsed.bytes);

  const CommandLine last{{"in.log", "--line", "-50"}, Program::Cli};
  EXPECT_EQ(50U, last.line);
  EXPECT_TRUE(last.lineFromEnd) << "--line -50: the last 50";
  EXPECT_FALSE(CommandLine({"in.log", "--line=1200"}, Program::Cli).lineFromEnd);
  EXPECT_EQ("", CommandLine({"in.log"}, Program::Cli).output) << "stdout unless -o";
}

TEST(CommandLineTests, Cli_MistakesAreProblems)
{
  const CommandLine parsed{{"--bytes=10XB", "--count=x", "--set=wrap", "--line=0"}, Program::Cli};
  EXPECT_TRUE(hasProblem(parsed, "--bytes: \"10XB\" is not a size"));
  EXPECT_TRUE(hasProblem(parsed, "--count: \"x\" is not a whole number"));
  EXPECT_TRUE(hasProblem(parsed, "--line: \"0\" is not a line number"));
  EXPECT_TRUE(hasProblem(parsed, "--set: \"wrap\" is not name:type=value"));
  EXPECT_TRUE(hasProblem(parsed, "No input"));

  EXPECT_TRUE(hasProblem(CommandLine({"a.log", "b.log"}, Program::Cli), "Unexpected argument \"b.log\""));
  EXPECT_TRUE(hasProblem(CommandLine({"a.log", "--position=0", "--line=2"}, Program::Cli),
                         "--position and --line"))
    << "given, not merely non-zero: 0 is a position";
  EXPECT_TRUE(CommandLine({"a.log", "--before=2"}, Program::Cli).problems.empty())
    << "--before moves any start up, not only a found one";
  EXPECT_EQ("bogus", CommandLine({"a.log", "-f", "bogus"}, Program::Cli).unknownFormatter)
    << "set apart, as for the GUI: the CLI stops on it";

  EXPECT_FALSE(hasProblem(CommandLine({"a.log", "--bogus"}, Program::Cli), "ignored"))
    << "the CLI stops on a mistake, so it does not say it ignored one";
  EXPECT_TRUE(CommandLine({"--help"}, Program::Cli).problems.empty()) << "help needs no input";
}

TEST(CommandLineTests, HelpAndVersion)
{
  const CommandLine help{{"-h"}, Program::Gui};
  EXPECT_TRUE(help.helpRequested);
  EXPECT_EQ("hex", CommandLine({"--help=HEX"}, Program::Cli).helpTopic);
  EXPECT_TRUE(CommandLine({"--version"}, Program::Gui).versionRequested);

  // The help is generated from the table, per program.
  const std::string gui{CommandLine({}, Program::Gui).helpText()};
  EXPECT_NE(std::string::npos, gui.find("-f, --formatter <name>"));
  EXPECT_NE(std::string::npos, gui.find("-l, --log-level <level>"));
  EXPECT_EQ(std::string::npos, gui.find("--bytes"));
  const std::string cli{CommandLine({}, Program::Cli).helpText()};
  EXPECT_NE(std::string::npos, cli.find("Usage: fviewcli [options] <file | url>"));
  EXPECT_NE(std::string::npos, cli.find("-o, --output <file>"));
  EXPECT_NE(std::string::npos, cli.find("-f, --formatter <name>"));
  EXPECT_NE(std::string::npos, cli.find("--bytes <size>"));
  EXPECT_EQ(std::string::npos, cli.find("--register"));

  EXPECT_EQ(0U, CommandLine({}, Program::Cli).versionText().find("fviewcli "));
  EXPECT_EQ(0U, CommandLine({}, Program::Gui).versionText().find("fview "));
}

// A release reads just its number; any other build says it is one, and which.
TEST(CommandLineTests, Version_IsJustTheNumberOnlyInAnOfficialBuild)
{
  const std::string version{fview::buildVersion()};
  ASSERT_EQ(2, std::count(version.begin(), version.end(), '.')) << version;  // a.b.c
  EXPECT_EQ('5', version.front()) << "the major version is the generation";

  const std::string described{fview::buildDescription()};
  const std::string text{CommandLine({}, Program::Cli).versionText()};
  if (fview::isOfficialBuild())
  {
    EXPECT_EQ(version, described);
    EXPECT_EQ("fviewcli " + version, text);
    EXPECT_EQ(0, fview::buildNumber());
    EXPECT_EQ(std::string::npos, std::string{fview::buildCommit()}.find("dirty"));
  }
  else
  {
    EXPECT_EQ(0U, described.find(version + " dev-")) << described;
    EXPECT_EQ("fviewcli " + described, text);
  }
}

// What the log shows: each option with its value as the program will use it.
TEST(CommandLineTests, Recognised_ShowsValuesAsUsed)
{
  const CommandLine parsed{{"-f", "HEX", "--log-level=Debug", "a.txt"}, Program::Gui};
  const std::vector<std::pair<std::string, std::string>> expected{
    {"--formatter", "hex"}, {"--log-level", "debug"}, {"file", "a.txt"}};
  EXPECT_EQ(expected, parsed.recognised);
}

#ifndef NDEBUG
TEST(CommandLineTests, FaultAt_ParsedToOffsets_OrAProblem)
{
  EXPECT_EQ((std::vector<uint64_t>{8000, 50000}),
            CommandLine({"--fault-at=8000,50000"}, Program::Gui).faultOffsets);
  const CommandLine bad{{"--fault-at=0x1F40"}, Program::Gui};
  EXPECT_TRUE(bad.faultOffsets.empty());
  EXPECT_TRUE(hasProblem(bad, "not a list of decimal offsets"));
}
#endif

// The shared size parser, and "-<digit>" is a value.
TEST(CommandLineTests, Sizes_TheSharedParser_AndNegativeValues)
{
  const CommandLine parsed{{"a.log", "--position", "-4K", "--bytes", "1.5mb"}, Program::Cli};
  EXPECT_TRUE(parsed.problems.empty()) << parsed.problems.front();
  EXPECT_EQ(4096U, parsed.position);
  EXPECT_TRUE(parsed.positionFromEnd) << "\"-4K\" after a space is a value, not an option";
  EXPECT_EQ((1ULL << 20U) + (1ULL << 19U), parsed.bytes);

  EXPECT_EQ(1ULL << 30U, CommandLine({"a.log", "--position=1G"}, Program::Cli).position);
  EXPECT_FALSE(CommandLine({"a.log", "--position=1G"}, Program::Cli).positionFromEnd);
  EXPECT_TRUE(hasProblem(CommandLine({"a.log", "--bytes=-1K"}, Program::Cli), "--bytes: \"-1K\" is not a size"))
    << "a limit does not count from the end";
}

// One command line runs both programs. What a program does not
// act on but the other does, it accepts and ignores -- logged, never a problem.
TEST(CommandLineTests, OneCommandLine_ForBothPrograms)
{
  const std::vector<std::string> args{"a.log", "--count", "20", "-o", "out.txt", "--match-case", "--register"};
  const CommandLine gui{args, Program::Gui};
  EXPECT_TRUE(gui.problems.empty()) << gui.problems.front();
  EXPECT_EQ("a.log", gui.file) << "an ignored option still takes its value, so 20 is not the file";
  EXPECT_EQ(0U, gui.count);
  EXPECT_EQ("", gui.output);
  EXPECT_TRUE(gui.matchCase) << "a start option: the viewer acts on it";
  EXPECT_TRUE(gui.doRegister);
  ASSERT_EQ(2U, gui.ignored.size());
  EXPECT_EQ("--count", gui.ignored[0].first);
  EXPECT_EQ("20", gui.ignored[0].second);

  const CommandLine cli{args, Program::Cli};
  EXPECT_TRUE(cli.problems.empty()) << cli.problems.front();
  EXPECT_EQ(20U, cli.count);
  EXPECT_FALSE(cli.doRegister);
  ASSERT_EQ(1U, cli.ignored.size());
  EXPECT_EQ("--register", cli.ignored[0].first);

  EXPECT_TRUE(hasProblem(CommandLine({"a.log", "--bogus"}, Program::Gui), "Unknown option"))
    << "what neither program knows is still a problem";
  EXPECT_EQ(std::string::npos, gui.helpText().find("--count")) << "help lists only what the program acts on";
  EXPECT_EQ(std::string::npos, cli.helpText().find("--register"));
}

// The start reaches the viewer: it opens where fviewcli would start.
// The step that landed the viewer's side left these marked "ignored by fview" in the table,
// and every test passed, because none asked what the viewer's parse hands it.
TEST(CommandLineTests, StartOptions_ReachTheViewer)
{
  const CommandLine gui{{"a.log", "--line", "-20", "--find", "Exception", "--before", "2", "--match-case"},
                        Program::Gui};
  EXPECT_TRUE(gui.problems.empty()) << gui.problems.front();
  EXPECT_TRUE(gui.ignored.empty()) << gui.ignored.front().first << " ignored by the viewer";
  const fview::ExportRange start{fview::rangeFrom(gui)};
  EXPECT_TRUE(fview::asksForStart(start));
  EXPECT_EQ(20U, start.line);
  EXPECT_TRUE(start.lineFromEnd);
  EXPECT_EQ("Exception", start.find);
  EXPECT_EQ(2U, start.before);
  EXPECT_TRUE(start.matchCase);

  EXPECT_EQ(9ULL << 30U, fview::rangeFrom(CommandLine({"a.log", "--position", "9G"}, Program::Gui)).position);
  EXPECT_FALSE(fview::asksForStart(fview::rangeFrom(CommandLine({"a.log"}, Program::Gui))));
  EXPECT_TRUE(hasProblem(CommandLine({"a.log", "--position=1", "--line=2"}, Program::Gui), "--position and --line"))
    << "two starts are a mistake to the viewer too";
}

