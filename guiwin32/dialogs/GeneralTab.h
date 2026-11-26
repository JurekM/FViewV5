// GeneralTab.h
#pragma once
#include <windows.h>
#include <commctrl.h>
#include "Settings.h"

/// @brief General settings tab — viewer defaults (default formatter, autowrap)
class GeneralTab
{
public:
  GeneralTab() = default;
  ~GeneralTab() = default;
  GeneralTab(const GeneralTab&) = delete;
  GeneralTab& operator=(const GeneralTab&) = delete;

  void create(HWND hParent, const fview::Settings& settings);
  void applySettings(fview::Settings& settings) const;
  [[nodiscard]] HWND getHwnd() const { return _hwnd; }

private:
  static INT_PTR CALLBACK dlgProc(HWND hDlg, UINT msg, WPARAM wp, LPARAM lp);
  INT_PTR handleMessage(UINT msg, WPARAM wp, LPARAM lp);
  void initControls(const fview::Settings& settings);

  HWND _hwnd{nullptr};
  HWND _hFormatterCombo{nullptr};
};
