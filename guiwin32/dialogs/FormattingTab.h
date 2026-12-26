#pragma once

#include <windows.h>
#include <commctrl.h>
#include <map>
#include <memory>
#include <string>
#include <vector>
#include "Settings.h"

namespace fview
{
class Formatter;
}

class FormattingTab
{
public:
  FormattingTab();
  ~FormattingTab() = default;

  FormattingTab(const FormattingTab&) = delete;
  FormattingTab& operator=(const FormattingTab&) = delete;

  /// @brief Create the tab window
  /// @param hParent Parent window handle
  /// @param settings Settings to load from
  void create(HWND hParent, const fview::Settings& settings);

  /// @brief Apply changes to settings
  /// @param settings Settings to update
  void applySettings(fview::Settings& settings);

  /// @brief Get window handle
  HWND getHwnd() const { return _hWnd; }

private:
  static INT_PTR CALLBACK dlgProc(HWND hDlg, UINT message, WPARAM wParam, LPARAM lParam);
  INT_PTR handleMessage(UINT message, WPARAM wParam, LPARAM lParam);

  void initializeControls(const fview::Settings& settings);
  void populateFormatterCombo();
  void loadFormatterOptions(const std::string& formatterType);
  void saveCurrentFormatterOptions();
  void populateListView();
  void onFormatterChanged();

  /// @brief Format option name for display
  /// @param optionKey Full option key like "wrap:bool"
  /// @return Formatted name like "Wrap"
  static std::wstring formatOptionName(const std::string& optionKey);

  /// @brief Format value for display based on type
  /// @param value Raw value string
  /// @param type Type suffix ("bool", "int", "str")
  /// @return Formatted value for display
  static std::wstring formatValueForDisplay(const std::string& value, std::string_view type);

  /// @brief Start editing a subitem
  void startEditingSubItem(int row, int col);

  /// @brief Finish editing and commit changes
  void finishEditing();

  /// @brief Cancel editing without saving
  void cancelEditing();

  /// @brief Create and subclasses the list view item edit control
  /// @param rect Rectangle for the edit control
  /// @param text Initial text
  /// @return Handle to the created edit control
  HWND createEditControl(const RECT& rect, const std::wstring& text);

  /// @brief Destroy the edit control and remove subclassing
  /// @param edit Handle to the edit control created by createEditControl
  void destroyEditControl(HWND edit);

  /// @brief Edit control subclass procedure
  static LRESULT CALLBACK editSubclassProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR subclassId, DWORD_PTR refData);

  HWND _hWnd{nullptr};
  HWND _hFormatterCombo{nullptr};
  HWND _hOptionsListView{nullptr};
  HWND _hEditControl{nullptr};

  // Edit state
  int _editRow{-1};
  int _editCol{-1};
  WNDPROC _originalEditProc{nullptr};

  // Double-click detection
  DWORD _lastClickTime{0};
  int _lastClickItem{-1};
  int _lastClickSubItem{-1};

  // Current state
  std::string _currentFormatter{"text"};
  std::map<std::string, fview::FormattingSettings> _formattingMap{};
  std::vector<std::pair<std::string, std::string>> _currentOptions{};  // [(key, value), ...]
};
