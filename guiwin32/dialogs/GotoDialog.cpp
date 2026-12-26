#include "GotoDialog.h"
#include "resource.h"

#include <SizeParse.h>  // common

#include "Helpers.h"     // w2m
#include <format>

namespace
{

struct GotoParams
{
  uint64_t fileSize{0};
  uint64_t initial{0};
  uint64_t result{0};
};

// The shared parser (common/SizeParse.h), as the command line reads one: "9.2G", "-4K" from
// the end, "0x1F40". Two hand-written parsers, one per platform, are what it replaced.
bool parseOffset(const wchar_t* text, uint64_t fileSize, uint64_t& out)
{
  const auto size{fview::parseSize(fview::w2m(std::wstring_view{text}), true)};
  if (!size)
  {
    return false;
  }
  out = fview::resolveOffset(*size, fileSize);
  return true;
}

void updateOkButton(HWND hwnd)
{
  wchar_t buf[32]{};
  GetDlgItemTextW(hwnd, IDC_GOTO_OFFSET, buf, 32);
  const auto* params{reinterpret_cast<const GotoParams*>(GetWindowLongPtr(hwnd, DWLP_USER))};
  uint64_t dummy{};
  EnableWindow(GetDlgItem(hwnd, IDOK),
               params != nullptr && parseOffset(buf, params->fileSize, dummy) ? TRUE : FALSE);
}

INT_PTR CALLBACK gotoDialogProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
  switch (msg)
  {
  case WM_INITDIALOG:
  {
    auto* params{reinterpret_cast<GotoParams*>(lParam)};
    SetWindowLongPtr(hwnd, DWLP_USER, reinterpret_cast<LONG_PTR>(params));

    SetDlgItemTextW(hwnd, IDC_GOTO_FILESIZE,
                    std::format(L"File size: {}  (0x{:X})", params->fileSize, params->fileSize).c_str());
    SetDlgItemTextW(hwnd, IDC_GOTO_OFFSET, std::to_wstring(params->initial).c_str());
    SendDlgItemMessage(hwnd, IDC_GOTO_OFFSET, EM_SETLIMITTEXT, 24, 0);
    SendDlgItemMessage(hwnd, IDC_GOTO_OFFSET, EM_SETSEL, 0, -1);

    updateOkButton(hwnd);
    return TRUE;
  }

  case WM_COMMAND:
    switch (LOWORD(wParam))
    {
    case IDC_GOTO_OFFSET:
      if (HIWORD(wParam) == EN_CHANGE)
      {
        updateOkButton(hwnd);
      }
      return TRUE;

    case IDOK:
    {
      wchar_t buf[32]{};
      GetDlgItemTextW(hwnd, IDC_GOTO_OFFSET, buf, 32);
      auto* params{reinterpret_cast<GotoParams*>(GetWindowLongPtr(hwnd, DWLP_USER))};
      if (parseOffset(buf, params->fileSize, params->result))
      {
        EndDialog(hwnd, IDOK);
      }
      return TRUE;
    }

    case IDCANCEL:
      EndDialog(hwnd, IDCANCEL);
      return TRUE;
    }
    break;
  }

  return FALSE;
}

} // namespace

bool showGotoDialog(HWND hParent, HINSTANCE hInstance,
                    uint64_t fileSize, uint64_t initial,
                    uint64_t& result)
{
  GotoParams params{.fileSize = fileSize, .initial = initial, .result = 0};
  const INT_PTR ret{DialogBoxParam(hInstance, MAKEINTRESOURCE(IDD_GOTO),
                             hParent, gotoDialogProc,
                             reinterpret_cast<LPARAM>(&params))};
  if (ret == IDOK)
  {
    result = params.result;
    return true;
  }
  return false;
}
