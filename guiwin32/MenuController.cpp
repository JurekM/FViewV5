#include "MenuController.h"
#include "Helpers.h"
#include "resource.h"
#include <algorithm>
#include <spdlog/spdlog.h>

void MenuController::initialize(HWND hwndMain, std::vector<FormatterInfo> registry)
{
  _hwndMain = hwndMain;
  _formatterRegistry = std::move(registry);
}

const MenuController::FormatterInfo* MenuController::findFormatterByCommand(UINT commandId) const
{
  for (const auto& formatter : _formatterRegistry)
  {
    if (static_cast<UINT>(formatter.commandId) == commandId)
    {
      return &formatter;
    }
  }
  return nullptr;
}

// Update Format menu checkmarks
void MenuController::updateFormatMenuCheckmarks(const std::string& activeFormatterName)
{
  HMENU hMenu{GetMenu(_hwndMain)};
  if (!hMenu)
  {
    return;
  }

  for (const auto& formatter : _formatterRegistry)
  {
    UINT flags{MF_BYCOMMAND};
    // NOLINTNEXTLINE(hicpp-signed-bitwise): the API declares its flags as signed constants
    flags |= (formatter.id == activeFormatterName) ? MF_CHECKED : MF_UNCHECKED;
    CheckMenuItem(hMenu, formatter.commandId, flags);
  }
}

void MenuController::setWrapChecked(bool checked)
{
  if (HMENU hMenu{GetMenu(_hwndMain)})
  {
    CheckMenuItem(hMenu, ID_VIEW_WRAP, checked ? MF_CHECKED : MF_UNCHECKED);
  }
}

// Build the numbered display label for one MRU entry.
// Format: "&1  path", "&2  path", ..., "&9  path", "1&0  path"
// Paths longer than 60 characters are replaced with "…\parent\filename".
std::wstring MenuController::buildMruDisplayName(int index, const std::string& utf8Path)
{
  std::wstring path{fview::m2w(utf8Path)};

  std::wstring prefix;
  if (index < 9)
  {
    prefix = L"&" + std::to_wstring(index + 1) + L"  ";
  }
  else
  {
    prefix = L"1&0  ";
  }

  constexpr size_t MAX_DISPLAY_LENGTH{60};
  if (MAX_DISPLAY_LENGTH < path.size())
  {
    const size_t lastSep{path.find_last_of(L"\\/")};
    if (lastSep != std::wstring::npos)
    {
      const size_t prevSep{path.find_last_of(L"\\/ ", lastSep - 1)};
      if (prevSep != std::wstring::npos)
      {
        path = L"…" + path.substr(prevSep);  // ...\parent\filename
      }
    }
  }

  return prefix + path;
}

// Rebuild the MRU section of the File menu
void MenuController::buildMruMenu(const std::vector<std::string>& recentFiles)
{
  HMENU hMenuBar{GetMenu(_hwndMain)};
  HMENU hFile{hMenuBar ? GetSubMenu(hMenuBar, 0) : nullptr};

  if (hFile)
  {
    const int count{GetMenuItemCount(hFile)};
    int mruPosition{-1};

    // Remove all MRU items from the menu starting at the end to keep indexes valid
    // Note the lowest found MRU index. There must always be at least one MRU item:
    // if there are no files we have a single disabled item with ID_MRU_BASE.
    for (int position{count-1}; 0 <= position; --position)
    {
      const UINT id{GetMenuItemID(hFile, position)};
      if (ID_MRU_BASE <= id && id < ID_MRU_LIMIT)
      {
        mruPosition = position;
        DeleteMenu(hFile, position, MF_BYPOSITION);
      }
    }

    // mruPosition may only be -1 if someone redesigned the menu and removed the MRU placeholder.
    // This is a bug, but we want to stay sane so we check for it.
    if (0 <= mruPosition)
    {
      if (recentFiles.empty())
      {
        InsertMenuW(hFile, mruPosition, MF_BYPOSITION | MF_STRING | MF_GRAYED,
                    ID_MRU_BASE, L"(No recent files)");
      }
      else
      {
        const int limit{(std::min)(static_cast<int>(recentFiles.size()), ID_MRU_LIMIT - ID_MRU_BASE)};
        for (int index{0}; index < limit; ++index)
        {
          const std::wstring label{buildMruDisplayName(index, recentFiles[index])};
          InsertMenuW(hFile, mruPosition + index, MF_BYPOSITION | MF_STRING,
                      static_cast<UINT_PTR>(ID_MRU_BASE + index), label.c_str());
        }
      }
    }
  }
}

// Add or promote a path at the front of the recent-files list.
// The policy — dedupe, promote, cap — moved to common/RecentFiles.h when the Qt
// GUI became its second consumer. This forwarder keeps the Win32 call sites and
// this class's stated responsibility unchanged.
void MenuController::addRecentFile(std::vector<std::string>& recentFiles,
                                   const std::string& utf8Path)
{
  fview::addRecentFile(recentFiles, utf8Path);
}

// Enable/disable menu items before a popup is displayed
void MenuController::onInitMenuPopup(HMENU hMenu, const PopupState& state,
                                     const std::vector<std::string>& recentFiles)
{
  HMENU hMenuBar{GetMenu(_hwndMain)};
  if (!hMenuBar)
  {
    return;
  }

  const bool fileOpen{state.fileOpen};
  const UINT enabledState{static_cast<UINT>(fileOpen ? MF_BYCOMMAND | MF_ENABLED : MF_BYCOMMAND | MF_GRAYED)};

  if (hMenu == GetSubMenu(hMenuBar, 0))  // File menu
  {
    buildMruMenu(recentFiles);
    EnableMenuItem(hMenu, ID_FILE_CLOSE, enabledState);

    // One background job at a time, of either kind:
    // Print and Export are disabled while one runs, never hidden; Stop the reverse, and
    // named for the job it stops.
    const bool canStartJob{fileOpen && !state.jobRunning};
    const UINT jobState{static_cast<UINT>(canStartJob ? MF_BYCOMMAND | MF_ENABLED
                                                      : MF_BYCOMMAND | MF_GRAYED)};
    EnableMenuItem(hMenu, ID_FILE_PRINT, jobState);
    EnableMenuItem(hMenu, ID_FILE_EXPORT, jobState);
    ModifyMenuW(hMenu, ID_FILE_STOP,
                MF_BYCOMMAND | MF_STRING | (state.jobRunning ? MF_ENABLED : MF_GRAYED),
                ID_FILE_STOP, state.stopText.c_str());

    // Page Setup: always enabled (no file required — follows Notepad/Word convention)
    EnableMenuItem(hMenu, ID_FILE_PAGE_SETUP, MF_BYCOMMAND | MF_ENABLED);
  }
  else if (hMenu == GetSubMenu(hMenuBar, 1))  // Edit menu
  {
    EnableMenuItem(hMenu, ID_EDIT_COPY, enabledState);
    EnableMenuItem(hMenu, ID_EDIT_SELECT_ALL, enabledState);
    EnableMenuItem(hMenu, ID_EDIT_FIND, enabledState);
    EnableMenuItem(hMenu, ID_EDIT_FIND_NEXT, enabledState);
    EnableMenuItem(hMenu, ID_EDIT_FIND_PREV, enabledState);
    const UINT errorState{static_cast<UINT>(fileOpen && state.haveErrorLines ? MF_BYCOMMAND | MF_ENABLED
                                                                              : MF_BYCOMMAND | MF_GRAYED)};
    EnableMenuItem(hMenu, ID_EDIT_ERROR_NEXT, errorState);
    EnableMenuItem(hMenu, ID_EDIT_ERROR_PREV, errorState);
  }
  else if (hMenu == GetSubMenu(hMenuBar, 2))  // View menu
  {
    // Capture needs a file to select from; Show Titles is a preference that survives
    // having none, so it stays live. Clear is greyed with nothing to clear.
    EnableMenuItem(hMenu, ID_VIEW_CAPTURE_TITLES, enabledState);
    EnableMenuItem(hMenu, ID_VIEW_CLEAR_TITLES,
                   MF_BYCOMMAND | (state.haveTitles ? MF_ENABLED : MF_GRAYED));
    CheckMenuItem(hMenu, ID_VIEW_SHOW_TITLES,
                  MF_BYCOMMAND | (state.showTitles ? MF_CHECKED : MF_UNCHECKED));
    CheckMenuItem(hMenu, ID_VIEW_SHOW_GUTTER,
                  MF_BYCOMMAND | (state.showGutter ? MF_CHECKED : MF_UNCHECKED));
  }
  else if (hMenu == GetSubMenu(hMenuBar, 4))  // Bookmarks menu
  {
    EnableMenuItem(hMenu, ID_BOOKMARK_TOGGLE, enabledState);
    EnableMenuItem(hMenu, ID_BOOKMARK_NEXT,   enabledState);
    EnableMenuItem(hMenu, ID_BOOKMARK_PREV,   enabledState);
    EnableMenuItem(hMenu, ID_BOOKMARK_CLEAR,  enabledState);
    EnableMenuItem(hMenu, ID_BOOKMARK_SAVE,   enabledState);
    if (fileOpen)
    {
      CheckMenuItem(hMenu, ID_BOOKMARK_SAVE,
                    MF_BYCOMMAND | (state.bookmarkPersistenceEnabled
                                    ? MF_CHECKED : MF_UNCHECKED));
    }
  }
}
