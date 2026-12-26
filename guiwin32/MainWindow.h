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
    _versionString = version;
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
  bool onCreate(WPARAM /*wParam*/, LPARAM /*lParam*/);
  bool onDestroy(WPARAM /*wParam*/, LPARAM /*lParam*/);
  bool onClose(WPARAM /*wParam*/, LPARAM /*lParam*/);
  bool onResize(WPARAM /*wParam*/, LPARAM /*lParam*/);
  bool onDpiChanged(WPARAM /*wParam*/, LPARAM /*lParam*/);
  bool onTimer(WPARAM /*wParam*/, LPARAM /*lParam*/);
  bool onCommand(WPARAM /*wParam*/, LPARAM /*lParam*/);
  bool onInitMenuPopup(WPARAM /*wParam*/, LPARAM /*lParam*/);
  bool onKeyDown(WPARAM wParam, LPARAM lParam);
  bool onDropFiles(WPARAM /*wParam*/, LPARAM /*lParam*/);
  bool onFileOpened(WPARAM /*wParam*/, LPARAM /*lParam*/);
  bool onError(WPARAM /*wParam*/, LPARAM /*lParam*/);
  bool onUpdateStatus(WPARAM /*wParam*/, LPARAM /*lParam*/);
  bool onSearchStatus(WPARAM /*wParam*/, LPARAM /*lParam*/);
  bool onStatusMessage(WPARAM /*wParam*/, LPARAM /*lParam*/);
  bool onSearchProgress(WPARAM /*wParam*/, LPARAM /*lParam*/);
  bool onBookmarkChanged(WPARAM /*wParam*/, LPARAM /*lParam*/);
  bool onExportProgress(WPARAM /*wParam*/, LPARAM /*lParam*/);
  bool onExportDone(WPARAM /*wParam*/, LPARAM /*lParam*/);
  bool onPrintProgress(WPARAM /*wParam*/, LPARAM /*lParam*/);
  bool onPrintFinalizing(WPARAM /*wParam*/, LPARAM /*lParam*/);
  bool onPrintDone(WPARAM /*wParam*/, LPARAM /*lParam*/);

  // File operations
  void onFileOpen(UINT /*commandId*/);
  void openFile(const std::wstring& filePath);

  // Settings
  void onSettings(UINT /*commandId*/);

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
  void onFileClose(UINT /*commandId*/);
  void onFileExit(UINT /*commandId*/);
  void onFilePrint(UINT /*commandId*/);
  void onFilePageSetup(UINT /*commandId*/);

  /// @brief Run the system Page Setup dialog owned by @p owner, then persist the result.
  /// @details Takes the owner rather than assuming _hwnd because the Settings dialog's
  ///          Print tab reaches this too, and a dialog owned by a window that a modal
  ///          dialog has disabled comes back to the wrong place when it closes.
  void runPageSetup(HWND owner);

  /// @brief Build the session DEVMODE on first use.
  void ensureSessionDevMode();
  void onFileExport(UINT /*commandId*/);
  void onFileStop(UINT /*commandId*/);

  /// @brief Add or promote a file path in the recent files list and persist
  void updateRecentFiles(const std::wstring& filePath);

  /// @brief Open a recently-used file by MRU menu command ID
  void onMruCommand(UINT commandId);

  // View menu handlers
  void zoomFont(UINT commandId);
  void onViewWrap(UINT /*commandId*/);
  void onRefresh(UINT /*commandId*/);
  void onGotoOffset(UINT /*commandId*/);

  // Help menu handlers
  void onViewShowTitles(UINT /*commandId*/);
  void onViewShowGutter(UINT /*commandId*/);
  void onViewCaptureTitles(UINT /*commandId*/);
  void onViewClearTitles(UINT /*commandId*/);
  /// @brief Push the current titles and the screen flag into the view.
  void applyTitles();
  void onHelpAbout(UINT /*commandId*/);
  void onHelpOpenLog(UINT /*commandId*/);
  void onHelpDetailedLog(UINT /*commandId*/);
#ifndef NDEBUG
  void onHelpHealFaults(UINT);
#endif
  static INT_PTR CALLBACK aboutDialogProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);

  // Edit menu handlers
  void onEditCopy(UINT /*commandId*/);
  void onEditSelectAll(UINT /*commandId*/);

  // Find bar helpers
  void onFindOpen(UINT /*commandId*/);
  void onFindClose(UINT /*commandId*/);
  void onFindNext(UINT /*commandId*/);
  void onFindPrev(UINT /*commandId*/);
  void onFindBookmarkAll(UINT /*commandId*/);
  void onFindStop(UINT /*commandId*/);
  void onSearchStarted();

  // Bookmark command handlers
  void onBookmarkToggle(UINT /*commandId*/);
  void onBookmarkNext(UINT /*commandId*/);
  void onErrorNext(UINT /*commandId*/);
  void onErrorPrev(UINT /*commandId*/);
  void onBookmarkPrev(UINT /*commandId*/);
  void onBookmarkClear(UINT /*commandId*/);
  void onBookmarkSave(UINT /*commandId*/);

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
  std::wstring _versionString{L"FView GUI version"};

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
  static constexpr wchar_t CLASS_NAME[]{L"FViewV5MainWindow"};
};
