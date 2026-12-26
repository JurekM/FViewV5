#include "FormattingTab.h"
#include "Settings.h"
#include "FormatterOptionsImpl.h"
#include "PlainTextFormatter.h"
#include "HexDumpFormatter.h"
#include "StringsFormatter.h"
#include "SettingsDialogResource.h"
#include <windowsx.h>
#include <algorithm>
#include <cctype>
#include "Helpers.h"
#include <spdlog/spdlog.h>

using namespace fview;

namespace
{
constexpr int COLUMN_WIDTH_NAME{150};
constexpr int COLUMN_WIDTH_VALUE{200};
const std::map<unsigned, std::string> NOTIFICATION_NAMES
{
{LVN_BEGINDRAG           ,"LVN_BEGINDRAG"          },
{LVN_BEGINLABELEDITA     ,"LVN_BEGINLABELEDITA"    },
{LVN_BEGINLABELEDITW     ,"LVN_BEGINLABELEDITW"    },
{LVN_BEGINRDRAG          ,"LVN_BEGINRDRAG"         },
{LVN_BEGINSCROLL         ,"LVN_BEGINSCROLL"        },
{LVN_COLUMNCLICK         ,"LVN_COLUMNCLICK"        },
{LVN_COLUMNDROPDOWN      ,"LVN_COLUMNDROPDOWN"     },
{LVN_COLUMNOVERFLOWCLICK ,"LVN_COLUMNOVERFLOWCLICK"},
{LVN_DELETEALLITEMS      ,"LVN_DELETEALLITEMS"     },
{LVN_DELETEITEM          ,"LVN_DELETEITEM"         },
{LVN_ENDLABELEDITA       ,"LVN_ENDLABELEDITA"      },
{LVN_ENDLABELEDITW       ,"LVN_ENDLABELEDITW"      },
{LVN_ENDSCROLL           ,"LVN_ENDSCROLL"          },
{LVN_FIRST               ,"LVN_FIRST"              },
{LVN_GETDISPINFOA        ,"LVN_GETDISPINFOA"       },
{LVN_GETDISPINFOW        ,"LVN_GETDISPINFOW"       },
{LVN_GETEMPTYMARKUP      ,"LVN_GETEMPTYMARKUP"     },
{LVN_GETINFOTIPA         ,"LVN_GETINFOTIPA"        },
{LVN_GETINFOTIPW         ,"LVN_GETINFOTIPW"        },
{LVN_HOTTRACK            ,"LVN_HOTTRACK"           },
{LVN_INCREMENTALSEARCHA  ,"LVN_INCREMENTALSEARCHA" },
{LVN_INCREMENTALSEARCHW  ,"LVN_INCREMENTALSEARCHW" },
{LVN_INSERTITEM          ,"LVN_INSERTITEM"         },
{LVN_ITEMACTIVATE        ,"LVN_ITEMACTIVATE"       },
{LVN_ITEMCHANGED         ,"LVN_ITEMCHANGED"        },
{LVN_ITEMCHANGING        ,"LVN_ITEMCHANGING"       },
{LVN_KEYDOWN             ,"LVN_KEYDOWN"            },
{LVN_LAST                ,"LVN_LAST"               },
{LVN_LINKCLICK           ,"LVN_LINKCLICK"          },
{LVN_MARQUEEBEGIN        ,"LVN_MARQUEEBEGIN"       },
{LVN_ODCACHEHINT         ,"LVN_ODCACHEHINT"        },
{LVN_ODFINDITEMA         ,"LVN_ODFINDITEMA"        },
{LVN_ODFINDITEMW         ,"LVN_ODFINDITEMW"        },
{LVN_ODSTATECHANGED      ,"LVN_ODSTATECHANGED"     },
{LVN_SETDISPINFOA        ,"LVN_SETDISPINFOA"       },
{LVN_SETDISPINFOW        ,"LVN_SETDISPINFOW"       },
{NM_CHAR                 ,"NM_CHAR"                },
{NM_CLICK                ,"NM_CLICK"               },
{NM_CUSTOMDRAW           ,"NM_CUSTOMDRAW"          },
{NM_CUSTOMTEXT           ,"NM_CUSTOMTEXT"          },
{NM_DBLCLK               ,"NM_DBLCLK"              },
{NM_FONTCHANGED          ,"NM_FONTCHANGED"         },
{NM_HOVER                ,"NM_HOVER"               },
{NM_KEYDOWN              ,"NM_KEYDOWN"             },
{NM_KILLFOCUS            ,"NM_KILLFOCUS"           },
{NM_LDOWN                ,"NM_LDOWN"               },
{NM_NCHITTEST            ,"NM_NCHITTEST"           },
{NM_OUTOFMEMORY          ,"NM_OUTOFMEMORY"         },
{NM_RCLICK               ,"NM_RCLICK"              },
{NM_RDBLCLK              ,"NM_RDBLCLK"             },
{NM_RDOWN                ,"NM_RDOWN"               },
{NM_RELEASEDCAPTURE      ,"NM_RELEASEDCAPTURE"     },
{NM_RETURN               ,"NM_RETURN"              },
{NM_SETCURSOR            ,"NM_SETCURSOR"           },
{NM_SETFOCUS             ,"NM_SETFOCUS"            },
{NM_THEMECHANGED         ,"NM_THEMECHANGED"        },
{NM_TOOLTIPSCREATED      ,"NM_TOOLTIPSCREATED"     },
{NM_TVSTATEIMAGECHANGING ,"NM_TVSTATEIMAGECHANGING"},
};
std::string getNotificationName(unsigned code)
{
  auto it{NOTIFICATION_NAMES.find(code)};
  if (it != NOTIFICATION_NAMES.end())
  {
    return it->second;
  }
  return "Unknown";
}
}

FormattingTab::FormattingTab()
{
}

void FormattingTab::create(HWND hParent, const fview::Settings& settings)
{
  _hWnd = CreateDialogParam(
    GetModuleHandle(nullptr),
    MAKEINTRESOURCE(IDD_TAB_FORMATTING),
    hParent,
    dlgProc,
    reinterpret_cast<LPARAM>(this)
  );

  if (_hWnd)
  {
    initializeControls(settings);
  }
}

INT_PTR CALLBACK FormattingTab::dlgProc(HWND hDlg, UINT message, WPARAM wParam, LPARAM lParam)
{
  FormattingTab* pThis{nullptr};

  if (message == WM_INITDIALOG)
  {
    pThis = reinterpret_cast<FormattingTab*>(lParam);
    SetWindowLongPtr(hDlg, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(pThis));
  }
  else
  {
    pThis = reinterpret_cast<FormattingTab*>(GetWindowLongPtr(hDlg, GWLP_USERDATA));
  }

  if (pThis)
  {
    return pThis->handleMessage(message, wParam, lParam);
  }

  return FALSE;
}

INT_PTR FormattingTab::handleMessage(UINT message, WPARAM wParam, LPARAM lParam)
{
  switch (message)
  {
  case WM_INITDIALOG:
    return TRUE;

  case WM_COMMAND:
    if (HIWORD(wParam) == CBN_SELCHANGE && LOWORD(wParam) == IDC_FORMATTER_COMBO)
    {
      onFormatterChanged();
      return TRUE;
    }
    break;

  case WM_NOTIFY:
  {
    const NMHDR* pNmhdr{reinterpret_cast<NMHDR*>(lParam)};
    if (pNmhdr->idFrom == IDC_OPTIONS_LISTVIEW)
    {
      SPDLOG_TRACE("WM_NOTIFY {} code={} {}", reinterpret_cast<void*>(pNmhdr->hwndFrom), pNmhdr->code, getNotificationName(pNmhdr->code));

      // F2 edits the value, as it does on Linux. Not through LVS_EDITLABELS: that edits
      // the name column, and also opens on a slow second click of a selected row.
      if (LVN_KEYDOWN == pNmhdr->code &&
          VK_F2 == reinterpret_cast<NMLVKEYDOWN*>(lParam)->wVKey)
      {
        const int selectedItem{ListView_GetNextItem(_hOptionsListView, -1, LVNI_SELECTED)};
        if (0 <= selectedItem)
        {
          startEditingSubItem(selectedItem, 1);
          return TRUE;
        }
      }
      if (NM_DBLCLK == pNmhdr->code)
      {
        const int selectedItem{ListView_GetNextItem(_hOptionsListView, -1, LVNI_SELECTED)};
        if (0 <= selectedItem)
        {
          startEditingSubItem(selectedItem, 1);
          return TRUE;
        }
      }
    }
    break;
  }
  }

  return FALSE;
}

void FormattingTab::initializeControls(const fview::Settings& settings)
{
  // Get control handles
  _hFormatterCombo = GetDlgItem(_hWnd, IDC_FORMATTER_COMBO);
  _hOptionsListView = GetDlgItem(_hWnd, IDC_OPTIONS_LISTVIEW);

  // Load settings state
  _currentFormatter = settings.defaultFormatter;
  _formattingMap = settings.formatting;

  // Setup formatter combo
  populateFormatterCombo();

  // Setup ListView columns
  LVCOLUMN column{};
  column.mask = LVCF_TEXT | LVCF_WIDTH;

  column.pszText = const_cast<wchar_t*>(L"Option");
  column.cx = COLUMN_WIDTH_NAME;
  ListView_InsertColumn(_hOptionsListView, 0, &column);

  column.pszText = const_cast<wchar_t*>(L"Value");
  column.cx = COLUMN_WIDTH_VALUE;
  ListView_InsertColumn(_hOptionsListView, 1, &column);

  // Load options for current formatter
  loadFormatterOptions(_currentFormatter);
}

void FormattingTab::populateFormatterCombo()
{
  ComboBox_AddString(_hFormatterCombo, L"Text");
  ComboBox_AddString(_hFormatterCombo, L"Hex Dump");
  ComboBox_AddString(_hFormatterCombo, L"Strings");

  // Select current formatter
  int index{0};
  if (_currentFormatter == "hex")
  {
    index = 1;
  }
  else if (_currentFormatter == "strings")
  {
    index = 2;
  }
  ComboBox_SetCurSel(_hFormatterCombo, index);
}

void FormattingTab::loadFormatterOptions(const std::string& formatterType)
{
  _currentFormatter = formatterType;
  _currentOptions.clear();

  // Get or create formatter settings
  fview::FormattingSettings formattingSettings;
  auto it{_formattingMap.find(formatterType)};
  if (it != _formattingMap.end())
  {
    formattingSettings = it->second;
  }

  // Create formatter instance to get options
  std::unique_ptr<fview::Formatter> formatter;
  if (formatterType == "text")
  {
    formatter = std::make_unique<fview::PlainTextFormatter>();
  }
  else if (formatterType == "hex")
  {
    formatter = std::make_unique<fview::HexDumpFormatter>();
  }
  else if (formatterType == "strings")
  {
    formatter = std::make_unique<fview::StringsFormatter>();
  }

  if (formatter)
  {
    // Apply loaded settings if available
    if (!formattingSettings.options.empty())
    {
      formatter->setOptions(formattingSettings.options);
    }

    // Get current options (normalized by formatter)
    auto options{formatter->getOptions()};

    // Clean up settings to avoid confusion.
    fview::optionNames::removeRuntimeOptions(options);

    // Convert to vector for indexing
    _currentOptions.reserve(options.size());
    for (const auto& [key, value] : options)
    {
      // Skip runtime-injected options (starting with '*')
      if (!key.empty() && key[0] != '*')
      {
        _currentOptions.emplace_back(key, value);
      }
    }
  }

  populateListView();
}

void FormattingTab::populateListView()
{
  ListView_DeleteAllItems(_hOptionsListView);

  for (size_t i{0}; i < _currentOptions.size(); ++i)
  {
    const auto& [key, value] = _currentOptions[i];
    auto [name, type] = fview::optionNames::splitOptionName(key);

    // Insert item with formatted name
    LVITEM item{};
    item.mask = LVIF_TEXT;
    item.iItem = static_cast<int>(i);
    item.iSubItem = 0;
    std::wstring displayName{formatOptionName(key)};
    item.pszText = displayName.data();
    ListView_InsertItem(_hOptionsListView, &item);

    // Set value with formatting
    std::wstring displayValue{formatValueForDisplay(value, type)};
    ListView_SetItemText(_hOptionsListView, static_cast<int>(i), 1, displayValue.data());
  }
}

void FormattingTab::saveCurrentFormatterOptions()
{
  fview::FormattingSettings settings;
  for (const auto& [key, value] : _currentOptions)
  {
    settings.options[key] = value;
  }
  _formattingMap[_currentFormatter] = settings;
}

void FormattingTab::onFormatterChanged()
{
  // Save current formatter's options
  saveCurrentFormatterOptions();

  // Get new formatter selection
  const int index{ComboBox_GetCurSel(_hFormatterCombo)};
  std::string newFormatter{"text"};
  if (index == 1)
  {
    newFormatter = "hex";
  }
  else if (index == 2)
  {
    newFormatter = "strings";
  }

  // Load new formatter's options
  loadFormatterOptions(newFormatter);
}

void FormattingTab::applySettings(fview::Settings& settings)
{
  // Save current formatter's options
  saveCurrentFormatterOptions();

  // Update settings
  settings.defaultFormatter = _currentFormatter;
  settings.formatting = _formattingMap;
}

std::wstring FormattingTab::formatOptionName(const std::string& optionKey)
{
  auto [name, type] = fview::optionNames::splitOptionName(optionKey);

  std::string nameStr{name};

  // Replace hyphens with spaces: "tab-width" → "tab width"
  std::replace(nameStr.begin(), nameStr.end(), '-', ' ');

  // Capitalize first letter of each word
  bool capitalizeNext{true};
  for (char& ch : nameStr)
  {
    if (capitalizeNext && std::isalpha(static_cast<unsigned char>(ch)))
    {
      ch = static_cast<char>(std::toupper(static_cast<unsigned char>(ch)));
      capitalizeNext = false;
    }
    else if (ch == ' ')
    {
      capitalizeNext = true;
    }
  }

  return m2w(nameStr);
}

std::wstring FormattingTab::formatValueForDisplay(const std::string& value, std::string_view type)
{
  if (type == "bool")
  {
    const bool boolVal{fview::convert<bool>(value, false)};
    return boolVal ? L"Yes" : L"No";
  }
  return m2w(value);
}

void FormattingTab::startEditingSubItem(int row, int col)
{
  if (row < 0 || static_cast<int>(_currentOptions.size()) <= row || col != 1)
  {
    return;
  }

  // Get subitem rectangle
  RECT rect{};
  ListView_GetSubItemRect(_hOptionsListView, row, col, LVIR_BOUNDS, &rect);

  // Get current value
  const std::string optionKey{_currentOptions[row].first};
  auto [name, type] = fview::optionNames::splitOptionName(optionKey);
  const std::string currentValue{_currentOptions[row].second};
  const std::wstring displayValue{formatValueForDisplay(currentValue, type)};

  _hEditControl = createEditControl(rect, displayValue);
  if (_hEditControl)
  {
    _editRow = row;
    _editCol = col;
  }
  else
  {
    SPDLOG_ERROR("Failed to create edit control for ListView subitem");
    _editRow = -1;
    _editCol = -1;
  }
}

void FormattingTab::finishEditing()
{
  if (!_hEditControl || _editRow < 0)
  {
    return;
  }

  // Get edited text
  const int length{GetWindowTextLength(_hEditControl)};
  std::wstring newValueWide(length + 1, 0);
  GetWindowText(_hEditControl, newValueWide.data(), length + 1);
  newValueWide.resize(length);

  const std::string optionKey{_currentOptions[_editRow].first};
  auto [name, type] = fview::optionNames::splitOptionName(optionKey);
  const std::string oldValue{_currentOptions[_editRow].second};

  std::string finalValue;

  if (type == "bool")
  {
    const bool oldBool{fview::convert<bool>(oldValue, false)};
    const bool newBool{fview::convert<bool>(newValueWide, oldBool)};
    finalValue = newBool ? "true" : "false";
  }
  else if (type == "int")
  {
    const int oldInt{fview::convert<int>(oldValue, 0)};
    const int newInt{fview::convert<int>(newValueWide, oldInt)};
    finalValue = std::to_string(newInt);
  }
  else  // type == "str"
  {
    finalValue = w2m(newValueWide);
  }

  // Update internal state
  _currentOptions[_editRow].second = finalValue;

  // Update display
  std::wstring displayValue{formatValueForDisplay(finalValue, type)};
  ListView_SetItemText(_hOptionsListView, _editRow, 1, displayValue.data());

  destroyEditControl(_hEditControl);
  _hEditControl = nullptr;
  _editRow = -1;
  _editCol = -1;

  // Back to the list, so the arrow keys reach the next option
  SetFocus(_hOptionsListView);
}

void FormattingTab::cancelEditing()
{
  // Clean up without saving, handles null case
  destroyEditControl(_hEditControl);
  _hEditControl = nullptr;
  _editRow = -1;
  _editCol = -1;

  SetFocus(_hOptionsListView);
}

HWND FormattingTab::createEditControl(const RECT& rect, const std::wstring& text)
{
  // It seems we need 3 extra pixels in height to avoid clipping the text.
  HWND edit{CreateWindowEx(
    0,
    L"EDIT",
    text.c_str(),
    WS_CHILD | WS_VISIBLE | WS_BORDER | ES_AUTOHSCROLL,
    rect.left, rect.top,
    rect.right - rect.left, rect.bottom - rect.top + 3,
    _hOptionsListView,
    nullptr,
    GetModuleHandle(nullptr),
    nullptr
  )};

  if (edit)
  {
    // Set font to match ListView
    HFONT hFont{reinterpret_cast<HFONT>(SendMessage(_hOptionsListView, WM_GETFONT, 0, 0))};
    SendMessage(edit, WM_SETFONT, reinterpret_cast<WPARAM>(hFont), TRUE);

    // Subclass to handle Enter/Escape
    SetWindowSubclass(edit, editSubclassProc, 0, reinterpret_cast<DWORD_PTR>(this));

    // Select all text and focus
    SendMessage(edit, EM_SETSEL, 0, -1);
    SetFocus(edit);
  }

  return edit;
}

void FormattingTab::destroyEditControl(HWND edit)
{
  if (edit)
  {
    RemoveWindowSubclass(edit, editSubclassProc, 0);
    DestroyWindow(edit);
  }
}

LRESULT CALLBACK FormattingTab::editSubclassProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR subclassId, DWORD_PTR refData)
{
  (void)subclassId;
  FormattingTab* pThis{reinterpret_cast<FormattingTab*>(refData)};

  switch (msg)
  {
  case WM_GETDLGCODE:
    return DLGC_WANTALLKEYS;

  case WM_KEYDOWN:
    if (wp == VK_RETURN)
    {
      pThis->finishEditing();
      return 0;
    }
    if (wp == VK_ESCAPE)
    {
      pThis->cancelEditing();
      return 0;
    }
    break;

  case WM_KILLFOCUS:
    // Commit on focus loss
    pThis->finishEditing();
    return 0;
  }

  return DefSubclassProc(hwnd, msg, wp, lp);
}
