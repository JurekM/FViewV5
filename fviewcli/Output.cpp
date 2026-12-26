#include "Output.h"

#include <cstdio>
#include <iostream>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <fcntl.h>
#include <io.h>
#include <windows.h>
#endif

Output::~Output()
{
#ifdef _WIN32
  if (_previousCodePage != 0)
  {
    SetConsoleOutputCP(_previousCodePage);
  }
#endif
}

bool Output::open(const std::string& path, std::string& error)
{
  if (!path.empty())
  {
    // NOLINTNEXTLINE(hicpp-signed-bitwise): the standard library declares openmode signed
    _file.open(path, std::ios::binary | std::ios::trunc);
    if (!_file.is_open())
    {
      error = path + ": cannot be written";
      return false;
    }
    _toFile = true;
    _path = path;
    return true;
  }

#ifdef _WIN32
  std::cout.flush();
  (void)_setmode(_fileno(stdout), _O_BINARY);
  // A console, not a pipe or a file: show UTF-8 as text, and put the code page back after.
  if (DWORD mode{0}; GetConsoleMode(GetStdHandle(STD_OUTPUT_HANDLE), &mode) != 0)
  {
    _previousCodePage = GetConsoleOutputCP();
    SetConsoleOutputCP(CP_UTF8);
  }
#endif
  return true;
}

std::ostream& Output::stream()
{
  return _toFile ? static_cast<std::ostream&>(_file) : std::cout;
}

bool Output::close(std::string& error)
{
  std::ostream& out{stream()};
  out.flush();
  if (out.fail())
  {
    error = (_toFile ? _path : std::string{"stdout"}) + ": write failed";
    return false;
  }
  if (_toFile)
  {
    _file.close();
  }
  return true;
}
