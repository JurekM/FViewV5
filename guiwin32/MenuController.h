#pragma once

#include <windows.h>
#include <string>
#include <vector>

#include "RecentFiles.h"  // fview::addRecentFile, fview::MAX_SAVED_RECENT_FILES

/// @brief Owns main-menu manipulation: format checkmarks, the MRU section of the File
/// menu, view-option checkmarks, and per-popup enable/disable states.
/// @details Extracted from MainWindow. Command *dispatch* stays in MainWindow
/// (its WM_COMMAND table); this class only reads and writes menu state. MRU list
/// manipulation (promote/trim/prune) lives here too; persisting the list to the settings
/// file remains the caller's job since MainWindow owns Settings.
class MenuController
{
public:
  /// @brief Formatter metadata for menu building
  struct FormatterInfo
  {
    std::string id{};              // "text", "hex"
    std::wstring displayName{};    // L"Text", L"Hex Dump"
    wchar_t acceleratorKey{0};      // L'T', L'H'
    int commandId{0};               // ID_FORMAT_TEXT, ID_FORMAT_HEX
  };

  /// @brief Snapshot of the state that drives popup enable/disable decisions
  struct PopupState
  {
    bool fileOpen{false};
    bool jobRunning{false};       ///< a print or an export: one at a time, of either kind
    std::wstring stopText{};      ///< File > Stop's text: "Stop Print" while one runs
    bool bookmarkPersistenceEnabled{false};
    bool showTitles{false};      ///< governs the SCREEN; the Print tab owns the page
    bool showGutter{false};
    bool haveTitles{false};      ///< Clear Titles is pointless with nothing to clear
    bool haveErrorLines{false};  ///< Next/Previous Error: an error line is in the cache
  };

  /// @brief Bind to the main window and take ownership of the formatter registry
  void initialize(HWND hwndMain, std::vector<FormatterInfo> registry);

  [[nodiscard]] const std::vector<FormatterInfo>& getFormatterRegistry() const
  {
    return _formatterRegistry;
  }

  /// @brief Find the registry entry for a Format menu command
  /// @return nullptr if the command ID is not a known formatter
  [[nodiscard]] const FormatterInfo* findFormatterByCommand(UINT commandId) const;

  /// @brief Update Format menu checkmarks (radio-style, one active formatter)
  void updateFormatMenuCheckmarks(const std::string& activeFormatterName);

  /// @brief Set the View→Wrap checkmark
  void setWrapChecked(bool checked);


  /// @brief Rebuild the MRU section of the File menu from the given list
  void buildMruMenu(const std::vector<std::string>& recentFiles);

  /// @brief Add or promote a UTF-8 path at the front of the list, trimmed to
  /// MAX_SAVED_MRU_FILES. Caller persists the list and rebuilds the menu.
  /// @details Kept under this name so Win32 call sites are unchanged; the policy
  /// itself is fview::addRecentFile (common/RecentFiles.h), shared with the Qt GUI.
  static void addRecentFile(std::vector<std::string>& recentFiles, const std::string& utf8Path);

  /// @brief Enable/disable items in the File / Edit / Bookmarks popups before display
  void onInitMenuPopup(HMENU hMenu, const PopupState& state,
                       const std::vector<std::string>& recentFiles);

  // We save 20 files but only the 9 latest are shown in the MRU menu.
  // As non-existent files are removed from MRU list, saved files scroll into the menu.
  // One definition, in common/, now that the Qt GUI stores the same list.
  static constexpr UINT MAX_SAVED_MRU_FILES{fview::MAX_SAVED_RECENT_FILES};

private:
  /// @brief Build the numbered display label for one MRU entry
  static std::wstring buildMruDisplayName(int index, const std::string& utf8Path);

  HWND _hwndMain{nullptr};
  std::vector<FormatterInfo> _formatterRegistry{};
};
