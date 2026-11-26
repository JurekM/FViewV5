#pragma once

#include <windows.h>
#include <string>

namespace fview
{
/// @brief Convert a wide UTF-16 string into a multibyte UTF-8 string
/// @param wide Wide string to be converted
/// @return Converted multibyte UTF-8 string
std::string w2m(const std::wstring_view& wide);
inline std::string w2m(const std::wstring& wide)
{
  return w2m(std::wstring_view{wide.data(), wide.size()});
}

/// @brief Convert a multibyte UTF-8 string into a wide UTF-16 string
/// @param multi Multibyte string to be converted
/// @return Converted wide UTF-16 string
std::wstring m2w(const std::string_view& multi);
inline std::wstring m2w(const std::string& multi)
{
  return m2w(std::string_view{multi.data(), multi.size()});
}

/// @brief  Get a human-readable name of a Windows message, for logging purposes.
/// @details
/// This function has a hard-coded list of supported messages. It may be necessary to add more.
/// Keep in mind that some message numbers are overloaded, their meaning changes depending on the
/// target/source window class. As of this writing this function expands WM_KEYDOWN/WM_SYSKEYDOWN
/// to include the details of what key was pressed and what modifier flags were active.
/// @example This is an Alt+1 message: WM_SYSKEYDOWN ("1") ALT
/// @param msg The Windows message identifier.
/// @param wParam The WPARAM value associated with the message.
/// @param lParam The LPARAM value associated with the message.
/// @return A string representing the name of the Windows message.
[[nodiscard]] std::string windowsMessageName(UINT msg, WPARAM wParam=0, LPARAM lParam=0);
}
