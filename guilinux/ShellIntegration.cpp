#include "ShellIntegration.h"

#include <cstdlib>
#include <fstream>
#include <string>

#include <QCoreApplication>
#include <QProcess>

#include <spdlog/spdlog.h>

namespace
{

constexpr const char* ENTRY_FILENAME{"fview.desktop"};

/// $XDG_DATA_HOME, or ~/.local/share when unset or empty — the same
/// "set-but-empty counts as unset" rule the XDG basedir spec applies and that
/// fview::configDirectory() already follows for XDG_CONFIG_HOME.
std::filesystem::path dataHome()
{
  if (const char* xdg{std::getenv("XDG_DATA_HOME")}; xdg != nullptr && xdg[0] != '\0')
  {
    return std::filesystem::path{xdg};
  }
  if (const char* home{std::getenv("HOME")}; home != nullptr && home[0] != '\0')
  {
    return std::filesystem::path{home} / ".local" / "share";
  }
  return std::filesystem::path{".local"} / "share";
}

/// Quote a path for a Desktop Entry Exec key. The spec reserves space, quote and
/// backslash; anything containing them must be double-quoted with the quote and
/// backslash escaped. Paths without them are left bare, which is what every
/// hand-written .desktop file looks like.
std::string quoteForExec(const std::string& path)
{
  if (path.find_first_of(" \t\"'\\$`") == std::string::npos)
  {
    return path;
  }

  std::string quoted{"\""};
  for (const char character : path)
  {
    if (character == '"' || character == '\\' || character == '$' || character == '`')
    {
      quoted += '\\';
    }
    quoted += character;
  }
  quoted += '"';
  return quoted;
}

/// Best-effort: tell the desktop environment to re-read the applications
/// directory. Absence of the tool is normal on minimal systems and is not an
/// error — the entry is still on disk and gets picked up on the next rescan.
void refreshDesktopDatabase(const std::filesystem::path& directory)
{
  QProcess process;
  process.start(QStringLiteral("update-desktop-database"),
                {QString::fromStdString(directory.string())});
  if (!process.waitForStarted(2000))
  {
    SPDLOG_INFO("update-desktop-database not available; entry will be picked up on rescan");
    return;
  }
  process.waitForFinished(5000);
}

}  // namespace

namespace fview
{

std::filesystem::path desktopEntryPath()
{
  return dataHome() / "applications" / ENTRY_FILENAME;
}

bool registerShellEntry()
{
  const std::filesystem::path entry{desktopEntryPath()};

  std::error_code errorCode{};
  std::filesystem::create_directories(entry.parent_path(), errorCode);
  if (errorCode)
  {
    SPDLOG_ERROR("register: cannot create {}: {}", entry.parent_path().string(),
                 errorCode.message());
    return false;
  }

  // The absolute path of this executable, so the entry keeps working regardless
  // of PATH — the same reasoning behind Windows using GetModuleFileNameW.
  const std::string exePath{QCoreApplication::applicationFilePath().toStdString()};

  std::ofstream file{entry, std::ios::binary | std::ios::trunc};
  if (!file)
  {
    SPDLOG_ERROR("register: cannot write {}", entry.string());
    return false;
  }

  // MimeType is the Linux stand-in for Windows registering under `*` (every
  // file). text/plain covers the common case and application/octet-stream puts
  // FView in the Open With list for binaries, which the hex formatter exists for.
  file << "[Desktop Entry]\n"
       << "Type=Application\n"
       << "Version=1.0\n"
       << "Name=FView\n"
       << "GenericName=Text File Viewer\n"
       << "Comment=Instant viewer for text files of any size\n"
       << "Exec=" << quoteForExec(exePath) << " %f\n"
       << "Terminal=false\n"
       << "Categories=Utility;TextTools;\n"
       << "MimeType=text/plain;application/octet-stream;\n";
  file.close();

  if (!file)
  {
    SPDLOG_ERROR("register: write failed for {}", entry.string());
    return false;
  }

  SPDLOG_INFO("register: wrote {} exec=[{}]", entry.string(), exePath);
  refreshDesktopDatabase(entry.parent_path());
  return true;
}

bool unregisterShellEntry()
{
  const std::filesystem::path entry{desktopEntryPath()};

  std::error_code errorCode{};
  // remove() reports false for "was not there", which is success for us.
  const bool removed{std::filesystem::remove(entry, errorCode)};
  if (errorCode)
  {
    SPDLOG_ERROR("unregister: cannot remove {}: {}", entry.string(), errorCode.message());
    return false;
  }

  SPDLOG_INFO("unregister: {} {}", entry.string(), removed ? "removed" : "was not present");
  if (removed)
  {
    refreshDesktopDatabase(entry.parent_path());
  }
  return true;
}

}  // namespace fview
