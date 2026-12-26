// main.cpp — fview (Linux/Qt) entry point.
// The command line (common/CommandLine.h, shared with Windows and the CLI), logging setup,
// settings load, MainWindow creation.

#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <string>
#include <vector>

#include <langinfo.h>

#include <QApplication>
#include <QScreen>
#include <QSysInfo>
#include <QWindow>

#include <spdlog/spdlog.h>

#include <AppPaths.h>
#include <BuildInfo.h>
#include <CommandLine.h>
#include <ExportRange.h>
#ifndef NDEBUG
#include <FaultInjectingChunkReader.h>
#endif
#include <Manager.h>
#include <SessionLog.h>
#include <ColorSchemes.h>
#include <SettingsManager.h>

#include "MainWindow.h"
#include "ShellIntegration.h"

namespace
{
/// The handler Qt had before ours, which ours passes every message on to.
QtMessageHandler& previousQtHandler()
{
  static QtMessageHandler handler{nullptr};
  return handler;
}

// Qt's own warnings -- painting, fonts, the platform plugin, CUPS -- go to stderr, which a
// program started from the desktop does not have: without this they reach no one. Routed
// into the session log, and still passed on, so a terminal run sees them as before.
// Qt's debug and info chatter goes to debug: the Normal log is the session's story.
void logQtMessage(QtMsgType type, const QMessageLogContext& context, const QString& message)
{
  spdlog::level::level_enum level{spdlog::level::debug};
  switch (type)
  {
  case QtDebugMsg:
  case QtInfoMsg:     level = spdlog::level::debug; break;
  case QtWarningMsg:  level = spdlog::level::warn; break;
  case QtCriticalMsg: level = spdlog::level::err; break;
  case QtFatalMsg:    level = spdlog::level::critical; break;
  }
  const char* category{context.category != nullptr ? context.category : "default"};
  spdlog::log(level, "Qt [{}]: {}", category, message.toStdString());
  if (spdlog::level::err <= level)
  {
    // A fatal message aborts as soon as the handler returns.
    spdlog::default_logger()->flush();
  }
  if (previousQtHandler() != nullptr)
  {
    previousQtHandler()(type, context, message);
  }
}
}  // namespace

int main(int argc, char* argv[])
{
  // The command line first, before QApplication: --help and --version are answered and
  // exit without needing a display, and --log-level must be known before the first line is
  // written. What the arguments mean is common/CommandLine.h's, shared with Windows.
  const fview::CommandLine commandLine{std::vector<std::string>(argv + 1, argv + argc),
                                       fview::Program::Gui};
  if (commandLine.helpRequested || commandLine.versionRequested)
  {
    std::cout << (commandLine.helpRequested ? commandLine.helpText()
                                            : commandLine.versionText() + "\n");
    return 0;
  }

  const QApplication app{argc, argv};
  QCoreApplication::setApplicationName(QStringLiteral("FView"));
  QCoreApplication::setApplicationVersion(QString::fromLatin1(fview::buildVersion()));

  fview::openSessionLog(commandLine.logLevel, "fview", commandLine.logFile);
  previousQtHandler() = qInstallMessageHandler(logQtMessage);
  SPDLOG_INFO("FView GUI {}", fview::buildDescription());
  // Startup runs once, so it can afford the detail a complaint needs: what machine and
  // desktop (WSLg and a real desktop differ — drop-downs did), how the program was
  // started, and how it is set to log.
  SPDLOG_INFO("System: {} (kernel {}), Qt {} on {}", QSysInfo::prettyProductName().toStdString(),
              QSysInfo::kernelVersion().toStdString(), qVersion(),
              QGuiApplication::platformName().toStdString());
  SPDLOG_INFO("Command line: {}", QCoreApplication::arguments().join(QLatin1Char(' ')).toStdString());
  commandLine.log();
  // Linux's counterpart of Windows' process code page line: paths are handed to narrow
  // APIs as UTF-8, which holds only under a UTF-8 locale -- not a given over ssh or in a
  // bare container, where LANG is often unset and the C locale is ASCII.
  {
    const char* lcAll{std::getenv("LC_ALL")};
    const char* lcCtype{std::getenv("LC_CTYPE")};
    const char* lang{std::getenv("LANG")};
    SPDLOG_INFO("Locale: LC_ALL={} LC_CTYPE={} LANG={}, codeset {}", lcAll ? lcAll : "(unset)",
                lcCtype ? lcCtype : "(unset)", lang ? lang : "(unset)", nl_langinfo(CODESET));
  }
  fview::logSessionDetails();

#ifndef NDEBUG
  // Before MainWindow exists: every Manager it creates must see the wrapper.
  if (!commandLine.faultOffsets.empty())
  {
    SPDLOG_WARN("--fault-at: every read covering one of these offsets will fail");
    fview::injectReadFaultsAt(commandLine.faultOffsets);
  }
#endif

  // Both are one-shot: do the work and exit without showing a window, mirroring
  // guiwin32/WinMain.cpp's handling of the same two flags.
  if (commandLine.doRegister)
  {
    return fview::registerShellEntry() ? 0 : 1;
  }
  if (commandLine.doUnregister)
  {
    return fview::unregisterShellEntry() ? 0 : 1;
  }

  const auto [settingsPath, bookmarkPath, colorsPath]{fview::getAppPaths()};
  // Absolute: Debug's ./debug-fview.json is relative to wherever FView was started.
  SPDLOG_INFO("Settings path: {}", std::filesystem::absolute(settingsPath).string());
  SPDLOG_INFO("Bookmark path: {}", std::filesystem::absolute(bookmarkPath).string());
  SPDLOG_INFO("Colors path: {}", std::filesystem::absolute(colorsPath).string());
  fview::Settings settings{fview::SettingsManager::load(settingsPath)};
  // settings.json holds no colours: they come from colors.json, or are the FView scheme.
  const std::string colorsNote{fview::loadColorsInto(settings, colorsPath)};
  SPDLOG_INFO("Settings: {}", fview::summarizeForLog(settings));

  MainWindow window{settings};
  window.show();

  // The screen the window opened on and every one it moves to: a scale change is what a
  // "blurry" or "everything got bigger" complaint is about. Windows logs WM_DPICHANGED.
  auto logScreen{[](const char* event, const QScreen* screen)
  {
    if (screen != nullptr)
    {
      SPDLOG_INFO("Screen {}: '{}' {}x{} at scale {:.2f}, {:.0f} logical DPI", event,
                  screen->name().toStdString(), screen->size().width(), screen->size().height(),
                  screen->devicePixelRatio(), screen->logicalDotsPerInch());
    }
  }};
  if (const QWindow* handle{window.windowHandle()}; handle != nullptr)
  {
    logScreen("at start", handle->screen());
    QObject::connect(handle, &QWindow::screenChanged, handle,
                     [logScreen](QScreen* screen) { logScreen("changed", screen); });
  }
  // The window has logged its font and screen: the startup is written, whatever
  // --log-level asked for. From here on, that level.
  fview::applySessionLogLevel();

  // Act on the command line: the formatter, the file, and anything wrong with them, which
  // commandLine.log() has already logged. The status line and a sound, never a box; with a file, said once it has opened, which would otherwise
  // replace it at once.
  QString note{QString::fromStdString(colorsNote)};
  for (const std::string& problem : commandLine.problems)
  {
    note += (note.isEmpty() ? QString{} : QStringLiteral("; ")) + QString::fromStdString(problem);
  }
  // An unknown name is refused here, at the edge: applyFormatterOptions() would make it the
  // current formatter, where the next save persists it. The window has applied the default
  // formatter, so that is the one in use.
  if (!commandLine.unknownFormatter.empty())
  {
    const std::string message{
      fview::unknownFormatterMessage(commandLine.unknownFormatter, settings.defaultFormatter)};
    SPDLOG_WARN("Command line: {}", message);
    note += (note.isEmpty() ? QString{} : QStringLiteral("; ")) + QString::fromStdString(message);
  }
  if (!note.isEmpty())
  {
    QApplication::beep();
    if (commandLine.file.empty())
    {
      window.setStatusMessage(note);
    }
    else
    {
      window.setOpenNote(note);
    }
  }
  if (!commandLine.file.empty())
  {
    // Where to open it: the same start fviewcli would write from.
    if (const fview::ExportRange start{fview::rangeFrom(commandLine)}; fview::asksForStart(start))
    {
      window.setStartRequest(start);
    }
    window.openFile(QString::fromStdString(commandLine.file), commandLine.formatter);
  }

  const int exitCode{QApplication::exec()};
  // As Windows does: a log that ends without this line ended in a crash.
  if (0 == exitCode)
  {
    SPDLOG_INFO("Exiting normally");
  }
  else
  {
    SPDLOG_INFO("Exiting with error, code {}", exitCode);
  }
  spdlog::default_logger()->flush();
  return exitCode;
}
