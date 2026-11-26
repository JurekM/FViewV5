// GeneralTab.cpp
#include "GeneralTab.h"
#include "resource.h"
#include "Helpers.h"
#include <spdlog/spdlog.h>

void GeneralTab::create(HWND hParent, const fview::Settings& settings)
{
  _hwnd = CreateDialogParam(GetModuleHandle(nullptr),
                            MAKEINTRESOURCE(IDD_TAB_GENERAL),
                            hParent, dlgProc,
                            reinterpret_cast<LPARAM>(this));
  initControls(settings);
}

void GeneralTab::initControls(const fview::Settings& settings)
{
  _hFormatterCombo = GetDlgItem(_hwnd, IDC_TGEN_DEFAULT_FORMATTER);

  // Populate formatter combo
  SendMessageW(_hFormatterCombo, CB_ADDSTRING, 0,
               reinterpret_cast<LPARAM>(L"Text"));
  SendMessageW(_hFormatterCombo, CB_ADDSTRING, 0,
               reinterpret_cast<LPARAM>(L"Hex Dump"));
  SendMessageW(_hFormatterCombo, CB_ADDSTRING, 0,
               reinterpret_cast<LPARAM>(L"Strings"));

  const int fmtIndex{settings.defaultFormatter == "hex" ? 1
                     : settings.defaultFormatter == "strings" ? 2 : 0};
  SendMessageW(_hFormatterCombo, CB_SETCURSEL,
               static_cast<WPARAM>(fmtIndex), 0);

  // Autowrap checkbox
  CheckDlgButton(_hwnd, IDC_TGEN_AUTOWRAP,
                 settings.autowrap ? BST_CHECKED : BST_UNCHECKED);

}

void GeneralTab::applySettings(fview::Settings& settings) const
{
  // Default formatter
  const LRESULT sel{SendMessageW(_hFormatterCombo, CB_GETCURSEL, 0, 0)};
  if (sel == 1)      { settings.defaultFormatter = "hex"; }
  else if (sel == 2) { settings.defaultFormatter = "strings"; }
  else               { settings.defaultFormatter = "text"; }

  // Autowrap
  settings.autowrap =
    IsDlgButtonChecked(_hwnd, IDC_TGEN_AUTOWRAP) == BST_CHECKED;
}

INT_PTR CALLBACK GeneralTab::dlgProc(HWND hDlg, UINT msg, WPARAM wp, LPARAM lp)
{
  if (msg == WM_INITDIALOG)
  {
    SetWindowLongPtr(hDlg, DWLP_USER, lp);
    return TRUE;
  }

  auto* tab{reinterpret_cast<GeneralTab*>(
    GetWindowLongPtr(hDlg, DWLP_USER))};
  if (!tab) { return FALSE; }
  return tab->handleMessage(msg, wp, lp);
}

INT_PTR GeneralTab::handleMessage(UINT msg, WPARAM wp, LPARAM lp)
{
  (void)msg;
  (void)wp;
  (void)lp;
  return FALSE;
}
