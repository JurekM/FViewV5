#include <gtest/gtest.h>
#include <spdlog/spdlog.h>
#include <spdlog/sinks/basic_file_sink.h>
#include <spdlog/sinks/null_sink.h>

#include <cstdlib>
#include <filesystem>
#include <string>
#include <system_error>

#ifdef _WIN32
#include <process.h>
#else
#include <unistd.h>
#endif

namespace
{

void setEnvironment(const char* name, const std::string& value)
{
#ifdef _WIN32
  static_cast<void>(_putenv_s(name, value.c_str()));
#else
  static_cast<void>(setenv(name, value.c_str(), 1));
#endif
}

/// A path the tests are told by environment must survive the move into the scratch folder.
void makeEnvironmentPathAbsolute(const char* name)
{
  std::string path{};
#ifdef _WIN32
  // MSVC deprecates getenv() (C4996) for _dupenv_s(), which owns its buffer.
  char* value{nullptr};
  size_t size{0};
  if (_dupenv_s(&value, &size, name) == 0 && value != nullptr)
  {
    path = value;
  }
  // NOLINTNEXTLINE(cppcoreguidelines-owning-memory): _dupenv_s allocates with malloc
  free(value);
#else
  if (const char* value{std::getenv(name)}; value != nullptr)
  {
    path = value;
  }
#endif
  if (!path.empty())
  {
    setEnvironment(name, std::filesystem::absolute(path).string());
  }
}

/// @brief Run the suite in a folder of its own, removed afterwards.
/// @details The tests write files under fixed names, in the working directory and in the
///          temp directory. Two runs at once -- Debug beside Release, or a Windows and a
///          WSL build sharing one checkout -- then delete each other's files mid-test and
///          fail at random. Making this run's folder both the working directory and the
///          temp directory gives every one of those names, and any added later, a place no
///          other run uses, without each test having to remember to make its names unique.
class ScratchFolder
{
public:
  ScratchFolder()
  {
#ifdef _WIN32
    const int pid{_getpid()};
#else
    const int pid{static_cast<int>(getpid())};
#endif
    _folder = std::filesystem::temp_directory_path() / ("fview-tests-" + std::to_string(pid));
    std::error_code ignored{};
    std::filesystem::remove_all(_folder, ignored);
    std::filesystem::create_directories(_folder);

    // temp_directory_path() reads TMPDIR on POSIX and TMP, then TEMP, on Windows.
    setEnvironment("TMPDIR", _folder.string());
    setEnvironment("TMP", _folder.string());
    setEnvironment("TEMP", _folder.string());
    std::filesystem::current_path(_folder);
  }

  ScratchFolder(const ScratchFolder&) = delete;
  ScratchFolder& operator=(const ScratchFolder&) = delete;
  ScratchFolder(ScratchFolder&&) = delete;
  ScratchFolder& operator=(ScratchFolder&&) = delete;

  ~ScratchFolder()
  {
    // A file a test left open (Windows will not delete it) leaves the folder behind,
    // which costs a few bytes of temp space and nothing else.
    std::error_code ignored{};
    std::filesystem::current_path(_original, ignored);
    std::filesystem::remove_all(_folder, ignored);
  }

private:
  std::filesystem::path _original{std::filesystem::current_path()};
  std::filesystem::path _folder{};
};

}  // namespace

// An exception escaping here ends the test run, which is the right outcome for one.
int main(int argc, char** argv)  // NOLINT(bugprone-exception-escape)
{
  // Run under the same text environment as production, not a better one.
  //
  // Windows sets nothing here. Every Windows executable embeds windows/fview.manifest,
  // whose UTF-8 code page is what the GUI and CLI rely on, and this one embeds it too.
  // This used to set a ".UTF-8" locale "so tests exercise production paths" -- but
  // production never set it, so the tests had a fix the GUI lacked: files with non-ASCII
  // names opened here and crashed the GUI (NonAsciiPathTests).
  //
  // Linux keeps C.UTF-8: QCoreApplication sets the locale from the environment at
  // startup, which on any desktop is UTF-8, and glibc's wide-char classification needs it.
#ifndef _WIN32
  const std::string_view localeStr{"C.UTF-8"};
  std::locale::global(std::locale(localeStr.data()));
#endif

#ifndef ENABLE_LOG
  // Suppress all spdlog output during tests
  spdlog::set_level(spdlog::level::off);
#else
  auto logger{spdlog::basic_logger_mt("testing", "fview_tests.log")};
  spdlog::set_default_logger(logger);
  spdlog::set_pattern("[%Y-%m-%d %H:%M:%S] [%n] %L [%t] [%s(%#):%!] %v");
  spdlog::set_level(spdlog::level::debug);
  spdlog::flush_on(spdlog::level::err);
  spdlog::flush_every(std::chrono::seconds(5));
#endif

#if defined(_DEBUG)
  printf("\nThis is a DEBUG build.\n\n");
#endif

  // After the log, which stays where the run was started; before any test writes a file.
  makeEnvironmentPathAbsolute("FVIEW_SCHEME_FILE");
  const ScratchFolder scratch{};

  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}
