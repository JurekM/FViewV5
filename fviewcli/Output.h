#pragma once
// Output.h -- where fviewcli's bytes go: stdout, or a file named with -o.

#include <fstream>
#include <ostream>
#include <string>

/// @brief The output stream, set up so the bytes are the GUI's Export's: UTF-8 and "\n".
/// @details The one object in fviewcli, because it owns something: the file, or on Windows
/// stdout's binary mode and the console's code page, put back on exit. Binary, or the C
/// runtime turns each "\n" into "\r\n"; UTF-8 on a console, or non-ASCII text arrives garbled.
class Output
{
public:
  Output() = default;
  ~Output();

  Output(const Output&) = delete;
  Output& operator=(const Output&) = delete;

  /// @brief Open @p path for writing, or stdout when it is empty.
  /// @returns false, with @p error set, when the file cannot be opened.
  [[nodiscard]] bool open(const std::string& path, std::string& error);

  [[nodiscard]] std::ostream& stream();

  /// @brief Flush and close. @returns false, with @p error set, when a write failed.
  [[nodiscard]] bool close(std::string& error);

private:
  std::ofstream _file{};
  bool _toFile{false};
  std::string _path{};
  unsigned _previousCodePage{0};  ///< Windows: the console's, to put back; 0 = untouched
};
