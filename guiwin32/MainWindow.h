#pragma once

#include <windows.h>
#include <wil/resource.h>
#include <string>
#include <memory>
#include "ContentWindow.h"
#include <ExportJob.h>  // common
#include "FindBar.h"
#include "jobs/PrintJob.h"
#include "WinMessageNotifier.h"
#include "resource.h"
#include "Settings.h"
#include <CommandLine.h>  // common
#include <optional>
#include "StatusBarController.h"
#include "MenuController.h"

// Thin C++ wrapper around Win32 window
class MainWindow
{
public:
  MainWindow() = default;
  ~MainWindow();  // Declared here, defined in .cpp where fview::Settings is complete

  // Create and show the window
  // settingsPath: Path to settings JSON file (caller-provided)
  // bookmarkPath: Path to bookmarks file (caller-provided)
  // colorsPath: Path to the current colours file, colors.json (caller-provided)
  bool create(HINSTANCE hInstance, int nCmdShow,
              const std::filesystem::path& settingsPath,
              const std::filesystem::path& bookmarkPath,
              const std::filesystem::path& colorsPath);

  // Process messages (returns false when WM_QUIT received)
  bool processMessages();

  // Open a file on startup with an optional formatter override.
  // Called from WinMain after the window is created; safe to call with empty strings.
  /// Act on what the command line asked for: the formatter, the file, and its problems.
  void openFileOnStartup(const fview::CommandLine& commandLine);

  // Get window handle
  [[nodiscard]] HWND getHwnd() const
  {
    return _hwnd;
  }

  void setVersionString(const std::wstring& version)
  {
    versionString = version;
  }

  void setLogPath(const std::filesystem::path& logPath)
  {
    _logPath = logPath;
  }

  [[nodiscard]] HWND getFindBarHwnd() const
  {
    return _findBar.getHwnd();
  }

private:
  // Window procedure (static)
  static LRESULT CALLBACK windowProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);

  // Instance window procedure
  LRESULT handleMessage(UINT msg, WPARAM wParam, LPARAM lParam);

  // Message handlers — all bool(WPARAM, LPARAM); true = handled (return 0)
  bool onCreate(WPARAM, LPARAM);
  bool onDestroy(WPARAM, LPARAM);
  bool onClose(WPARAM, LPARAM);
  bool onResize(WPARAM, LPARAM);
  bool onDpiChanged(WPARAM, LPARAM);
  bool onTimer(WPARAM, LPARAM);
  bool onCommand(WPARAM, LPARAM);
  bool onInitMenuPopup(WPARAM, LPARAM);
  bool onKeyDown(WPARAM wParam, LPARAM lParam);
  bool onDropFiles(WPARAM, LPARAM);
  bool onFileOpened(WPARAM, LPARAM);
  bool onError(WPARAM, LPARAM);
  bool onUpdateStatus(WPARAM, LPARAM);
  bool onSearchStatus(WPARAM, LPARAM);
  bool onStatusMessage(WPARAM, LPARAM);
  bool onSearchProgress(WPARAM, LPARAM);
  bool onBookmarkChanged(WPARAM, LPARAM);
  bool onExportProgress(WPARAM, LPARAM);
  bool onExportDone(WPARAM, LPARAM);
  bool onPrintProgress(WPARAM, LPARAM);
  bool onPrintFinalizing(WPARAM, LPARAM);
  bool onPrintDone(WPARAM, LPARAM);

  // File operations
  void onFileOpen(UINT);
  void openFile(const std::wstring& filePath);

  // Settings
  void onSettings(UINT);

  /// @brief Position content window and status bar
  void layoutChildren();

  /// @brief Apply settings to all components
  /// @param settings Settings to apply
  void applySettings(const fview::Settings& settings);

  /// @brief Explicitly save current settings to file
  /// @param settingsPath Path to save settings to
  /// @return true on success, false on failure
  bool saveSettings(const std::filesystem::path& settingsPath);

private:
  /// @brief Handle Format menu command
  /// @param commandId Command ID from menu item
  void onFormatMenuCommand(UINT commandId);

  // File menu handlers
  void onFileClose(UINT);
  void onFileExit(UINT);
  void onFilePrint(UINT);
  void onFilePageSetup(UINT);

  /// @brief Run the system Page Setup dialog owned by @p owner, then persist the result.
  /// @details Takes the owner rather than assuming _hwnd because the Settings dialog's
  ///          Print tab reaches this too, and a dialog owned by a window that a modal
  ///          dialog has disabled comes back to the wrong place when it closes.
  void runPageSetup(HWND owner);

  /// @brief Build the session DEVMODE on first use.
  void ensureSessionDevMode();
  void onFileExport(UINT);
  void onFileStop(UINT);

  /// @brief Add or promote a file path in the recent files list and persist
  void updateRecentFiles(const std::wstring& filePath);

  /// @brief Open a recently-used file by MRU menu command ID
  void onMruCommand(UINT commandId);

  // View menu handlers
  void zoomFont(UINT commandId);
  void onViewWrap(UINT);
  void onRefresh(UINT);
  void onGotoOffset(UINT);

  // Help menu handlers
  void onViewShowTitles(UINT);
  void onViewShowGutter(UINT);
  void onViewCaptureTitles(UINT);
  void onViewClearTitles(UINT);
  /// @brief Push the current titles and the screen flag into the view.
  void applyTitles();
  void onHelpAbout(UINT);
  void onHelpOpenLog(UINT);
  void onHelpDetailedLog(UINT);
#ifndef NDEBUG
  void onHelpHealFaults(UINT);
#endif
  static INT_PTR CALLBACK aboutDialogProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);

  // Edit menu handlers
  void onEditCopy(UINT);
  void onEditSelectAll(UINT);

  // Find bar helpers
  void onFindOpen(UINT);
  void onFindClose(UINT);
  void onFindNext(UINT);
  void onFindPrev(UINT);
  void onFindBookmarkAll(UINT);
  void onFindStop(UINT);
  void onSearchStarted();

  // Bookmark command handlers
  void onBookmarkToggle(UINT);
  void onBookmarkNext(UINT);
  void onErrorNext(UINT);
  void onErrorPrev(UINT);
  void onBookmarkPrev(UINT);
  void onBookmarkClear(UINT);
  void onBookmarkSave(UINT);

  /// @brief Switch to a different formatter
  /// @param formatterName Formatter ID (e.g., "text", "hex")
  void switchFormatter(const std::string& formatterName);

  /// @brief Toggle automatic word wrap
  void autowrapOption(bool enabled);

  /// @brief Apply autowrap state to formatter
  void applyAutowrapState();

  /// @brief Apply formatter options from settings
  /// @param formatterName Formatter to apply (empty = use current formatter)
  void applyFormatterOptions(const std::string& formatterName = "", bool doRefresh = true);

  /// @brief Refresh formatted data (clear cache and request new data at current position)
  void refreshFormattedData();

  /// @brief Cancel resize debounce timer
  void cancelResizeTimer();

  /// @brief Update status bar fields from current state (assembles StatusData snapshot)
  void updateStatusBar();

  /// @brief Set status bar message text
  /// @param message Message to display in left section
  void setStatusMessage(const std::wstring& message);

  HWND _hwnd{nullptr};
  HWND _hwndContent{nullptr};
  HINSTANCE _hInstance{nullptr};
  HACCEL _hAccel{nullptr};

  // Current file path
  std::wstring _currentFilePath{};
  /// Said with the next "File loaded" message, which would otherwise overwrite it.
  std::wstring _openNote{};

  // Settings file path
  std::filesystem::path _settingsPath{};

  // Bookmarks file path
  std::filesystem::path _bookmarkPath{};

  // The current colours file; the named schemes are the .colors files beside it
  std::filesystem::path _colorsPath{};
  /// Why the colours file was not loaded at startup, for the status line; empty when it was.
  std::string _colorsNote{};

  // Version string for About dialog
  std::wstring versionString{L"FView GUI version"};

  // Log file path (empty if logging is disabled for this session)
  std::filesystem::path _logPath{};

  // Content window (text rendering and scrolling)
  ContentWindow _contentWindow{};

  // Status bar (docked at bottom)
  StatusBarController _statusBar{};

  // Main menu state (format checkmarks, MRU section, popup enable states)
  MenuController _menu{};

  // Find bar (docked at bottom, hidden by default)
  FindBar _findBar{};

  // Worker → GUI notification adapter for jobs (targets this window; set in onCreate)
  WinMessageNotifier _jobNotifier{};

  // Active export job (at most one at a time)
  std::unique_ptr<fview::ExportJob> _exportJob{};

  // Active print job (at most one at a time)
  std::unique_ptr<PrintJob> _printJob{};

  // The one background job: a print or an export, never
  // both. These say what runs, for the status bar's job part, File > Stop and the exit prompt.
  void startedJob(fview::JobKind kind);
  void finishedJob();
  std::optional<fview::JobKind> _jobKind{};
  std::string _jobPath{};
  std::string _jobProgress{};  ///< the status bar's job part: "Print: 42%"

  // Current settings loaded from file. Saved only on explicit save.
  fview::Settings _currentSettings{};

  /// The session's page attributes, as the print dialogs deal in them. See
  /// PageAttributes.h for why a DEVMODE is kept rather than rebuilt from the three
  /// PrintSettings fields each time: it carries the driver's own choices too.
  wil::unique_hglobal _sessionDevMode{};
  bool _sessionDevModeSeeded{false};

  // Formatter management
  std::string _currentFormatterName{"text"};

  // Autowrap management
  bool _autowrapEnabled{false};
  // The *autowidth the formatter was last given. A resize reformats only when the
  // width in columns changes -- a height-only drag, or one inside a column, reformatted
  // and refetched the whole view for nothing.
  size_t _appliedAutowidth{0};
  UINT_PTR _resizeTimerId{0};

  static constexpr UINT WM_RESIZE_TIMER{1001};
  static constexpr UINT RESIZE_DEBOUNCE_MS{250};

  // Window class name
  static constexpr wchar_t CLASS_NAME[] = L"FViewV5MainWindow";
};
