// FindBar.cpp
// Implementation of the docked find bar child dialog.

#include "FindBar.h"
#include "resource.h"
#include "Helpers.h"

#include <commctrl.h>
#include <spdlog/spdlog.h>

namespace
{

/// @brief Attach a hover tooltip to one control of the bar.
/// @details cbSize is TTTOOLINFOW_V2_SIZE, not sizeof(TOOLINFOW): the app has no
///          common-controls v6 manifest, so it runs on comctl32 v5, which rejects the
///          larger struct newer SDKs declare -- and fails TTM_ADDTOOL silently.
void addTooltip(HWND tooltip, HWND dialog, int controlId, const wchar_t* text)
{
  TOOLINFOW info{};
  info.cbSize   = TTTOOLINFOW_V2_SIZE;
  info.uFlags   = TTF_IDISHWND | TTF_SUBCLASS;
  info.hwnd     = dialog;
  info.uId      = reinterpret_cast<UINT_PTR>(GetDlgItem(dialog, controlId));
  info.lpszText = const_cast<wchar_t*>(text);
  SendMessageW(tooltip, TTM_ADDTOOLW, 0, reinterpret_cast<LPARAM>(&info));
}

/// @brief The bar's tooltips: they are the only place the UI says F3, Shift+F3 and
///        Escape work here. Same wording as the Qt bar.
void createTooltips(HWND dialog)
{
  HWND tooltip{CreateWindowExW(0, TOOLTIPS_CLASSW, nullptr, WS_POPUP | TTS_ALWAYSTIP,
                               CW_USEDEFAULT, CW_USEDEFAULT, CW_USEDEFAULT, CW_USEDEFAULT,
                               dialog, nullptr, GetModuleHandleW(nullptr), nullptr)};
  if (tooltip == nullptr)
  {
    return;  // tooltips are a convenience; the bar works without them
  }
  addTooltip(tooltip, dialog, IDC_FIND_PREV,     L"Find previous (Shift+F3)");
  addTooltip(tooltip, dialog, IDC_FIND_NEXT,     L"Find next (F3 or Enter)");
  addTooltip(tooltip, dialog, IDC_FIND_MARK_ALL, L"Bookmark every matching line");
  addTooltip(tooltip, dialog, IDC_FIND_STOP,     L"Stop the search (Esc)");
  addTooltip(tooltip, dialog, IDC_FIND_CLOSE,    L"Close (Esc)");
}

}  // namespace

// ---------------------------------------------------------------------------
// FindBar public interface
// ---------------------------------------------------------------------------

FindBar::~FindBar()
{
  if (_hwnd != nullptr)
  {
    DestroyWindow(_hwnd);
    _hwnd = nullptr;
  }
}

bool FindBar::create(HINSTANCE hInstance, HWND hwndParent)
{
  _hwnd = CreateDialogParam(hInstance,
                             MAKEINTRESOURCE(IDD_FIND_BAR),
                             hwndParent,
                             dialogProc,
                             reinterpret_cast<LPARAM>(this));
  return _hwnd != nullptr;
}

int FindBar::preferredHeight() const
{
  // IDD_FIND_BAR's height in FindBar.rc -- keep the two in step.
  constexpr int TEMPLATE_HEIGHT_DU{18};
  if (_hwnd == nullptr)
  {
    return 0;
  }
  RECT rect{.left = 0, .top = 0, .right = 0, .bottom = TEMPLATE_HEIGHT_DU};
  MapDialogRect(_hwnd, &rect);
  return rect.bottom;
}

bool FindBar::isVisible() const
{
  return _hwnd != nullptr && IsWindowVisible(_hwnd);
}

void FindBar::show()
{
  if (_hwnd != nullptr)
  {
    ShowWindow(_hwnd, SW_SHOW);
  }
}

void FindBar::hide()
{
  if (_hwnd != nullptr)
  {
    ShowWindow(_hwnd, SW_HIDE);
  }
}

void FindBar::focusEdit()
{
  if (_hwnd != nullptr)
  {
    HWND hwndEdit{GetDlgItem(_hwnd, IDC_FIND_EDIT)};
    if (hwndEdit != nullptr)
    {
      SetFocus(hwndEdit);
      SendMessage(hwndEdit, EM_SETSEL, 0, -1);
    }
  }
}

std::wstring FindBar::getQuery() const
{
  if (_hwnd == nullptr)
  {
    return {};
  }

  wchar_t buf[512]{};
  GetDlgItemTextW(_hwnd, IDC_FIND_EDIT, buf, static_cast<int>(std::size(buf)));
  return buf;
}

bool FindBar::isCaseSensitive() const
{
  if (_hwnd == nullptr)
  {
    return false;
  }
  return IsDlgButtonChecked(_hwnd, IDC_FIND_MATCH_CASE) == BST_CHECKED;
}

void FindBar::setSearch(const std::wstring& query, bool caseSensitive)
{
  if (_hwnd != nullptr)
  {
    SetDlgItemTextW(_hwnd, IDC_FIND_EDIT, query.c_str());
    CheckDlgButton(_hwnd, IDC_FIND_MATCH_CASE, caseSensitive ? BST_CHECKED : BST_UNCHECKED);
  }
}

void FindBar::toggleMatchCase()
{
  if (_hwnd != nullptr)
  {
    CheckDlgButton(_hwnd, IDC_FIND_MATCH_CASE,
                   isCaseSensitive() ? BST_UNCHECKED : BST_CHECKED);
  }
}

void FindBar::setRunning(bool running)
{
  if (_hwnd == nullptr)
  {
    return;
  }
  for (const int id : {IDC_FIND_EDIT, IDC_FIND_MATCH_CASE, IDC_FIND_PREV, IDC_FIND_NEXT,
                       IDC_FIND_MARK_ALL, IDC_FIND_CLOSE})
  {
    EnableWindow(GetDlgItem(_hwnd, id), running ? FALSE : TRUE);
  }
  EnableWindow(GetDlgItem(_hwnd, IDC_FIND_STOP), running ? TRUE : FALSE);
  if (!running)
  {
    setProgress({});
  }
}

void FindBar::setProgress(const std::wstring& text)
{
  if (_hwnd != nullptr)
  {
    SetDlgItemTextW(_hwnd, IDC_FIND_PROGRESS, text.c_str());
  }
}

// ---------------------------------------------------------------------------
// Dialog procedure
// ---------------------------------------------------------------------------

INT_PTR CALLBACK FindBar::dialogProc(HWND hwnd, UINT msg,
                                      WPARAM wParam, LPARAM lParam)
{
  INT_PTR result{0};

  // Retrieve the FindBar pointer stored in DWLP_USER
  const FindBar* self{reinterpret_cast<FindBar*>(GetWindowLongPtr(hwnd, DWLP_USER))};

  SPDLOG_TRACE("MESSAGE: msg={}, wParam={}, lParam={}",
              fview::windowsMessageName(msg),
              static_cast<int64_t>(wParam),
              static_cast<int64_t>(lParam));

  switch (msg)
  {
  case WM_INITDIALOG:
  {
    // Store 'this' for later messages
    self = reinterpret_cast<FindBar*>(lParam);
    SetWindowLongPtr(hwnd, DWLP_USER, reinterpret_cast<LONG_PTR>(self));
    // The tooltip window is owned by the bar, so it is destroyed with it.
    createTooltips(hwnd);
    result = TRUE;
    break;
  }

  case WM_COMMAND:
    switch (LOWORD(wParam))
    {
    case IDC_FIND_EDIT:
      if (HIWORD(wParam) == EN_CHANGE)
      {
        result = TRUE;
      }
      break;

    // Each button posts the command its key already posts, so a click and F3 / Shift+F3 /
    // Escape take one path through MainWindow.
    case IDC_FIND_MARK_ALL:
      PostMessage(GetParent(hwnd), WM_COMMAND,
                  MAKEWPARAM(ID_EDIT_FIND_MARK_ALL, BN_CLICKED), 0);
      result = TRUE;
      break;

    case IDC_FIND_PREV:
      PostMessage(GetParent(hwnd), WM_COMMAND,
                  MAKEWPARAM(ID_EDIT_FIND_PREV, BN_CLICKED), 0);
      result = TRUE;
      break;

    case IDC_FIND_NEXT:
      PostMessage(GetParent(hwnd), WM_COMMAND,
                  MAKEWPARAM(ID_EDIT_FIND_NEXT, BN_CLICKED), 0);
      result = TRUE;
      break;

    case IDC_FIND_CLOSE:
      PostMessage(GetParent(hwnd), WM_COMMAND,
                  MAKEWPARAM(ID_EDIT_FIND_CLOSE, BN_CLICKED), 0);
      result = TRUE;
      break;

    case IDC_FIND_STOP:
      PostMessage(GetParent(hwnd), WM_COMMAND,
                  MAKEWPARAM(ID_EDIT_FIND_STOP, BN_CLICKED), 0);
      result = TRUE;
      break;
    }
    break;
  }

  return result;
}
