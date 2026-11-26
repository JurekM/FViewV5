#pragma once
// The Windows half of the command line: splitting it into UTF-8 arguments. What they mean is
// common/CommandLine.h's, shared with Linux and the CLI.

#include <windows.h>
#include <shellapi.h>
#include <string>
#include <vector>

#include "Helpers.h"  // w2m

namespace fview {

/// @brief The arguments of @p fullCommandLine -- GetCommandLineW()'s, program name included --
///        as UTF-8, without the program name.
/// @details The full line, not WinMain's lpCmdLine: CommandLineToArgvW always parses its
///          first token by program-name rules (no backslash-quote escapes), so handing it a
///          line without the program name misparsed the first real argument. Converted to
///          UTF-8 whole; the old parser narrowed each wide character to one byte.
inline std::vector<std::string> commandLineArguments(LPCWSTR fullCommandLine)
{
  std::vector<std::string> args{};
  int argc{0};
  LPWSTR* argv{CommandLineToArgvW(fullCommandLine, &argc)};
  if (argv == nullptr)
  {
    return args;
  }
  for (int i{1}; i < argc; ++i)
  {
    args.push_back(w2m(std::wstring_view{argv[i]}));
  }
  LocalFree(argv);
  return args;
}

}  // namespace fview
