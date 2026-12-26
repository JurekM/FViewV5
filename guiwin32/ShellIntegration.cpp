#include "ShellIntegration.h"
#include <spdlog/spdlog.h>
#include <string>

namespace {

constexpr wchar_t SHELL_KEY[]{L"Software\\Classes\\*\\shell\\FView"};
constexpr wchar_t COMMAND_KEY[]{L"Software\\Classes\\*\\shell\\FView\\command"};
constexpr wchar_t VERB_LABEL[]{L"Open with FView"};

std::string toUtf8(const wchar_t* wide)
{
  const int length{WideCharToMultiByte(CP_UTF8, 0, wide, -1, nullptr, 0, nullptr, nullptr)};
  if (length <= 0)
  {
    return {};
  }
  std::string utf8(static_cast<size_t>(length) - 1, '\0');
  WideCharToMultiByte(CP_UTF8, 0, wide, -1, utf8.data(), length, nullptr, nullptr);
  return utf8;
}

LSTATUS setStringValue(HKEY hKey, const wchar_t* valueName, const std::wstring& data)
{
  return RegSetValueExW(hKey, valueName, 0, REG_SZ,
    reinterpret_cast<const BYTE*>(data.c_str()),
    static_cast<DWORD>((data.size() + 1) * sizeof(wchar_t)));
}

} // namespace

namespace fview
{

LSTATUS registerShellEntry()
{
  wchar_t exePath[MAX_PATH]{};
  GetModuleFileNameW(nullptr, exePath, MAX_PATH);
  SPDLOG_INFO("register shell entry: exe=[{}]", toUtf8(exePath));

  HKEY hVerbKey{};
  LSTATUS status{RegCreateKeyExW(HKEY_CURRENT_USER, SHELL_KEY, 0, nullptr,
    REG_OPTION_NON_VOLATILE, KEY_WRITE, nullptr, &hVerbKey, nullptr)};
  if (status != ERROR_SUCCESS)
  {
    SPDLOG_ERROR("register: RegCreateKeyEx(verb) failed={}", status);
    return status;
  }

  status = setStringValue(hVerbKey, nullptr, VERB_LABEL);
  if (status == ERROR_SUCCESS)
  {
    status = setStringValue(hVerbKey, L"Icon", std::wstring{exePath} + L",0");
  }
  RegCloseKey(hVerbKey);

  if (status != ERROR_SUCCESS)
  {
    SPDLOG_ERROR("register: RegSetValueEx(verb) failed={}", status);
    return status;
  }

  HKEY hCmdKey{};
  status = RegCreateKeyExW(HKEY_CURRENT_USER, COMMAND_KEY, 0, nullptr,
    REG_OPTION_NON_VOLATILE, KEY_WRITE, nullptr, &hCmdKey, nullptr);
  if (status != ERROR_SUCCESS)
  {
    SPDLOG_ERROR("register: RegCreateKeyEx(command) failed={}", status);
    return status;
  }

  const std::wstring commandValue{L"\"" + std::wstring{exePath} + L"\" \"%1\""};
  status = setStringValue(hCmdKey, nullptr, commandValue);
  RegCloseKey(hCmdKey);

  if (status == ERROR_SUCCESS)
  {
    SPDLOG_INFO("register: shell entry registered");
  }
  else
  {
    SPDLOG_ERROR("register: RegSetValueEx(command) failed={}", status);
  }

  return status;
}

LSTATUS unregisterShellEntry()
{
  SPDLOG_DEBUG("unregister shell entry");
  LSTATUS status{RegDeleteTreeW(HKEY_CURRENT_USER, SHELL_KEY)};
  if (status == ERROR_FILE_NOT_FOUND)
  {
    SPDLOG_INFO("unregister: key not found (already removed)");
    return ERROR_SUCCESS;
  }
  if (status == ERROR_SUCCESS)
  {
    SPDLOG_INFO("unregister: shell entry removed");
  }
  else
  {
    SPDLOG_ERROR("unregister: RegDeleteTree failed={}", status);
  }
  return status;
}

} // namespace fview
