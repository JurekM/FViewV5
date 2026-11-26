#include <gtest/gtest.h>
#include <spdlog/spdlog.h>
#include <spdlog/sinks/basic_file_sink.h>
#include <spdlog/sinks/null_sink.h>

int main(int argc, char** argv)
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

  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}
