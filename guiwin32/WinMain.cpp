#include <windows.h>
#include <wil/resource.h>

#include <filesystem>
#include <spdlog/spdlog.h>

#include <AppPaths.h>    // common
#include <BuildInfo.h>   // common
#include <SessionLog.h>  // common
#include <CommandLine.h> // common
#include "CmdArgs.h"
#ifndef NDEBUG
#include <FaultInjectingChunkReader.h>  // common
#endif
#include "MainWindow.h"
#include "Helpers.h"
#include "ShellIntegration.h"

#pragma comment(lib, "version.lib")

namespace
{

std::wstring getVersionString()
{
  std::wstring version{L"File View version 5"};
  std::vector<wchar_t> mypath(MAX_PATH+4);
  if (GetModuleFileNameW(nullptr, mypath.data(), static_cast<DWORD>(mypath.size())))
  {
    if (auto bytes{GetFileVersionInfoSizeW(mypath.data(), nullptr)}; 0 < bytes)
    {
      std::vector<char> buffer(bytes);
      if (GetFileVersionInfoW(mypath.data(), 0, bytes, buffer.data()))
      {
        UINT size{0};
        VS_FIXEDFILEINFO* pff{nullptr};
        VerQueryValueW(buffer.data(), L"\\", reinterpret_cast<void**>(&pff), &size);
        if (pff)
        {
          version = std::to_wstring(HIWORD(pff->dwFileVersionMS)) + L"."
                  + std::to_wstring(LOWORD(pff->dwFileVersionMS)) + L"."
                  + std::to_wstring(HIWORD(pff->dwFileVersionLS)) + L"."
                  + std::to_wstring(LOWORD(pff->dwFileVersionLS));
        }
      }
    }
  }

  return version;
}

// The real version: GetVersionEx answers with whatever the manifest claims compatibility
// with, so it is asked of ntdll, which does not.
std::string windowsVersion()
{
  using RtlGetVersionFunction = LONG(WINAPI*)(PRTL_OSVERSIONINFOW);
  RTL_OSVERSIONINFOW info{};
  info.dwOSVersionInfoSize = sizeof(info);
  if (const HMODULE ntdll{GetModuleHandleW(L"ntdll.dll")}; ntdll != nullptr)
  {
    const auto getVersion{
      reinterpret_cast<RtlGetVersionFunction>(GetProcAddress(ntdll, "RtlGetVersion"))};
    if (getVersion != nullptr && getVersion(&info) == 0)
    {
      return "Windows " + std::to_string(info.dwMajorVersion) + "." + std::to_string(info.dwMinorVersion)
             + " build " + std::to_string(info.dwBuildNumber);
    }
  }
  return "Windows (version unknown)";
}

}  // namespace

// Windows GUI entry point
int WINAPI wWinMain(
  _In_ HINSTANCE hInstance,
  _In_opt_ HINSTANCE hPrevInstance,
  _In_ LPWSTR lpCmdLine,
  _In_ int nCmdShow)
{
  (void)hPrevInstance;

  // Initialize COM (required for DirectWrite) - WIL RAII wrapper
  // NOLINTNEXTLINE(hicpp-signed-bitwise): the API declares its flags as signed constants
  auto coInit{wil::CoInitializeEx(COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE)};

  // The command line first: --log-level must be known before the first line is written, and
  // --help and --version are answered before anything starts. A message box until the HTML
  // help exists: a GUI program has no console to print to.
  (void)lpCmdLine;  // no program name, which CommandLineToArgvW needs: see CmdArgs.h
  const fview::CommandLine commandLine{fview::commandLineArguments(GetCommandLineW()),
                                       fview::Program::Gui};
  if (commandLine.helpRequested || commandLine.versionRequested)
  {
    const std::wstring text{fview::m2w(commandLine.helpRequested ? commandLine.helpText()
                                                                 : commandLine.versionText())};
    MessageBoxW(nullptr, text.c_str(), L"FView", MB_OK | MB_ICONINFORMATION);
    return 0;
  }
  const auto logPath{fview::openSessionLog(commandLine.logLevel, "fview", commandLine.logFile)};

  // buildDescription() is stamped by cmake/MakeBuildInfo.cmake on EVERY build —
  // unlike the previous __DATE__/__TIME__, which only reflected the last time
  // this translation unit happened to recompile.
  SPDLOG_INFO("FView GUI {} (resource {})", fview::buildDescription(),
              fview::w2m(getVersionString()));
  // Startup runs once, so it can afford the detail a complaint needs: what machine, how
  // the program was started, and how it is set to log.
  SPDLOG_INFO("System: {}", windowsVersion());
  // GetCommandLineW() keeps the separator after the program name even with no arguments.
  std::wstring_view rawCommandLine{GetCommandLineW()};
  while (!rawCommandLine.empty() && rawCommandLine.back() == L' ')
  {
    rawCommandLine.remove_suffix(1);
  }
  SPDLOG_INFO("Command line: {}", fview::w2m(rawCommandLine));
  commandLine.log();
  fview::logSessionDetails();
  // windows/fview.manifest sets the process code page to UTF-8, which is what makes the
  // backend's UTF-8 paths correct when they reach narrow APIs. Warn, never stop: without
  // it only non-ASCII paths fail, and everything else still works.
  if (const UINT codePage{GetACP()}; codePage == CP_UTF8)
  {
    SPDLOG_INFO("Process code page: {} (UTF-8)", codePage);
  }
  else
  {
    SPDLOG_WARN("Process code page: {}, not UTF-8 -- is windows/fview.manifest embedded? "
                "Files with non-ASCII names will fail to open", codePage);
  }
  spdlog::default_logger()->flush();

  if (commandLine.doRegister || commandLine.doUnregister)
  {
    const LSTATUS status{commandLine.doRegister ? fview::registerShellEntry() : fview::unregisterShellEntry()};
    spdlog::default_logger()->flush();
    return static_cast<int>(status);
  }

#ifndef NDEBUG
  // Before MainWindow exists: every Manager it creates must see the wrapper.
  if (!commandLine.faultOffsets.empty())
  {
    SPDLOG_WARN("--fault-at: every read covering one of these offsets will fail");
    fview::injectReadFaultsAt(commandLine.faultOffsets);
  }
#endif

  // Get settings file path (shared resolver in common/AppPaths.h)
  const auto [settingsPath, bookmarkPath, colorsPath]{fview::getAppPaths()};
  // Absolute: Debug's ./debug-fview.json is relative to wherever FView was started.
  SPDLOG_INFO("Settings path: {}", std::filesystem::absolute(settingsPath).string());
  SPDLOG_INFO("Bookmark path: {}", std::filesystem::absolute(bookmarkPath).string());
  SPDLOG_INFO("Colors path: {}", std::filesystem::absolute(colorsPath).string());

  // Create main window with settings path
  MainWindow mainWindow;
  mainWindow.setVersionString(getVersionString());
  mainWindow.setLogPath(logPath);
  if (!mainWindow.create(hInstance, nCmdShow, settingsPath, bookmarkPath, colorsPath))
  {
    spdlog::default_logger()->flush();
    return -1;
  }
  // The window has logged its settings, DPI and font: the startup is written, whatever
  // --log-level asked for. From here on, that level.
  fview::applySessionLogLevel();

  mainWindow.openFileOnStartup(commandLine);

  // Message loop
  const bool normalExit{mainWindow.processMessages()};

  SPDLOG_INFO("Exiting {}", normalExit ? "normally" : "with error");

  // COM automatically cleaned up when coInit goes out of scope
  spdlog::default_logger()->flush();
  return 0;
}
