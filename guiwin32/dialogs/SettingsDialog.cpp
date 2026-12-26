// SettingsDialog.cpp
#include "SettingsDialog.h"
#include "DisplayTab.h"
#include "PrintTab.h"
#include "FormattingTab.h"
#include "GeneralTab.h"
#include "ColorSchemes.h"
#include "resource.h"
#include <commctrl.h>
#include <spdlog/spdlog.h>
#include <utility>

SettingsDialog::SettingsDialog(fview::Settings& settings, PageSetupHandler pageSetup,
                               SchemeHost schemes)
  : _settings{settings}, _workingCopy{settings}, _pageSetup{std::move(pageSetup)},
    _schemes{std::move(schemes)}
{}

bool SettingsDialog::show(HWND parent, fview::Settings& settings, PageSetupHandler pageSetup,
                          SchemeHost schemes)
{
  SettingsDialog dialog{settings, std::move(pageSetup), std::move(schemes)};
  const INT_PTR result{DialogBoxParam(
    GetModuleHandle(nullptr),
    MAKEINTRESOURCE(IDD_SETTINGS),
    parent, dialogProc,
    reinterpret_cast<LPARAM>(&dialog))};
  return result == IDOK;
}

INT_PTR CALLBACK SettingsDialog::dialogProc(HWND hwnd, UINT msg,
                                              WPARAM wp, LPARAM lp)
{
  SettingsDialog* dlg{nullptr};
  if (msg == WM_INITDIALOG)
  {
    dlg = reinterpret_cast<SettingsDialog*>(lp);
    SetWindowLongPtr(hwnd, DWLP_USER, lp);
    dlg->onInitDialog(hwnd);
    return TRUE;
  }

  dlg = reinterpret_cast<SettingsDialog*>(
    GetWindowLongPtr(hwnd, DWLP_USER));
  if (!dlg) { return FALSE; }

  switch (msg)
  {
  case WM_COMMAND: dlg->onCommand(wp, lp); return TRUE;
  case WM_NOTIFY:  dlg->onNotify(reinterpret_cast<NMHDR*>(lp)); return TRUE;
  case WM_CLOSE:   dlg->onCancel(); return TRUE;
  }
  return FALSE;
}

void SettingsDialog::onInitDialog(HWND hwnd)
{
  _hwnd = hwnd;

  // Center on parent
  if (HWND parent{GetParent(hwnd)})
  {
    RECT parentRect, dialogRect;
    GetWindowRect(parent, &parentRect);
    GetWindowRect(hwnd, &dialogRect);
    const int width{dialogRect.right - dialogRect.left};
    const int height{dialogRect.bottom - dialogRect.top};
    SetWindowPos(hwnd, nullptr,
                 parentRect.left + (parentRect.right - parentRect.left - width) / 2,
                 parentRect.top  + (parentRect.bottom - parentRect.top  - height) / 2,
                 0, 0, SWP_NOSIZE | SWP_NOZORDER);
  }

  initTabs();
}

void SettingsDialog::initTabs()
{
  _tabControl = GetDlgItem(_hwnd, IDC_TAB_CONTROL);

  TCITEM tci{};
  tci.mask = TCIF_TEXT;

  tci.pszText = const_cast<LPWSTR>(L"Display");
  TabCtrl_InsertItem(_tabControl, 0, &tci);

  tci.pszText = const_cast<LPWSTR>(L"Print");
  TabCtrl_InsertItem(_tabControl, 1, &tci);

  tci.pszText = const_cast<LPWSTR>(L"Formatting");
  TabCtrl_InsertItem(_tabControl, 2, &tci);

  tci.pszText = const_cast<LPWSTR>(L"General");
  TabCtrl_InsertItem(_tabControl, 3, &tci);

  // Create tab page windows
  _displayTab = std::make_unique<DisplayTab>();
  _displayTab->create(_hwnd, _workingCopy, fview::availableSchemes(_schemes.folder));

  _printTab = std::make_unique<PrintTab>();
  _printTab->create(_hwnd, _workingCopy);
  _printTab->setPageSetupCallback([this]()
  {
    if (!_pageSetup)
    {
      return;
    }
    // MainWindow runs the dialog and persists what comes back on the spot -- Page Setup is
    // a save point of its own, so the choice survives even if this dialog is cancelled.
    // Adopting the result into the tab is what keeps OK from writing the old values back.
    const PageResult result{_pageSetup(_hwnd)};
    _printTab->adoptPageSettings(result.page, result.printer);
  });

  // Load is on the Display tab, but a scheme is display and print together, so the dialog
  // takes it and gives each tab its half. A scheme that will not load changes nothing.
  _displayTab->setLoadSchemeCallback([this](const fview::SchemeChoice& choice)
  {
    const fview::ColorsRead read{fview::readScheme(choice)};
    if (read.outcome != fview::ColorsRead::Outcome::Loaded)
    {
      if (_schemes.report)
      {
        _schemes.report(fview::schemeNotLoadedText(choice, read));
      }
      return;
    }
    _displayTab->adoptColors(read.colors.display.body);
    _printTab->adoptColors(read.colors.page);
  });

  _formattingTab = std::make_unique<FormattingTab>();
  _formattingTab->create(_hwnd, _workingCopy);

  _generalTab = std::make_unique<GeneralTab>();
  _generalTab->create(_hwnd, _workingCopy);

  switchTab(0);  // Start on Display tab
}

void SettingsDialog::switchTab(int index)
{
  // Hide all pages
  auto hideIfValid{[](HWND window) { if (window) { ShowWindow(window, SW_HIDE); } }};
  hideIfValid(_displayTab    ? _displayTab->getHwnd()    : nullptr);
  hideIfValid(_printTab      ? _printTab->getHwnd()      : nullptr);
  hideIfValid(_formattingTab ? _formattingTab->getHwnd() : nullptr);
  hideIfValid(_generalTab    ? _generalTab->getHwnd()    : nullptr);

  HWND pageToShow{nullptr};
  switch (index)
  {
  case 0: pageToShow = _displayTab    ? _displayTab->getHwnd()    : nullptr; break;
  case 1: pageToShow = _printTab      ? _printTab->getHwnd()      : nullptr; break;
  case 2: pageToShow = _formattingTab ? _formattingTab->getHwnd() : nullptr; break;
  case 3: pageToShow = _generalTab    ? _generalTab->getHwnd()    : nullptr; break;
  default: break;
  }

  if (!pageToShow) { return; }

  TabCtrl_SetCurSel(_tabControl, index);
  RECT rect;
  GetClientRect(_tabControl, &rect);
  TabCtrl_AdjustRect(_tabControl, FALSE, &rect);
  MapWindowPoints(_tabControl, _hwnd, reinterpret_cast<POINT*>(&rect), 2);
  SetWindowPos(pageToShow, nullptr, rect.left, rect.top,
               rect.right - rect.left, rect.bottom - rect.top, SWP_NOZORDER);
  ShowWindow(pageToShow, SW_SHOW);
}

void SettingsDialog::onCommand(WPARAM wp, LPARAM lp)
{
  (void)lp;
  switch (LOWORD(wp))
  {
  case IDOK:     onOK();     break;
  case IDCANCEL: onCancel(); break;
  }
}

void SettingsDialog::onNotify(NMHDR* nmhdr)
{
  if (nmhdr->idFrom == IDC_TAB_CONTROL &&
      nmhdr->code   == TCN_SELCHANGE)
  {
    switchTab(TabCtrl_GetCurSel(_tabControl));
  }
}

void SettingsDialog::applyControlsToSettings()
{
  if (_displayTab)    { _displayTab->applySettings(_workingCopy); }
  if (_printTab)      { _printTab->applySettings(_workingCopy); }
  if (_formattingTab) { _formattingTab->applySettings(_workingCopy); }
  if (_generalTab)    { _generalTab->applySettings(_workingCopy); }
}

void SettingsDialog::onOK()
{
  applyControlsToSettings();
  _settings = _workingCopy;
  EndDialog(_hwnd, IDOK);
  SPDLOG_DEBUG("SettingsDialog: OK");
}

void SettingsDialog::onCancel()
{
  EndDialog(_hwnd, IDCANCEL);
  SPDLOG_DEBUG("SettingsDialog: Cancel");
}
