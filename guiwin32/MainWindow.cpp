#include "MainWindow.h"
#include "DpiScale.h"
#include "messages.h"
#include "Helpers.h"
#include "PageAttributes.h"
#include "dialogs/SettingsDialog.h"
#include "dialogs/ExportDialog.h"
#include "dialogs/GotoDialog.h"
#include "jobs/PrintJob.h"
#include "Settings.h"
#include "Manager.h"
#include "SettingsManager.h"
#include "ColorSchemes.h"
#include "SessionLog.h"
#include "FormatterOptionsImpl.h"
#ifndef NDEBUG
#include "FaultInjectingChunkReader.h"
#endif
#include <windowsx.h>
#include <shellapi.h>
#include <commdlg.h>
#include <commctrl.h>
#include <wil/result.h>
#include <sstream>
#include <iomanip>
#include <algorithm>
#include <filesystem>
#include <spdlog/spdlog.h>

#pragma comment(lib, "comctl32.lib")

namespace
{

constexpr const wchar_t* EMPTY_WINDOW_TITLE{L"FView File Viewer"};

struct AboutData
{
  const std::wstring&          version;
  const std::filesystem::path& settingsPath;
  const std::filesystem::path& bookmarkPath;
  const std::filesystem::path& colorsPath;
  const std::filesystem::path& logfilePath;
};

} // namespace

// Destructor (defined here where fview::Settings is complete)
MainWindow::~MainWindow() = default;

// Create and show the window
bool MainWindow::create(HINSTANCE hInstance, int nCmdShow,
                        const std::filesystem::path& settingsPath,
                        const std::filesystem::path& bookmarkPath,
                        const std::filesystem::path& colorsPath)
{
  _hInstance = hInstance;
  _settingsPath = settingsPath;
  _bookmarkPath = bookmarkPath;
  _colorsPath = colorsPath;

  // Register window class
  WNDCLASSEXW wc{};
  wc.cbSize = sizeof(WNDCLASSEXW);
  wc.style = CS_HREDRAW | CS_VREDRAW;
  wc.lpfnWndProc = MainWindow::windowProc;
  wc.hInstance = hInstance;
  wc.hIcon = LoadIcon(hInstance, MAKEINTRESOURCE(IDI_APP_ICON));
  wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
  wc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_WINDOW + 1);
  wc.lpszClassName = CLASS_NAME;
  wc.hIconSm = LoadIcon(hInstance, MAKEINTRESOURCE(IDI_APP_ICON));

  if (!RegisterClassExW(&wc))
  {
    SPDLOG_ERROR("RegisterClassExW: {}", GetLastError());
    return false;
  }

  // Load accelerators from resource
  _hAccel = LoadAcceleratorsW(hInstance, MAKEINTRESOURCEW(IDR_ACCELERATORS));

  // Create window with menu from resource
  _hwnd = CreateWindowExW(
    0,                                                    // Extended styles
    CLASS_NAME,                                           // Class name
    EMPTY_WINDOW_TITLE,                                   // Window title
    WS_OVERLAPPEDWINDOW,                                  // Style (no horizontal scrollbar)
    CW_USEDEFAULT, CW_USEDEFAULT,                         // Position
    1024, 768,                                            // Size
    nullptr,                                              // Parent
    LoadMenuW(hInstance, MAKEINTRESOURCEW(IDR_MAINMENU)), // Menu from resource
    hInstance,                                            // Instance
    this                                                  // User data (this pointer)
  );

  if (!_hwnd)
  {
    SPDLOG_ERROR("CreateWindowExW: {}", GetLastError());
    return false;
  }

  // The scale the window opened at; WM_DPICHANGED logs every change after this.
  SPDLOG_INFO("Window DPI: {} ({}%)", DpiScale::of(_hwnd).dpi, DpiScale::of(_hwnd).dpi * 100 / 96);

  // Started with --log-level=debug (or a Debug build, which defaults to it): already on.
  CheckMenuItem(GetMenu(_hwnd), ID_HELP_DETAILED_LOG,
                MF_BYCOMMAND | (fview::isDetailedLogging() ? MF_CHECKED : MF_UNCHECKED));

#ifndef NDEBUG
  // Debug only, so added here rather than in resource.rc: lets a person watch Refresh read
  // a range again once the --fault-at faults are turned off. Help is the last menu.
  if (HMENU menu{GetMenu(_hwnd)}; menu)
  {
    if (HMENU help{GetSubMenu(menu, GetMenuItemCount(menu) - 1)}; help)
    {
      AppendMenuW(help, MF_STRING, ID_HELP_HEAL_FAULTS, L"&Heal Read Faults");
    }
  }
#endif

  // Show window
  ShowWindow(_hwnd, nCmdShow);
  UpdateWindow(_hwnd);

  return true;
}

// Process messages
bool MainWindow::processMessages()
{
  BOOL status{};
  MSG msg{};

  auto switchToMe{[this](unsigned message)
  {
    if (GetActiveWindow() != _hwnd)
    {
      SetActiveWindow(_hwnd);
    }
    if (GetFocus() != _hwnd)
    {
      SetFocus(_hwnd);
    }
    SendMessage(_hwnd, WM_COMMAND, MAKEWPARAM(message, 0), 0);
  }};

  while (0 < (status = GetMessage(&msg, nullptr, 0, 0)))
  {
    SPDLOG_TRACE("MESSAGE: msg={}, wParam={}, lParam={} hwnd={:X}",
                fview::windowsMessageName(msg.message, msg.wParam, msg.lParam),
                static_cast<int64_t>(msg.wParam),
                static_cast<int64_t>(msg.lParam),
                reinterpret_cast<int64_t>(msg.hwnd));

    if (_findBar.isVisible() && msg.message == WM_KEYDOWN && LOWORD(msg.wParam) == VK_RETURN)
    {
      // Pressing ENTER while search window is up is equivalent to clicking "Find Next".
      switchToMe(ID_EDIT_FIND_NEXT);
    }
    // Escape in two steps: a running search is stopped and the
    // bar stays, to edit the query; otherwise the bar closes.
    else if (_findBar.isVisible() && msg.message == WM_KEYDOWN && LOWORD(msg.wParam) == VK_ESCAPE)
    {
      switchToMe(_contentWindow.isSearchRunning() ? ID_EDIT_FIND_STOP : ID_EDIT_FIND_CLOSE);
    }
    // The bar's mnemonics, caught here for the same reason Enter and Escape are:
    // IsDialogMessage handles Alt+letter only while focus is inside the bar, and a find
    // hands focus back to the main window (onFindNext), after which Alt+P would go to the menu
    // bar instead. Linux's mnemonics work wherever focus is.
    else if (_findBar.isVisible() && msg.message == WM_SYSKEYDOWN
             && (LOWORD(msg.wParam) == 'P' || LOWORD(msg.wParam) == 'N'
                 || LOWORD(msg.wParam) == 'M' || LOWORD(msg.wParam) == 'C'
                 || LOWORD(msg.wParam) == 'S'))
    {
      // While a search runs only Stop is live, as the bar shows; the handlers check too.
      switch (LOWORD(msg.wParam))
      {
      case 'P': switchToMe(ID_EDIT_FIND_PREV);     break;
      case 'N': switchToMe(ID_EDIT_FIND_NEXT);     break;
      case 'M': switchToMe(ID_EDIT_FIND_MARK_ALL); break;
      case 'S': switchToMe(ID_EDIT_FIND_STOP);     break;
      default:
        if (!_contentWindow.isSearchRunning())
        {
          _findBar.toggleMatchCase();
        }
        break;
      }
    }
    // IsDialogMessage claims every key aimed at the bar, so while focus was in the Find edit
    // no accelerator ran -- Ctrl+, Ctrl+G, F2 and the rest did nothing. Accelerators go
    // first now, as Qt's shortcuts do on Linux, except the two the edit needs for its own
    // text: Ctrl+C and Ctrl+A. (Ctrl+V, X and Z are not accelerators.)
    else if (_findBar.isVisible() && _hAccel
             && (msg.message == WM_KEYDOWN || msg.message == WM_SYSKEYDOWN)
             && IsChild(_findBar.getHwnd(), msg.hwnd)
             && !(GetKeyState(VK_CONTROL) < 0 && (msg.wParam == 'C' || msg.wParam == 'A'))
             && TranslateAcceleratorW(_hwnd, _hAccel, &msg))
    {  // NOLINT(bugprone-branch-clone): each condition dispatches the message; the order matters
      // An accelerator pressed in the find bar, translated and dispatched
    }
    else if (_findBar.isVisible() && IsDialogMessage(_findBar.getHwnd(), &msg))
    {
      // This was a find bar message, nothing more to do here
    }
    else if (_hAccel && TranslateAcceleratorW(_hwnd, _hAccel, &msg))
    {
      // This was an accelerator key, it was translated and dispatched
    }
    else
    {
      TranslateMessage(&msg);
      DispatchMessage(&msg);
    }
  }

  if (status < 0)
  {
    SPDLOG_ERROR("GetMessage: fatal error={}", GetLastError());
  }

  return status == 0;
}

// Static window procedure
LRESULT CALLBACK MainWindow::windowProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
  MainWindow* pThis{nullptr};

  if (msg == WM_NCCREATE)
  {
    // Store this pointer in window user data
    const CREATESTRUCT* pCreate{reinterpret_cast<CREATESTRUCT*>(lParam)};
    pThis = static_cast<MainWindow*>(pCreate->lpCreateParams);
    SetWindowLongPtr(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(pThis));
    pThis->_hwnd = hwnd;
  }
  else
  {
    // Retrieve this pointer from window user data
    pThis = reinterpret_cast<MainWindow*>(GetWindowLongPtr(hwnd, GWLP_USERDATA));
  }

  if (pThis)
  {
    return pThis->handleMessage(msg, wParam, lParam);
  }

  return DefWindowProc(hwnd, msg, wParam, lParam);
}

// Instance message handler
LRESULT MainWindow::handleMessage(UINT msg, WPARAM wParam, LPARAM lParam)
{
  SPDLOG_TRACE("MESSAGE: msg={}, wParam={}, lParam={} hwnd={:X}",
              fview::windowsMessageName(msg, wParam, lParam),
              static_cast<int64_t>(wParam),
              static_cast<int64_t>(lParam),
              reinterpret_cast<int64_t>(_hwnd));

  using MsgHandler = bool (MainWindow::*)(WPARAM, LPARAM);
  struct MsgEntry { UINT msg; MsgHandler handler; };
  static const MsgEntry TABLE[]
  {
    { .msg = WM_CREATE,                .handler = &MainWindow::onCreate           },
    { .msg = WM_DESTROY,               .handler = &MainWindow::onDestroy          },
    { .msg = WM_CLOSE,                 .handler = &MainWindow::onClose            },
    { .msg = WM_SIZE,                  .handler = &MainWindow::onResize           },
    { .msg = WM_DPICHANGED,            .handler = &MainWindow::onDpiChanged       },
    { .msg = WM_TIMER,                 .handler = &MainWindow::onTimer            },
    { .msg = WM_COMMAND,               .handler = &MainWindow::onCommand          },
    { .msg = WM_INITMENUPOPUP,         .handler = &MainWindow::onInitMenuPopup    },
    { .msg = WM_KEYDOWN,               .handler = &MainWindow::onKeyDown          },
    { .msg = WM_DROPFILES,             .handler = &MainWindow::onDropFiles        },
    { .msg = WM_USER_FILE_OPENED,      .handler = &MainWindow::onFileOpened       },
    { .msg = WM_USER_ERROR,            .handler = &MainWindow::onError            },
    { .msg = WM_USER_UPDATE_STATUS,    .handler = &MainWindow::onUpdateStatus     },
    { .msg = WM_USER_SEARCH_STATUS,    .handler = &MainWindow::onSearchStatus     },
    { .msg = WM_USER_STATUS_MESSAGE,   .handler = &MainWindow::onStatusMessage    },
    { .msg = WM_USER_SEARCH_PROGRESS,  .handler = &MainWindow::onSearchProgress   },
    { .msg = WM_USER_BOOKMARK_CHANGED, .handler = &MainWindow::onBookmarkChanged  },
    { .msg = WM_USER_EXPORT_PROGRESS,  .handler = &MainWindow::onExportProgress   },
    { .msg = WM_USER_EXPORT_DONE,      .handler = &MainWindow::onExportDone       },
    { .msg = WM_USER_PRINT_PROGRESS,   .handler = &MainWindow::onPrintProgress    },
    { .msg = WM_USER_PRINT_FINALIZING, .handler = &MainWindow::onPrintFinalizing  },
    { .msg = WM_USER_PRINT_DONE,       .handler = &MainWindow::onPrintDone        },
  };

  for (const auto& entry : TABLE)
  {
    if (entry.msg == msg)
    {
      if ((this->*entry.handler)(wParam, lParam))
      {
        return 0;
      }
      break;
    }
  }
  return DefWindowProc(_hwnd, msg, wParam, lParam);
}

// WM_CREATE handler
bool MainWindow::onCreate(WPARAM /*wParam*/, LPARAM /*lParam*/)
{
  using namespace fview;

  // Export/print job notifications target this window
  _jobNotifier.setTarget(_hwnd);

  // Create status bar
  if (!_statusBar.create(_hInstance, _hwnd))
  {
    SPDLOG_ERROR("Failed to create status bar");
  }

  // Create content window
  RECT rect;
  GetClientRect(_hwnd, &rect);
  if (!_contentWindow.create(_hInstance, _hwnd, 0, 0, rect.right, rect.bottom, _bookmarkPath))
  {
    SPDLOG_ERROR("Failed to create content window");
  }

  // Create find bar (hidden by default)
  if (!_findBar.create(_hInstance, _hwnd))
  {
    SPDLOG_ERROR("Failed to create find bar");
  }

  // Bind menu controller and formatter registry (hardcoded for now) before
  // applySettings() below — it updates menu checkmarks through the controller
  _menu.initialize(_hwnd,
  {
    { .id = "text", .displayName = L"&Text",     .acceleratorKey = L'T',
      .commandId = ID_FORMAT_TEXT },
    { .id = "hex",  .displayName = L"&Hex Dump", .acceleratorKey = L'H',
      .commandId = ID_FORMAT_HEX  },
    { .id = "strings", .displayName = L"&Strings", .acceleratorKey = L'S',
      .commandId = ID_FORMAT_STRINGS }
  });

  // Apply settings loaded in create()
  if (!_settingsPath.empty())
  {
    _currentSettings = fview::SettingsManager::load(_settingsPath);
    // settings.json holds no colours: they come from colors.json, or are the FView scheme.
    _colorsNote = fview::loadColorsInto(_currentSettings, _colorsPath);
    SPDLOG_INFO("Settings: {}", fview::summarizeForLog(_currentSettings));
    applySettings(_currentSettings);
    SPDLOG_DEBUG("applied-settings from {}", _settingsPath.string());
  }


  // Set initial format menu checkmarks from formatter registry
  _menu.updateFormatMenuCheckmarks(_currentFormatterName);

  // Layout children (content window and status bar)
  layoutChildren();

  DragAcceptFiles(_hwnd, TRUE);
  return true;
}

// WM_CLOSE handler: exit with a job running asks first.
// Returning true keeps the window; false lets DefWindowProc destroy it.
bool MainWindow::onClose(WPARAM /*wParam*/, LPARAM /*lParam*/)
{
  if (!_jobKind)
  {
    return false;
  }
  const std::wstring prompt{fview::m2w(fview::jobRunningPrompt(*_jobKind, _jobPath))};
  if (MessageBoxW(_hwnd, prompt.c_str(), L"FView", MB_YESNO | MB_ICONQUESTION | MB_DEFBUTTON2) != IDYES)
  {
    return true;
  }
  SPDLOG_INFO("Exit while {} runs: stopped", *_jobKind == fview::JobKind::Print ? "a print" : "an export");
  onFileStop(ID_FILE_STOP);
  return false;
}

// WM_DESTROY handler
bool MainWindow::onDestroy(WPARAM /*wParam*/, LPARAM /*lParam*/)
{
  cancelResizeTimer();
  PostQuitMessage(0);
  return true;
}

// WM_DPICHANGED handler
//
// Only what Windows requires: move to the rect it suggests. That WM_SIZE lays everything
// out, and everything that draws or lays out asks the window for its DPI at that moment
// (DpiScale::of) -- nothing is forwarded or stored here.
// Dialog-template children (the Find bar) are rescaled by Windows itself.
bool MainWindow::onDpiChanged(WPARAM wParam, LPARAM lParam)
{
  SPDLOG_INFO("WM_DPICHANGED: dpi={}", HIWORD(wParam));

  const RECT* suggested{reinterpret_cast<const RECT*>(lParam)};
  SetWindowPos(_hwnd, nullptr, suggested->left, suggested->top,
               suggested->right - suggested->left, suggested->bottom - suggested->top,
               SWP_NOZORDER | SWP_NOACTIVATE);
  // A change of scale that happens to leave the pixel size alone sends no WM_SIZE.
  _contentWindow.invalidate();

  // One layout is enough. A second, posted after this handler, was tried and removed: the
  // Find bar's font is already rescaled when the WM_SIZE above lays out, so
  // FindBar::preferredHeight() measures the new size first time. Tested across
  // 100% <-> 150% monitors and 100/125/150/175/200% on the fly.
  return true;
}

// WM_SIZE handler
bool MainWindow::onResize(WPARAM /*wParam*/, LPARAM /*lParam*/)
{
  layoutChildren();

  if (_autowrapEnabled)
  {
    cancelResizeTimer();
    _resizeTimerId = SetTimer(_hwnd, WM_RESIZE_TIMER, RESIZE_DEBOUNCE_MS, nullptr);
  }
  return true;
}

// WM_TIMER handler
bool MainWindow::onTimer(WPARAM wParam, LPARAM /*lParam*/)
{
  if (wParam != WM_RESIZE_TIMER)
  {
    return false;
  }
  cancelResizeTimer();
  if (_autowrapEnabled &&
      _contentWindow.getScrollView().getRenderInfo().visibleColumns != _appliedAutowidth)
  {
    applyAutowrapState();
  }
  return true;
}

// WM_INITMENUPOPUP handler — enable/disable menu items before display
bool MainWindow::onInitMenuPopup(WPARAM wParam, LPARAM lParam)
{
  if (HIWORD(lParam) == 0)  // Not the system (window) menu
  {
    MenuController::PopupState state{};
    state.fileOpen = !_currentFilePath.empty();
    state.jobRunning = _jobKind.has_value();
    state.stopText = fview::m2w(_jobKind ? fview::stopMenuText(*_jobKind) : fview::idleStopMenuText());
    state.bookmarkPersistenceEnabled = _contentWindow.isBookmarkPersistenceEnabled();
    state.showTitles = _currentSettings.layout.display.showTitles;
    state.showGutter = _currentSettings.layout.display.showGutter;
    state.haveTitles = !_currentSettings.titles.empty();
    state.haveErrorLines = _contentWindow.hasErrorLines();
    _menu.onInitMenuPopup(reinterpret_cast<HMENU>(wParam), state, _currentSettings.recentFiles);
  }
  return true;
}

// WM_DROPFILES handler
bool MainWindow::onDropFiles(WPARAM wParam, LPARAM /*lParam*/)
{
  HDROP hDrop{reinterpret_cast<HDROP>(wParam)};
  wchar_t path[MAX_PATH]{};
  if (DragQueryFileW(hDrop, 0, path, MAX_PATH))
  {
    openFile(path);
  }
  DragFinish(hDrop);
  return true;
}

// WM_USER_BOOKMARK_CHANGED handler
bool MainWindow::onBookmarkChanged(WPARAM /*wParam*/, LPARAM /*lParam*/)
{
  updateStatusBar();
  return true;
}

void MainWindow::layoutChildren()
{
  if (!_hwnd)
  {
    return;
  }

  RECT rect;
  GetClientRect(_hwnd, &rect);
  const int clientWidth{rect.right};
  int clientHeight{rect.bottom};

  // Resize and position status bar at bottom
  _statusBar.onParentResize();
  clientHeight -= _statusBar.getHeight();

  // Find bar: docked at bottom (above status bar) when visible
  int findBarH{0};
  if (_findBar.isVisible())
  {
    HWND hwndFindBar{_findBar.getHwnd()};
    findBarH = _findBar.preferredHeight();
    SetWindowPos(hwndFindBar, nullptr,
                 0, clientHeight - findBarH,
                 clientWidth, findBarH,
                 SWP_NOZORDER | SWP_NOACTIVATE);
  }

  // Position content window in remaining space
  if (auto hwnd{_contentWindow.getHwnd()}; hwnd)
  {
    const int contentH{clientHeight - findBarH};
    SetWindowPos(hwnd, nullptr, 0, 0, clientWidth, (std::max)(contentH, 0), SWP_NOZORDER);
  }
}

// WM_COMMAND handler
bool MainWindow::onCommand(WPARAM wParam, LPARAM /*lParam*/)
{
  using CmdHandler = void (MainWindow::*)(UINT);
  struct CmdEntry { UINT first; UINT last; CmdHandler handler; };
  static const CmdEntry TABLE[]
  {
    { .first = ID_FILE_OPEN,           .last = 0,                   .handler = &MainWindow::onFileOpen          },
    { .first = ID_FILE_CLOSE,          .last = 0,                   .handler = &MainWindow::onFileClose         },
    { .first = ID_FILE_EXIT,           .last = 0,                   .handler = &MainWindow::onFileExit          },
    { .first = ID_FILE_PRINT,          .last = 0,                   .handler = &MainWindow::onFilePrint         },
    { .first = ID_FILE_PAGE_SETUP,     .last = 0,                   .handler = &MainWindow::onFilePageSetup     },
    { .first = ID_FILE_EXPORT,         .last = 0,                   .handler = &MainWindow::onFileExport        },
    { .first = ID_EDIT_COPY,           .last = 0,                   .handler = &MainWindow::onEditCopy          },
    { .first = ID_EDIT_SELECT_ALL,     .last = 0,                   .handler = &MainWindow::onEditSelectAll     },
    { .first = ID_EDIT_FIND,           .last = 0,                   .handler = &MainWindow::onFindOpen          },
    { .first = ID_EDIT_FIND_NEXT,      .last = 0,                   .handler = &MainWindow::onFindNext          },
    { .first = ID_EDIT_FIND_PREV,      .last = 0,                   .handler = &MainWindow::onFindPrev          },
    { .first = ID_EDIT_FIND_CLOSE,     .last = 0,                   .handler = &MainWindow::onFindClose         },
    { .first = ID_EDIT_FIND_MARK_ALL,  .last = 0,                   .handler = &MainWindow::onFindBookmarkAll   },
    { .first = ID_EDIT_FIND_STOP,      .last = 0,                   .handler = &MainWindow::onFindStop          },
    { .first = ID_EDIT_ERROR_NEXT,     .last = 0,                   .handler = &MainWindow::onErrorNext         },
    { .first = ID_EDIT_ERROR_PREV,     .last = 0,                   .handler = &MainWindow::onErrorPrev         },
    { .first = ID_FILE_STOP,           .last = 0,                   .handler = &MainWindow::onFileStop          },
    { .first = ID_TOOLS_SETTINGS,      .last = 0,                   .handler = &MainWindow::onSettings          },
    // Note: Zoom commands must be contiguous and must match the expectations of zoomFont()
    { .first = ID_VIEW_ZOOM_IN,        .last = ID_VIEW_ZOOM_RESET,  .handler = &MainWindow::zoomFont            },
    { .first = ID_VIEW_WRAP,           .last = 0,                   .handler = &MainWindow::onViewWrap          },
    { .first = ID_VIEW_REFRESH,        .last = 0,                   .handler = &MainWindow::onRefresh           },
    { .first = ID_VIEW_GOTO,           .last = 0,                   .handler = &MainWindow::onGotoOffset        },
    { .first = ID_VIEW_SHOW_TITLES,    .last = 0,                   .handler = &MainWindow::onViewShowTitles    },
    { .first = ID_VIEW_CAPTURE_TITLES, .last = 0,                   .handler = &MainWindow::onViewCaptureTitles },
    { .first = ID_VIEW_CLEAR_TITLES,   .last = 0,                   .handler = &MainWindow::onViewClearTitles   },
    { .first = ID_HELP_ABOUT,          .last = 0,                   .handler = &MainWindow::onHelpAbout         },
    { .first = ID_HELP_OPEN_LOG,       .last = 0,                   .handler = &MainWindow::onHelpOpenLog       },
    { .first = ID_HELP_DETAILED_LOG,   .last = 0,                   .handler = &MainWindow::onHelpDetailedLog   },
#ifndef NDEBUG
    { .first = ID_HELP_HEAL_FAULTS,    .last = 0,                   .handler = &MainWindow::onHelpHealFaults    },
#endif
    { .first = ID_VIEW_SHOW_GUTTER,    .last = 0,                   .handler = &MainWindow::onViewShowGutter    },
    { .first = ID_BOOKMARK_TOGGLE,     .last = 0,                   .handler = &MainWindow::onBookmarkToggle    },
    { .first = ID_BOOKMARK_NEXT,       .last = 0,                   .handler = &MainWindow::onBookmarkNext      },
    { .first = ID_BOOKMARK_PREV,       .last = 0,                   .handler = &MainWindow::onBookmarkPrev      },
    { .first = ID_BOOKMARK_CLEAR,      .last = 0,                   .handler = &MainWindow::onBookmarkClear     },
    { .first = ID_BOOKMARK_SAVE,       .last = 0,                   .handler = &MainWindow::onBookmarkSave      },
    { .first = ID_FORMAT_BASE,         .last = ID_FORMAT_BASE + 99, .handler = &MainWindow::onFormatMenuCommand },
    { .first = ID_MRU_BASE,            .last = ID_MRU_LIMIT - 1,    .handler = &MainWindow::onMruCommand        },
  };

  bool handled{false};
  const UINT id{LOWORD(wParam)};
  for (const auto& entry : TABLE)
  {
    const UINT last{entry.last ? entry.last : entry.first};
    if (entry.first <= id && id <= last)
    {
      (this->*entry.handler)(id);
      handled = true;
      break;
    }
  }

  return handled;
}

// File→Open menu handler
void MainWindow::onFileOpen(UINT /*commandId*/)
{
  // Initialize OPENFILENAME structure
  wchar_t szFile[MAX_PATH]{{}};

  OPENFILENAMEW ofn{};
  ofn.lStructSize = sizeof(OPENFILENAMEW);
  ofn.hwndOwner = _hwnd;
  ofn.lpstrFile = szFile;
  ofn.nMaxFile = MAX_PATH;
  ofn.lpstrFilter = L"All Files (*.*)\0*.*\0Text Files (*.txt)\0*.txt\0";
  ofn.nFilterIndex = 1;
  ofn.lpstrFileTitle = nullptr;
  ofn.nMaxFileTitle = 0;
  ofn.lpstrInitialDir = nullptr;
  ofn.Flags = OFN_PATHMUSTEXIST | OFN_FILEMUSTEXIST | OFN_HIDEREADONLY;

  // Display the Open dialog
  if (GetOpenFileNameW(&ofn))
  {
    openFile(szFile);
  }
}

// Act on the command line, called from WinMain on startup: the formatter, the file, and
// anything wrong with them, which the parser has already logged.
void MainWindow::openFileOnStartup(const fview::CommandLine& commandLine)
{
  std::string note{};
  auto addNote{[&note](const std::string& text) { note += (note.empty() ? "" : "; ") + text; }};
  if (!_colorsNote.empty())
  {
    addNote(_colorsNote);
  }
  for (const std::string& problem : commandLine.problems)
  {
    addNote(problem);
  }

  // An unknown name is refused here, at the edge: switchFormatter() would write it into
  // _currentSettings.defaultFormatter, where the next save of any kind would persist it and
  // break every later launch. So say so, and open with the formatter in use.
  if (!commandLine.unknownFormatter.empty())
  {
    const std::string message{fview::unknownFormatterMessage(commandLine.unknownFormatter,
                                                             _currentFormatterName)};
    SPDLOG_WARN("Command line: {}", message);
    addNote(message);
  }
  else if (!commandLine.formatter.empty())
  {
    switchFormatter(commandLine.formatter);
  }

  // The status line and a sound, never a box. With a file to
  // open it is said when the file has loaded (onFileOpened()), whose message would
  // otherwise overwrite it at once; with none, nothing will, so it is said now.
  if (!note.empty())
  {
    MessageBeep(MB_ICONEXCLAMATION);
    if (commandLine.file.empty())
    {
      setStatusMessage(fview::m2w(note));
    }
    else
    {
      _openNote = fview::m2w(note);
    }
  }
  if (!commandLine.file.empty())
  {
    // Where to open it: the same start fviewcli would write from.
    // With --find the Find bar shows the query, so F3 carries on from the match.
    if (const fview::ExportRange start{fview::rangeFrom(commandLine)}; fview::asksForStart(start))
    {
      _contentWindow.setStartRequest(start);
      if (!start.find.empty())
      {
        _findBar.setSearch(fview::m2w(start.find), start.matchCase);
        _findBar.show();
        layoutChildren();
      }
    }
    openFile(fview::m2w(commandLine.file));
  }
}

// Open and display file
void MainWindow::openFile(const std::wstring& filePath)
{
  SPDLOG_INFO("Open: {}", fview::w2m(filePath));

  _currentFilePath = filePath;

  // Wrap needs the window's width in columns, and only a paint measures it. A file named on
  // the command line is opened before the first paint, so its read used to start at width 0
  // and the resize debounce re-read the whole first chunk 250 ms later at the real width.
  // Paint now, synchronously, and hand the formatter the width
  // before the open reads anything. Options only: there is nothing to refresh yet.
  if (_autowrapEnabled)
  {
    RedrawWindow(_contentWindow.getHwnd(), nullptr, nullptr, RDW_INVALIDATE | RDW_UPDATENOW);
    const size_t columns{_contentWindow.getScrollView().getRenderInfo().visibleColumns};
    if (0 < columns && columns != _appliedAutowidth)
    {
      using namespace fview::optionNames;
      _contentWindow.setFormatter("", {{AUTOWRAP, "true"}, {AUTOWIDTH, std::to_string(columns)}});
      _appliedAutowidth = columns;
    }
  }

  // Calculate initial viewport requirements
  size_t visibleLines{100};  // Default fallback
  auto renderInfo{_contentWindow.getScrollView().getRenderInfo()};
  visibleLines = renderInfo.linesVisible ? renderInfo.linesVisible : 100;

  _contentWindow.openFile(filePath, visibleLines * 2);
  updateRecentFiles(filePath);
}

// Show settings dialog
void MainWindow::onSettings(UINT /*commandId*/)
{
  // Sync mutable state from active components back into _currentSettings.
  // NOTE: appearance is NOT synced back from DisplayStyle. It has no reverse conversion
  // any more (getSettings() is gone with the old model) and needs none: _currentSettings
  // is the source of truth, and only the dialog writes to it.
  // NOTE: Only sync the fields LayoutConfig actually owns; lineSpacing and showHorizontalScrollBar
  // live only in Settings and must not be clobbered by toSettings().
  {
    const auto layout{_contentWindow.getScrollView().getLayout()};
    _currentSettings.layout.display.showGutter   = layout.showGutter;
    _currentSettings.layout.display.topMargin    = static_cast<int>(layout.topMargin);
  }
  _currentSettings.autowrap = _autowrapEnabled;

  // Show modal dialog. Page Setup is handed back out rather than run inside it: the
  // session DEVMODE and the settings file both live here, and the dialog is owned by the
  // Settings window so it closes back onto the tab that opened it.
  // The colours as they were, so OK writes colors.json only when they changed: a user who
  // never touches a colour never has the file.
  const fview::style::Appearance colorsBefore{_currentSettings.appearance};
  if (SettingsDialog::show(_hwnd, _currentSettings,
        [this](HWND owner) -> SettingsDialog::PageResult
        {
          runPageSetup(owner);
          return {.page = _currentSettings.layout.page, .printer = _currentSettings.printer};
        },
        SettingsDialog::SchemeHost{
          .folder = fview::schemeFolder(_colorsPath),
          .report = [this](const std::string& message)
          {
            MessageBeep(MB_ICONEXCLAMATION);
            setStatusMessage(fview::m2w(message));
          }}))
  {
    // User clicked OK - apply and save settings. Logged in full: what changed is what the
    // user sees next, and an options-only formatter change is otherwise only in debug.
    SPDLOG_INFO("Settings changed: {}", fview::summarizeForLog(_currentSettings));
    applySettings(_currentSettings);
    saveSettings(_settingsPath);
    if (!fview::sameColors(colorsBefore, _currentSettings.appearance))
    {
      static_cast<void>(fview::writeColors(_currentSettings.appearance, _colorsPath));
    }

    // Repaint to show changes
    _contentWindow.invalidate();
  }
}

// WM_USER_FILE_OPENED handler (forwarded from ContentWindow)
bool MainWindow::onFileOpened(WPARAM /*wParam*/, LPARAM /*lParam*/)
{
  // Opening a file cancels any search (ContentWindow::openFile()), so the bar is idle again.
  _findBar.setRunning(_contentWindow.isSearchRunning());
  auto metadata{_contentWindow.getFileMetadata()};

  if (!metadata.isValid)
  {
    if (!metadata.filePath.empty())
    {
      // The status line and a sound, never a box -- as the
      // recent-files menu already did for a file that has gone.
      SPDLOG_WARN("File not opened: {}: {}", fview::w2m(metadata.filePath), fview::w2m(metadata.message));
      _currentFilePath.clear();
      SetWindowTextW(_hwnd, EMPTY_WINDOW_TITLE);
      const std::wstring name{std::filesystem::path{metadata.filePath}.filename().wstring()};
      setStatusMessage(L"File not opened: " + name
                       + (metadata.message.empty() ? L"" : L" \u2014 " + metadata.message));
      MessageBeep(MB_ICONEXCLAMATION);
      _openNote.clear();
      updateStatusBar();
    }
    else
    {
      // File was closed — title and status message already set by onFileClose();
      // updateStatusBar() clears the position/offset parts now that totalSize=0
      updateStatusBar();
    }
    return true;
  }

  std::wstring title{L"FView - "};
  const size_t lastSlash{metadata.filePath.find_last_of(L"\\/")};
  if (lastSlash != std::wstring::npos)
  {
    title += metadata.filePath.substr(lastSlash + 1);
  }
  else
  {
    title += metadata.filePath;
  }
  SetWindowTextW(_hwnd, title.c_str());

  // "Opened <path>, <size>", the path shortened to fit the message part as it is now.
  // Something said about the open before it finished -- an unknown -f formatter -- would be
  // overwritten by this message, so it rides along with it, and the path gives way to it.
  setStatusMessage(fview::m2w(fview::openedMessage(
    fview::w2m(metadata.filePath), metadata.fileSize, fview::w2m(_openNote),
    _statusBar.messageWidth(),
    [this](const std::string& text) { return _statusBar.textWidth(text); })));
  _openNote.clear();
  updateStatusBar();
  return true;
}

// WM_USER_ERROR handler
bool MainWindow::onError(WPARAM /*wParam*/, LPARAM /*lParam*/)
{
  // The status line and a sound, never a box.
  auto error{_contentWindow.getLastError()};
  if (!error.empty())
  {
    SPDLOG_ERROR("Content error: {}", fview::w2m(error));
    setStatusMessage(L"Error: " + error);
    MessageBeep(MB_ICONEXCLAMATION);
  }
  return true;
}

// WM_USER_UPDATE_STATUS handler
bool MainWindow::onUpdateStatus(WPARAM /*wParam*/, LPARAM /*lParam*/)
{
  updateStatusBar();
  return true;
}

// WM_USER_STATUS_MESSAGE handler: ContentWindow's short-lived text, e.g. a wrap.
bool MainWindow::onStatusMessage(WPARAM /*wParam*/, LPARAM lParam)
{
  const std::unique_ptr<std::wstring> message{reinterpret_cast<std::wstring*>(lParam)};
  if (message)
  {
    setStatusMessage(*message);
  }
  return true;
}

// WM_USER_SEARCH_STATUS handler: what a Find or Mark All came to goes to the status bar's
// message part, like every other outcome -- not to a label in the Find bar, which has no room for "skipped 2 read errors, first at ...".
bool MainWindow::onSearchStatus(WPARAM /*wParam*/, LPARAM /*lParam*/)
{
  _findBar.setRunning(_contentWindow.isSearchRunning());
  if (const std::wstring status{_contentWindow.getSearchStatus()}; !status.empty())
  {
    setStatusMessage(status);
  }
  return true;
}

// WM_USER_SEARCH_PROGRESS handler: the Find bar's progress field, first after 1 s, then each 1 s
bool MainWindow::onSearchProgress(WPARAM /*wParam*/, LPARAM /*lParam*/)
{
  _findBar.setProgress(_contentWindow.getSearchProgress());
  return true;
}

bool MainWindow::onKeyDown(WPARAM wParam, LPARAM lParam)
{
  if (wParam == 'F' && GetKeyState(VK_CONTROL) < 0)
  {
    onFindOpen(ID_EDIT_FIND);
    return true;
  }

  if (wParam == VK_F3 && _findBar.isVisible())
  {
    if (GetKeyState(VK_SHIFT) < 0)
    {
      onFindPrev(ID_EDIT_FIND_PREV);
    }
    else
    {
      onFindNext(ID_EDIT_FIND_NEXT);
    }
    return true;
  }

  return _contentWindow.handleKeyDown(wParam, lParam);
}

// Apply settings to all components
void MainWindow::applySettings(const fview::Settings& settings)
{
  SPDLOG_DEBUG("Applying settings to components");

  _contentWindow.getDisplayStyle().applySettings(settings.appearance);
  _contentWindow.getDisplayStyle().setLineSpacing(settings.appearance.display.body.lineSpacing);
  auto layoutConfig{VirtualScrollView::LayoutConfig::fromSettings(settings.layout.display)};
  _contentWindow.getScrollView().setLayout(layoutConfig);
  _contentWindow.setShowHorizontalScrollBar(settings.layout.display.showHorizontalScrollBar);

  _autowrapEnabled = settings.autowrap;

  std::string formatterName{settings.defaultFormatter};
  if (formatterName.empty())
  {
    formatterName = "text";
  }

  applyFormatterOptions(formatterName);

  SPDLOG_DEBUG("Applied settings: formatter='{}' autowrap={}", formatterName, _autowrapEnabled);

  _currentSettings = settings;

  // After _currentSettings is assigned: applyTitles() reads it, so pushing the view's copy
  // before this line would show whatever the previous settings held. This is also what
  // makes titles survive a restart and a Settings-dialog OK, not just the View menu.
  applyTitles();
}

// Save current settings to file
bool MainWindow::saveSettings(const std::filesystem::path& settingsPath)
{
  SPDLOG_DEBUG("Saving settings to: {}", settingsPath.string());

  // Sync mutable state from active components.
  // NOTE: appearance is NOT synced back from DisplayStyle — see onSettings(). It is
  // written only by the dialog, so what is in _currentSettings is what gets saved.
  // NOTE: Only sync the fields LayoutConfig actually owns; lineSpacing and showHorizontalScrollBar
  // live only in Settings and must not be clobbered by toSettings().
  {
    const auto layout{_contentWindow.getScrollView().getLayout()};
    _currentSettings.layout.display.showGutter   = layout.showGutter;
    _currentSettings.layout.display.topMargin    = static_cast<int>(layout.topMargin);
  }
  _currentSettings.autowrap = _autowrapEnabled;

  // Save to file
  bool success(false);
  if (!settingsPath.empty())
  {
    // SettingsManager logs the outcome, and a failure with its cause.
    success = fview::SettingsManager::save(_currentSettings, settingsPath);
  }

  return success;
}

// Handle Format menu command
void MainWindow::onFormatMenuCommand(UINT commandId)
{
  if (const auto* formatter{_menu.findFormatterByCommand(commandId)}; formatter)
  {
    SPDLOG_DEBUG("Format menu command: {} ({})", fview::w2m(formatter->displayName), formatter->id);
    switchFormatter(formatter->id);
  }
  else
  {
    SPDLOG_WARN("Unknown format command ID: {}", commandId);
  }
}

// Switch to a different formatter
void MainWindow::switchFormatter(const std::string& formatterName)
{
  if (formatterName == _currentFormatterName)
  {
    SPDLOG_DEBUG("Already using formatter: {}", formatterName);
    return;
  }

  SPDLOG_INFO("Switching formatter: {} -> {}", _currentFormatterName, formatterName);

  VirtualScrollView::RenderInfo renderInfo{};
  renderInfo = _contentWindow.getScrollView().getRenderInfo();

  // Apply new formatter without triggering a data refresh yet.
  applyFormatterOptions(formatterName, false);

  // Refresh with a lead-back start offset so that topOffset falls inside a fully-formed
  // line in the new formatter (needed when switching from a fixed-width formatter like hex
  // where the current topOffset may not coincide with any text line boundary).
  // LineCache::find uses inRange semantics, so renderLines snaps topOffset to the
  // containing line's actual start automatically.
  static constexpr size_t LEAD_BYTES{4096};
  const uint64_t startOffset{LEAD_BYTES < renderInfo.topOffset ? renderInfo.topOffset - LEAD_BYTES : 0};
  // Cover from startOffset to at least nextOffset (the byte after the last rendered line
  // under the old formatter). If nextOffset is not yet known (no render done), fall back
  // to two chunks so the lead region plus one full read chunk are always present.
  const size_t totalBytes{startOffset < renderInfo.nextOffset
                    ? static_cast<size_t>(renderInfo.nextOffset - startOffset)
                    : LEAD_BYTES * 2};
  _contentWindow.refreshData(startOffset, 0, totalBytes);

  _menu.updateFormatMenuCheckmarks(formatterName);

  _currentSettings.defaultFormatter = formatterName;

  updateStatusBar();
}

// Toggle word wrap
void MainWindow::autowrapOption(bool enabled)
{
  // Toggle autowrap state
  _autowrapEnabled = enabled;

  // Update menu checkmark
  _menu.setWrapChecked(_autowrapEnabled);

  // Apply new autowrap state
  applyAutowrapState();

  // Update status bar
  updateStatusBar();
}

void MainWindow::applyAutowrapState()
{
  using namespace fview::optionNames;

  auto renderInfo{_contentWindow.getScrollView().getRenderInfo()};

  SPDLOG_DEBUG("AUTOWRAP {} columns={}",
              _autowrapEnabled ? "enabled" : "disabled",
              renderInfo.visibleColumns);

  // Enable/disable autowrap and set current window width in characters
  _contentWindow.setFormatter("",
                              {
                                {AUTOWRAP, _autowrapEnabled ? "true" : "false"},
                                {AUTOWIDTH, std::to_string(renderInfo.visibleColumns)},
                              });
  _appliedAutowidth = renderInfo.visibleColumns;

  refreshFormattedData();
  // Do not invalidate here, wait for data ready
}

void MainWindow::applyFormatterOptions(const std::string& formatterName, bool doRefresh)
{
  using namespace fview::optionNames;

  // Determine which formatter to use
  std::string targetFormatter{formatterName.empty() ? _currentFormatterName : formatterName};
  if (targetFormatter.empty())
  {
    targetFormatter = "text";  // Safe fallback
  }

  SPDLOG_DEBUG("Applying formatter options: {}", targetFormatter);

  // Get formatter options from settings
  fview::FormatterOptions formatterOptions{};
  auto it{_currentSettings.formatting.find(targetFormatter)};
  if (it != _currentSettings.formatting.end())
  {
    formatterOptions = it->second.options;
  }

  // Add ephemeral autowrap options
  VirtualScrollView::RenderInfo renderInfo{};
  renderInfo = _contentWindow.getScrollView().getRenderInfo();
  formatterOptions[AUTOWRAP] = _autowrapEnabled ? "true" : "false";
  formatterOptions[AUTOWIDTH] = std::to_string(renderInfo.visibleColumns);
  _appliedAutowidth = renderInfo.visibleColumns;

  // Apply to ContentWindow's DataProvider
  _contentWindow.setFormatter(formatterName, formatterOptions);

  // Update menu checkbox to reflect state
  _menu.setWrapChecked(_autowrapEnabled);

  // Update current formatter if changing
  if (!formatterName.empty())
  {
    _currentFormatterName = targetFormatter;
  }

  if (doRefresh)
  {
    refreshFormattedData();
  }
}

void MainWindow::refreshFormattedData()
{
  auto renderInfo{_contentWindow.getScrollView().getRenderInfo()};
  _contentWindow.refreshData(renderInfo.topOffset, renderInfo.linesVisible);
}

void MainWindow::zoomFont(UINT commandId)
{
  const bool changed{commandId == ID_VIEW_ZOOM_IN    ? _contentWindow.getDisplayStyle().increaseFontSize() :
               commandId == ID_VIEW_ZOOM_OUT   ? _contentWindow.getDisplayStyle().decreaseFontSize() :
               commandId == ID_VIEW_ZOOM_RESET ? _contentWindow.getDisplayStyle().resetFontSize() :
               false};
  if (changed)
  {
    SPDLOG_INFO("Zoom: {}, now {:.1f}pt",
                commandId == ID_VIEW_ZOOM_IN ? "in" : commandId == ID_VIEW_ZOOM_OUT ? "out" : "reset",
                _contentWindow.getDisplayStyle().getFontSize());
    _contentWindow.getDisplayStyle().discardResources();
    // ContentWindow will recreate resources on next paint
    _contentWindow.invalidate();
  }
}

void MainWindow::cancelResizeTimer()
{
  if (_resizeTimerId != 0)
  {
    KillTimer(_hwnd, WM_RESIZE_TIMER);
    _resizeTimerId = 0;
  }
}

//=============================================================================
// Status Bar
//=============================================================================

void MainWindow::setStatusMessage(const std::wstring& message)
{
  _statusBar.setMessage(message);
}

// Assemble a StatusData snapshot from current state and hand it to the controller
void MainWindow::updateStatusBar()
{
  const auto renderInfo{_contentWindow.getScrollView().getRenderInfo()};

  // What the parts say is fview::statusTexts()'s, shared with Linux; this only gathers state.
  fview::StatusData data{};
  data.hasFile = !_currentFilePath.empty();
  data.topOffset = renderInfo.topOffset;
  data.totalSize = renderInfo.totalSize;
  data.autowrap = _autowrapEnabled;
  data.bookmarkCount = _contentWindow.getBookmarkCount();
  data.formatterName = _currentFormatterName;
  data.job = _jobProgress;
  if (auto it{_currentSettings.formatting.find(_currentFormatterName)};
      it != _currentSettings.formatting.end())
  {
    data.formatterOptions = it->second.options;
  }

  _statusBar.update(data);
}

//=============================================================================
// File menu handlers
//=============================================================================

// Add or promote a path in the recent-files list, persist, and rebuild the menu
void MainWindow::updateRecentFiles(const std::wstring& filePath)
{
  MenuController::addRecentFile(_currentSettings.recentFiles, fview::w2m(filePath));

  saveSettings(_settingsPath);
  // Rebuild MRU menu now in case an accelerator is used to open a file.
  _menu.buildMruMenu(_currentSettings.recentFiles);
}

// Open a recently-used file chosen from the MRU menu
void MainWindow::onMruCommand(UINT commandId)
{
  const int mruIndex{static_cast<int>(commandId - ID_MRU_BASE)};
  if (0 <= mruIndex && mruIndex < static_cast<int>(_currentSettings.recentFiles.size()))
  {
    const std::wstring filePath{fview::m2w(_currentSettings.recentFiles[mruIndex])};
    if (GetFileAttributesW(filePath.c_str()) == INVALID_FILE_ATTRIBUTES)
    {
      auto lastError{GetLastError()};
      SPDLOG_WARN("MRU file not opened, error={}(0x{:X}) file={}", lastError, lastError, fview::w2m(filePath));
      const std::filesystem::path path{filePath};
      const std::wstring name{path.filename().wstring()};
      setStatusMessage(L"File not opened: " + name);
      MessageBeep(MB_ICONEXCLAMATION);
      _currentSettings.recentFiles.erase(_currentSettings.recentFiles.begin() + mruIndex);
      saveSettings(_settingsPath);
      // Rebuild MRU menu now in case an accelerator is used to open a file.
      _menu.buildMruMenu(_currentSettings.recentFiles);
    }
    else
    {
      openFile(filePath);
    }
  }
  else
  {
    MessageBeep(MB_ICONINFORMATION);
  }
}

void MainWindow::onFileClose(UINT /*commandId*/)
{
  if (!_currentFilePath.empty())
  {
    SPDLOG_INFO("Closed: {}", fview::w2m(_currentFilePath));
    _contentWindow.closeFile();
    _currentFilePath.clear();

    SetWindowTextW(_hwnd, EMPTY_WINDOW_TITLE);
    setStatusMessage(fview::m2w(fview::readyMessage()));
    updateStatusBar();
  }
}

void MainWindow::onFilePrint(UINT /*commandId*/)
{
  if (_currentFilePath.empty() || _jobKind)
  {
    return;
  }

  PrintConfiguration config;
  config.page = _currentSettings.layout.page;
  config.appearance = _currentSettings.appearance.page;
  config.titles = _currentSettings.titles;
  config.inputPath = fview::w2m(_currentFilePath);
  config.inputType = "auto";
  config.formatterName = _currentFormatterName;
  // config.startOffset stays 0: a print is the whole file, whatever the view shows, and the
  // dialog's page range counts from its top.
  config.pagesToPrint = 0;
  config.bookmarks = _contentWindow.getBookmarks();

  const auto it{_currentSettings.formatting.find(_currentFormatterName)};
  if (it != _currentSettings.formatting.end())
  {
    config.formatterOptions = it->second.options;
  }

  if (_autowrapEnabled)
  {
    // Page width must be supplied by the print job once page geometry is known.
    config.formatterOptions[fview::optionNames::AUTOWRAP] = "true";
  }

  // A clone, and the job frees it: what the user changes in the print dialog belongs to
  // that job, not to the session. Page Setup is where a lasting choice is made -- the same
  // split every other Windows application draws.
  ensureSessionDevMode();
  _printJob = PrintJob::showDialogAndStart(_hwnd, &_jobNotifier, config,
                                            cloneDevMode(_sessionDevMode.get()));

  if (_printJob)
  {
    SPDLOG_INFO("Print job started for file: {}", fview::w2m(_currentFilePath));
    startedJob(fview::JobKind::Print);
  }
}

void MainWindow::startedJob(fview::JobKind kind)
{
  _jobKind = kind;
  _jobPath = fview::w2m(_currentFilePath);
  _jobProgress = fview::jobProgressText(kind, 0, 1);
  setStatusMessage(fview::m2w(fview::jobStartedMessage(kind)));
  updateStatusBar();
}

void MainWindow::finishedJob()
{
  _jobKind.reset();
  _jobPath.clear();
  _jobProgress.clear();
  updateStatusBar();
}

// File > Stop: the job ends, and says how when its Done notice arrives ("Print cancelled").
void MainWindow::onFileStop(UINT /*commandId*/)
{
  if (!_jobKind)
  {
    return;
  }
  SPDLOG_INFO("Stop: {}", *_jobKind == fview::JobKind::Print ? "print" : "export");
  if (*_jobKind == fview::JobKind::Print && _printJob)
  {
    _printJob->abort();
  }
  else if (*_jobKind == fview::JobKind::Export && _exportJob)
  {
    _exportJob->cancel();
  }
}

void MainWindow::onFilePageSetup(UINT /*commandId*/)
{
  runPageSetup(_hwnd);
}

void MainWindow::ensureSessionDevMode()
{
  if (_sessionDevModeSeeded)
  {
    return;
  }
  _sessionDevModeSeeded = true;

  // Deferred to first use rather than done at startup: seeding opens the default printer,
  // and one that is switched off, unreachable, or on a slow network queue takes its time
  // answering. Opening files instantly is this program's whole premise, so a run that
  // never prints must not pay for the print subsystem. Linux defers its QPrinter for the
  // same reason -- see ensureSessionPageLayout() in guilinux/MainWindow.cpp.
  _sessionDevMode.reset(createSeededDevMode(_currentSettings.layout.page, _currentSettings.printer));
}

void MainWindow::runPageSetup(HWND owner)
{
  ensureSessionDevMode();

  PAGESETUPDLGW psd{};
  psd.lStructSize = sizeof(psd);
  psd.hwndOwner = owner;
  psd.Flags = PSD_MARGINS | PSD_INTHOUSANDTHSOFINCHES;
  // The dialog owns the DEVMODE it is given and may reallocate it, so it gets a clone.
  // The session copy then survives a Cancel unchanged, which is the whole point of
  // keeping one: the user backing out of this dialog must not lose what the last one set.
  psd.hDevMode = cloneDevMode(_sessionDevMode.get());
  // Same pairing rule as the print dialogs: without a DEVNAMES this dialog would reopen on
  // the queue's defaults rather than on what it stored last time. See PageAttributes.h.
  psd.hDevNames = createSeededDevNames();

  const fview::SheetLayout& ps{_currentSettings.layout.page};
  psd.rtMargin.top = static_cast<LONG>(ps.margins.top * 1000);
  psd.rtMargin.bottom = static_cast<LONG>(ps.margins.bottom * 1000);
  psd.rtMargin.left = static_cast<LONG>(ps.margins.left * 1000);
  psd.rtMargin.right = static_cast<LONG>(ps.margins.right * 1000);

  if (!PageSetupDlgW(&psd))
  {
    SPDLOG_DEBUG("Page Setup: cancelled");
    if (psd.hDevMode)  { GlobalFree(psd.hDevMode); }
    if (psd.hDevNames) { GlobalFree(psd.hDevNames); }
    return;
  }

  fview::SheetLayout& mps{_currentSettings.layout.page};
  // The stored margin is the printed margin: the dialog has already constrained these to
  // what the driver accepts, so nothing re-clamps them later where the user cannot see it
  // (the same rule Linux keeps).
  mps.margins.top = static_cast<float>(psd.rtMargin.top) / 1000;
  mps.margins.bottom = static_cast<float>(psd.rtMargin.bottom) / 1000;
  mps.margins.left = static_cast<float>(psd.rtMargin.left) / 1000;
  mps.margins.right = static_cast<float>(psd.rtMargin.right) / 1000;

  // Page size, orientation and tray live in the DEVMODE, not in the PAGESETUPDLG fields,
  // which is why they were lost before this: the dialog was handed no DEVMODE and the one
  // it returned was freed unread, so Landscape survived only as far as the summary pill.
  readPageAttributes(psd.hDevMode, mps, _currentSettings.printer);
  SPDLOG_INFO("Page Setup: {}", fview::summarizePageForLog(mps, _currentSettings.printer));

  // The DEVMODE itself becomes the session's. It carries the driver's own choices --
  // duplex, quality, its private tail -- as well as the three fields named above, and the
  // print dialog should open on all of it rather than on the part we can spell.
  _sessionDevMode.reset(psd.hDevMode);
  if (psd.hDevNames) { GlobalFree(psd.hDevNames); }

  if (!_settingsPath.empty())
  {
    saveSettings(_settingsPath);
  }
}

bool MainWindow::onPrintProgress(WPARAM wParam, LPARAM lParam)
{
  _jobProgress = fview::jobProgressText(fview::JobKind::Print, static_cast<uint64_t>(wParam),
                                        static_cast<uint64_t>(lParam));
  updateStatusBar();
  return true;
}

bool MainWindow::onPrintFinalizing(WPARAM /*wParam*/, LPARAM /*lParam*/)
{
  setStatusMessage(fview::m2w(fview::printFinishingMessage()));
  return true;
}

bool MainWindow::onPrintDone(WPARAM wParam, LPARAM /*lParam*/)
{
  if (!_printJob)
  {
    return true;
  }
  // The status line only, never a box, worded by fview so both
  // platforms say the same. A print that met read errors completed: each is an error line
  // on its page, and the message says how many.
  setStatusMessage(fview::m2w(fview::printDoneMessage(wParam != 0, _printJob->getPagesRendered(),
                                                      _printJob->getError(),
                                                      _printJob->readErrors())));
  _printJob.reset();
  finishedJob();
  return true;
}

void MainWindow::onFileExport(UINT /*commandId*/)
{
  if (_currentFilePath.empty() || _jobKind)
  {
    return;
  }

  // Query visible offset and selection range
  const auto renderInfo{_contentWindow.getScrollView().getRenderInfo()};
  const uint64_t visibleOffset{renderInfo.topOffset};

  const auto [selStart, selBytes]
    {
      _contentWindow.getSelectionByteRange()
    };

  const auto metadata{_contentWindow.getFileMetadata()};

  ExportParams params;
  if (!ExportDialog::show(_hwnd,
      _currentFilePath,
      metadata.fileSize,
      visibleOffset,
      selStart,
      selBytes,
      _contentWindow.getBookmarkCount(),
      params))
  {
    return;
  }

  if (params.outputPath.empty())
  {
    return;
  }

  // Build ExportConfig from current settings
  fview::ExportConfig config;
  config.inputPath = fview::w2m(_currentFilePath);
  config.outputPath = params.outputPath;
  config.inputType = "auto";
  config.formatterName = _currentFormatterName;
  config.notifier = &_jobNotifier;
  config.startOffset = params.startOffset;
  config.bytesToProcess = params.bytesToProcess;
  config.linesToProcess = params.linesToProcess;
  if (params.bookmarkedLines)
  {
    config.bookmarks = _contentWindow.getBookmarks();
  }

  const auto it{_currentSettings.formatting.find(_currentFormatterName)};
  if (it != _currentSettings.formatting.end())
  {
    config.options = it->second.options;
  }

  // Export what is on screen, wrapping included, as Linux does. Unlike the print path above, the
  // width is knowable here and is the view's: an exported file should match the
  // view it was taken from, the same principle SearchEngine follows by formatting
  // through the *current* options so hits match the display. The cost, accepted
  // deliberately, is that output depends on window width.
  if (_autowrapEnabled)
  {
    config.options[fview::optionNames::AUTOWRAP] = "true";
    config.options[fview::optionNames::AUTOWIDTH] =
      std::to_string(renderInfo.visibleColumns);
  }

  // The only record of the start: the status line says "Exporting..." and nothing else, and
  // ExportJob logs only how it ended.
  if (config.bookmarks)
  {
    SPDLOG_INFO("Export started: '{}' to '{}', bookmarked lines ({})", config.inputPath,
                config.outputPath, config.bookmarks->count());
  }
  else
  {
    SPDLOG_INFO("Export started: '{}' to '{}', from offset {}, {} bytes, {} lines (0 = no limit)",
                config.inputPath, config.outputPath, config.startOffset, config.bytesToProcess,
                config.linesToProcess);
  }
  _exportJob = std::make_unique<fview::ExportJob>(std::move(config));
  _exportJob->start();
  startedJob(fview::JobKind::Export);
}

bool MainWindow::onExportProgress(WPARAM wParam, LPARAM lParam)
{
  _jobProgress = fview::jobProgressText(fview::JobKind::Export, static_cast<uint64_t>(wParam),
                                        static_cast<uint64_t>(lParam));
  updateStatusBar();
  return true;
}

bool MainWindow::onExportDone(WPARAM wParam, LPARAM /*lParam*/)
{
  if (!_exportJob)
  {
    return true;
  }
  // The status line only, never a box, worded by fview. An
  // export that met read errors completed: each is an "ERROR: " line in the file.
  setStatusMessage(fview::m2w(fview::exportDoneMessage(wParam != 0, _exportJob->getLinesWritten(),
                                                       _exportJob->getError(),
                                                       _exportJob->readErrors())));
  _exportJob.reset();
  finishedJob();
  return true;
}

void MainWindow::onRefresh(UINT /*commandId*/)
{
  auto offset{_contentWindow.getScrollView().getRenderInfo().topOffset};
  if (!_currentFilePath.empty())
  {
    // A user action, and the only one that reads a failed range again.
    SPDLOG_INFO("Refresh: from offset {}", offset);
    auto renderInfo{_contentWindow.getScrollView().getRenderInfo()};
    _contentWindow.refreshData(offset, renderInfo.linesVisible);
  }
}

void MainWindow::onGotoOffset(UINT /*commandId*/)
{
  if (_currentFilePath.empty())
  {
    return;
  }

  auto metadata{_contentWindow.getFileMetadata()};
  auto initial{_contentWindow.getScrollView().getRenderInfo().topOffset};

  uint64_t offset{};
  if (showGotoDialog(_hwnd, _hInstance, metadata.fileSize, initial, offset))
  {
    SPDLOG_INFO("Go To: offset {}", offset);
    _contentWindow.gotoOffset(offset);
  }
}

//=============================================================================
// Help menu handlers
//=============================================================================

void MainWindow::onViewShowTitles(UINT /*commandId*/)
{
  // Persists on the spot, the same shape and reasoning as View > Show Gutter: a menu toggle
  // made permanent only by opening an unrelated dialog and accepting it is undiscoverable.
  _currentSettings.layout.display.showTitles = !_currentSettings.layout.display.showTitles;
  saveSettings(_settingsPath);
  applyTitles();
}

void MainWindow::onViewCaptureTitles(UINT /*commandId*/)
{
  std::string text{_contentWindow.getSelectionText()};
  if (text.empty())
  {
    SPDLOG_INFO("Titles: none captured, nothing is selected");
    setStatusMessage(L"Select the lines you want as titles first");
    return;
  }

  // Selecting a whole line means dragging down onto the next one, which takes that
  // line's terminator with it. Split as-is and the terminator becomes a final empty
  // title. Drop exactly ONE trailing break, not every empty line: a blank line inside
  // the selection is a blank title the user asked for, and spacing between titles is a
  // reasonable thing to want.
  if (!text.empty() && '\n' == text.back())
  {
    text.pop_back();
    if (!text.empty() && '\r' == text.back())
    {
      text.pop_back();
    }
  }

  std::vector<fview::Title> captured{};
  std::string::size_type start{0};
  while (start <= text.size())
  {
    const std::string::size_type breakAt{text.find('\n', start)};
    const std::string::size_type end{breakAt == std::string::npos ? text.size() : breakAt};
    // Trailing \r is dropped: the Windows selection joins its lines with CRLF, so every
    // line but the last would otherwise carry an invisible control character - on screen
    // and on paper.
    std::string line{text.substr(start, end - start)};
    if (!line.empty() && '\r' == line.back())
    {
      line.pop_back();
    }
    captured.push_back(fview::Title{std::move(line)});
    if (breakAt == std::string::npos)
    {
      break;
    }
    start = breakAt + 1;
  }

  _currentSettings.titles = std::move(captured);

  // Both renderings go on. Titles stored but shown nowhere would make the command look
  // broken; each can be switched off afterwards in its own place - the screen from this
  // menu, the page from the Print tab.
  _currentSettings.layout.display.showTitles = true;
  _currentSettings.layout.page.showTitles = true;
  saveSettings(_settingsPath);
  applyTitles();

  SPDLOG_INFO("Titles: {} captured", _currentSettings.titles.size());
  setStatusMessage(std::to_wstring(_currentSettings.titles.size()) + L" title(s) saved");
}

void MainWindow::onViewClearTitles(UINT /*commandId*/)
{
  // The titles go; the two show-flags stay. They are preferences — "show titles when I have
  // them" — and clearing data should not silently rewrite a preference, or the next capture
  // would behave differently depending on how the previous one ended.
  _currentSettings.titles.clear();
  saveSettings(_settingsPath);
  applyTitles();
  SPDLOG_INFO("Titles: cleared");
  setStatusMessage(L"Titles cleared");
}

void MainWindow::applyTitles()
{
  _contentWindow.setTitles(_currentSettings.titles, _currentSettings.layout.display.showTitles);
}

void MainWindow::onViewShowGutter(UINT /*commandId*/)
{
  // The checkmark is set when the View menu opens (MenuController, PopupState), not here:
  // the Display tab's checkbox can change this flag too, and a mark pushed only from here
  // would go stale the first time it did.
  _currentSettings.layout.display.showGutter = !_currentSettings.layout.display.showGutter;
  applySettings(_currentSettings);
  saveSettings(_settingsPath);
}

void MainWindow::onHelpAbout(UINT /*commandId*/)
{
  AboutData data{.version = _versionString, .settingsPath = _settingsPath,
                 .bookmarkPath = _bookmarkPath, .colorsPath = _colorsPath, .logfilePath = _logPath};
  DialogBoxParamW(_hInstance, MAKEINTRESOURCEW(IDD_ABOUT), _hwnd,
                  aboutDialogProc, reinterpret_cast<LPARAM>(&data));
}

INT_PTR CALLBACK MainWindow::aboutDialogProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
  switch (msg)
  {
  case WM_INITDIALOG:
  {
    auto* data{reinterpret_cast<AboutData*>(lParam)};

    HICON hIcon{static_cast<HICON>(LoadImageW(GetModuleHandleW(nullptr),
      MAKEINTRESOURCEW(IDI_APP_ICON), IMAGE_ICON, 48, 48, LR_DEFAULTCOLOR))};
    if (hIcon)
    {
      SendDlgItemMessageW(hwnd, IDC_ABOUT_ICON, STM_SETICON,
                          reinterpret_cast<WPARAM>(hIcon), 0);
    }

    SetDlgItemTextW(hwnd, IDC_ABOUT_VERSION, data->version.c_str());
    SetDlgItemTextW(hwnd, IDC_ABOUT_SETTINGS_PATH,  std::filesystem::weakly_canonical(data->settingsPath).wstring().c_str());
    SetDlgItemTextW(hwnd, IDC_ABOUT_BOOKMARKS_PATH, std::filesystem::weakly_canonical(data->bookmarkPath).wstring().c_str());
    SetDlgItemTextW(hwnd, IDC_ABOUT_COLORS_PATH,    std::filesystem::weakly_canonical(data->colorsPath).wstring().c_str());
    SetDlgItemTextW(hwnd, IDC_ABOUT_LOGFILE_PATH, std::filesystem::weakly_canonical(data->logfilePath).wstring().c_str());

    return TRUE;
  }
  case WM_COMMAND:
    if (LOWORD(wParam) == IDOK || LOWORD(wParam) == IDCANCEL)
    {
      EndDialog(hwnd, LOWORD(wParam));
      return TRUE;
    }
    break;
  }
  return FALSE;
}

// The folder, not the file: a complaint about an earlier session needs that session's log,
// and the folder shows every one still kept (fview::SESSION_LOG_RETENTION), with this
// session's selected.
void MainWindow::onHelpOpenLog(UINT /*commandId*/)
{
  if (_logPath.empty() || !std::filesystem::exists(_logPath))
  {
    MessageBoxW(_hwnd, L"No log file is available for this session.",
                L"Open Log Folder", MB_OK | MB_ICONINFORMATION);
  }
  else
  {
    const std::wstring arguments{L"/select,\"" + _logPath.wstring() + L"\""};
    ShellExecuteW(nullptr, L"open", L"explorer.exe", arguments.c_str(), nullptr, SW_SHOW);
  }
}

// Session only: a diagnostic switch, not a preference, so it is
// never saved and every start begins at the --log-level the process was given.
void MainWindow::onHelpDetailedLog(UINT /*commandId*/)
{
  fview::setDetailedLogging(!fview::isDetailedLogging());
  CheckMenuItem(GetMenu(_hwnd), ID_HELP_DETAILED_LOG,
                MF_BYCOMMAND | (fview::isDetailedLogging() ? MF_CHECKED : MF_UNCHECKED));
}

#ifndef NDEBUG
// Debug only: every --fault-at fault off (checked) or back on. Nothing already cached
// changes -- F5 is what reads the failed range again, which is what this is for.
void MainWindow::onHelpHealFaults(UINT)
{
  const bool healed{!fview::FaultInjectingChunkReader::isHealed()};
  fview::FaultInjectingChunkReader::setHealed(healed);
  CheckMenuItem(GetMenu(_hwnd), ID_HELP_HEAL_FAULTS,
                MF_BYCOMMAND | (healed ? MF_CHECKED : MF_UNCHECKED));
  SPDLOG_WARN("Read faults {}", healed ? "healed: reads succeed until unhealed" : "back on");
}
#endif

//=============================================================================
// Edit menu handlers
//=============================================================================

void MainWindow::onEditCopy(UINT /*commandId*/)
{
  _contentWindow.copyToClipboard();
}

void MainWindow::onEditSelectAll(UINT /*commandId*/)
{
  _contentWindow.selectAll();
}

void MainWindow::onFindOpen(UINT /*commandId*/)
{
  if (!_findBar.isVisible())
  {
    _findBar.show();
    layoutChildren();
  }
  _findBar.focusEdit();
}

void MainWindow::onFindClose(UINT /*commandId*/)
{
  if (_findBar.isVisible())
  {
    _findBar.hide();
    _contentWindow.searchCancel();
    _findBar.setRunning(false);
    layoutChildren();
  }
  SetFocus(_hwnd);
}

// While a search runs, the bar has only Stop enabled; F3, Enter and the mnemonics reach these
// handlers anyway, so they check too. Focus leaves the bar, whose controls are now disabled.
void MainWindow::onSearchStarted()
{
  _findBar.setRunning(_contentWindow.isSearchRunning());
  setStatusMessage(fview::m2w(fview::searchingMessage()));
  SetFocus(_hwnd);
}

void MainWindow::onFindNext(UINT /*commandId*/)
{
  if (_contentWindow.isSearchRunning())
  {
    return;
  }
  if (const std::wstring query{_findBar.isVisible() ? _findBar.getQuery() : L""}; !query.empty())
  {
    _contentWindow.searchFindNext(query, _findBar.isCaseSensitive());
    onSearchStarted();
  }
}

void MainWindow::onFindPrev(UINT /*commandId*/)
{
  if (_contentWindow.isSearchRunning())
  {
    return;
  }
  if (const std::wstring query{_findBar.isVisible() ? _findBar.getQuery() : L""}; !query.empty())
  {
    _contentWindow.searchFindPrev(query, _findBar.isCaseSensitive());
    onSearchStarted();
  }
}

void MainWindow::onFindBookmarkAll(UINT /*commandId*/)
{
  if (_contentWindow.isSearchRunning())
  {
    return;
  }
  if (const std::wstring query{_findBar.isVisible() ? _findBar.getQuery() : L""}; !query.empty())
  {
    _contentWindow.searchBookmarkAll(query, _findBar.isCaseSensitive());
    onSearchStarted();
  }
  SetActiveWindow(_hwnd);
  SetFocus(_hwnd);
}

// The bar's Stop, Alt+S, and the first Escape while a search runs: the search ends, the query
// and the bar stay, and the message part says so.
void MainWindow::onFindStop(UINT /*commandId*/)
{
  if (!_contentWindow.isSearchRunning())
  {
    return;
  }
  SPDLOG_INFO("Find: stopped");
  _contentWindow.searchStop();
  _findBar.setRunning(false);
  setStatusMessage(_contentWindow.getSearchStatus());
  _findBar.focusEdit();
}

//=============================================================================
// Short command handlers (one-liners not worthy of their own section)
//=============================================================================

void MainWindow::onFileExit(UINT /*commandId*/)        { PostMessage(_hwnd, WM_CLOSE, 0, 0); }
// A user action that changes every line on screen, so it gets an info line; the width
// changes a resize brings are debug (applyAutowrapState()).
void MainWindow::onViewWrap(UINT /*commandId*/)
{
  SPDLOG_INFO("Wrap: {}", _autowrapEnabled ? "off" : "on");
  autowrapOption(!_autowrapEnabled);
}
void MainWindow::onBookmarkToggle(UINT /*commandId*/)  { _contentWindow.bookmarkToggle(); }
void MainWindow::onBookmarkNext(UINT /*commandId*/)    { _contentWindow.bookmarkNext(); }
void MainWindow::onErrorNext(UINT /*commandId*/)       { _contentWindow.errorNext(); }
void MainWindow::onErrorPrev(UINT /*commandId*/)       { _contentWindow.errorPrev(); }
void MainWindow::onBookmarkPrev(UINT /*commandId*/)    { _contentWindow.bookmarkPrev(); }
void MainWindow::onBookmarkClear(UINT /*commandId*/)   { _contentWindow.bookmarkClear(); }
void MainWindow::onBookmarkSave(UINT /*commandId*/)    { _contentWindow.bookmarkToggleSave(); }
