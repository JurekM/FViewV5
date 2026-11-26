#include "ExportDialog.h"
#include "Helpers.h"
#include "resource.h"

#include <commdlg.h>
#include <spdlog/spdlog.h>

// ============================================================================
// Constructor
// ============================================================================

ExportDialog::ExportDialog(const std::wstring& currentFilePath,
                           uint64_t fileSize,
                           uint64_t visibleOffset,
                           uint64_t selectionStart,
                           uint64_t selectionBytes,
                           size_t bookmarkCount,
                           ExportParams& params)
  : _currentFilePath{currentFilePath}
  , _fileSize{fileSize}
  , _visibleOffset{visibleOffset}
  , _selectionStart{selectionStart}
  , _selectionBytes{selectionBytes}
  , _bookmarkCount{bookmarkCount}
  , _params{params}
{}

// ============================================================================
// Static factory
// ============================================================================

bool ExportDialog::show(HWND parent,
                        const std::wstring& currentFilePath,
                        uint64_t fileSize,
                        uint64_t visibleOffset,
                        uint64_t selectionStart,
                        uint64_t selectionBytes,
                        size_t bookmarkCount,
                        ExportParams& params)
{
  ExportDialog dialog{currentFilePath, fileSize, visibleOffset,
                      selectionStart, selectionBytes, bookmarkCount, params};

  const INT_PTR result{DialogBoxParam(
    GetModuleHandle(nullptr),
    MAKEINTRESOURCE(IDD_EXPORT),
    parent,
    dialogProc,
    reinterpret_cast<LPARAM>(&dialog))};

  return result == IDOK;
}

// ============================================================================
// Dialog procedure
// ============================================================================

INT_PTR CALLBACK ExportDialog::dialogProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
  ExportDialog* dialog{nullptr};

  if (msg == WM_INITDIALOG)
  {
    dialog = reinterpret_cast<ExportDialog*>(lp);
    SetWindowLongPtr(hwnd, DWLP_USER, lp);
    dialog->onInitDialog(hwnd);
    return TRUE;
  }

  dialog = reinterpret_cast<ExportDialog*>(GetWindowLongPtr(hwnd, DWLP_USER));
  if (!dialog)
  {
    return FALSE;
  }

  switch (msg)
  {
  case WM_COMMAND:
    dialog->onCommand(wp, lp);
    return TRUE;

  case WM_CLOSE:
    dialog->onCancel();
    return TRUE;
  }

  return FALSE;
}

// ============================================================================
// Message handlers
// ============================================================================

void ExportDialog::onInitDialog(HWND hwnd)
{
  _hwnd = hwnd;

  // Center on parent
  if (HWND parent{GetParent(hwnd)})
  {
    RECT parentRect{};
    RECT dialogRect{};
    GetWindowRect(parent, &parentRect);
    GetWindowRect(hwnd, &dialogRect);

    const int dlgW{dialogRect.right - dialogRect.left};
    const int dlgH{dialogRect.bottom - dialogRect.top};
    const int x{parentRect.left + (parentRect.right - parentRect.left - dlgW) / 2};
    const int y{parentRect.top  + (parentRect.bottom - parentRect.top  - dlgH) / 2};
    SetWindowPos(hwnd, nullptr, x, y, 0, 0, SWP_NOZORDER | SWP_NOSIZE);
  }

  // Radio buttons: default = Entire file
  CheckRadioButton(hwnd, IDC_EXPORT_ENTIRE_FILE, IDC_EXPORT_BOOKMARKS,
                   IDC_EXPORT_ENTIRE_FILE);

  // Gray Selection radio if no selection
  if (_selectionBytes == 0)
  {
    EnableWindow(GetDlgItem(hwnd, IDC_EXPORT_SELECTION), FALSE);
  }

  // Gray Bookmarked lines with nothing bookmarked
  if (_bookmarkCount == 0)
  {
    EnableWindow(GetDlgItem(hwnd, IDC_EXPORT_BOOKMARKS), FALSE);
  }

  // Gray From current position if we're at the start
  if (_visibleOffset == 0)
  {
    EnableWindow(GetDlgItem(hwnd, IDC_EXPORT_FROM_HERE), FALSE);
  }

  // OK is disabled until user browses for a file
  EnableWindow(GetDlgItem(hwnd, IDOK), FALSE);
}

void ExportDialog::onCommand(WPARAM wp, LPARAM /*lp*/)
{
  switch (LOWORD(wp))
  {
  case IDOK:
    onOK();
    break;

  case IDCANCEL:
    onCancel();
    break;

  case IDC_EXPORT_BROWSE:
    onBrowse();
    break;
  }
}

void ExportDialog::onOK()
{
  // Read chosen range
  if (IsDlgButtonChecked(_hwnd, IDC_EXPORT_ENTIRE_FILE) == BST_CHECKED)
  {
    _params.startOffset    = 0;
    _params.bytesToProcess = 0;
  }
  else if (IsDlgButtonChecked(_hwnd, IDC_EXPORT_FROM_HERE) == BST_CHECKED)
  {
    _params.startOffset    = _visibleOffset;
    _params.bytesToProcess = 0;
  }
  else if (IsDlgButtonChecked(_hwnd, IDC_EXPORT_SELECTION) == BST_CHECKED)
  {
    _params.startOffset    = _selectionStart;
    _params.bytesToProcess = _selectionBytes;
  }
  else if (IsDlgButtonChecked(_hwnd, IDC_EXPORT_BOOKMARKS) == BST_CHECKED)
  {
    _params.bookmarkedLines = true;
  }

  EndDialog(_hwnd, IDOK);
}

void ExportDialog::onCancel()
{
  EndDialog(_hwnd, IDCANCEL);
}

void ExportDialog::onBrowse()
{
  wchar_t filePath[MAX_PATH]{};

  // Derive initial directory from current file path
  std::wstring initialDir;
  if (!_currentFilePath.empty())
  {
    const size_t lastSlash{_currentFilePath.find_last_of(L"\\/")};
    if (lastSlash != std::wstring::npos)
    {
      initialDir = _currentFilePath.substr(0, lastSlash);
    }
  }

  OPENFILENAMEW ofn{};
  ofn.lStructSize     = sizeof(ofn);
  ofn.hwndOwner       = _hwnd;
  ofn.lpstrFilter     = L"Text Files (*.txt)\0*.txt\0All Files (*.*)\0*.*\0";
  ofn.lpstrFile       = filePath;
  ofn.nMaxFile        = MAX_PATH;
  ofn.lpstrInitialDir = initialDir.empty() ? nullptr : initialDir.c_str();
  ofn.lpstrTitle      = L"Export to File";
  ofn.Flags           = OFN_PATHMUSTEXIST | OFN_OVERWRITEPROMPT | OFN_NOCHANGEDIR;
  ofn.lpstrDefExt     = L"txt";

  if (GetSaveFileNameW(&ofn))
  {
    _params.outputPath = fview::w2m(std::wstring_view{filePath});
    SetDlgItemTextW(_hwnd, IDC_EXPORT_PATH, filePath);
    // Enable OK now that a path is chosen
    EnableWindow(GetDlgItem(_hwnd, IDOK), TRUE);
  }
}
