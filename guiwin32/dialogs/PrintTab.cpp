// PrintTab.cpp
#include "PrintTab.h"
#include "DialogFonts.h"
#include "DpiScale.h"
#include "FontResolve.h"
#include "resource.h"
#include "Helpers.h"
#include <StyleSample.h>
#include "jobs/PrintElements.h"
#include "rendering/FormattedDataWide.h"
#include <vector>
#include "jobs/WinTestPage.h"
#include <commdlg.h>
#include <commctrl.h>
#include <spdlog/spdlog.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <cwctype>
#include <utility>

/// Shorthand for the element ids this tab names constantly. A file-scope alias rather
/// than a using-directive: `styleFor(surface, El::Text)` is the whole vocabulary here.
using El = fview::style::ElementId;

// windows.h defines min/max as macros, which swallow the std:: templates below.
// VirtualScrollView.cpp does the same for the same reason.
#if defined(min)
#undef min
#endif
#if defined(max)
#undef max
#endif


// ─── Local helpers ────────────────────────────────────────────────────────────

static COLORREF hexToColorRef(const std::string& hex)
{
  if (hex.size() == 7 && hex[0] == '#')
  {
    const int r{std::stoi(hex.substr(1, 2), nullptr, 16)};
    const int g{std::stoi(hex.substr(3, 2), nullptr, 16)};
    const int b{std::stoi(hex.substr(5, 2), nullptr, 16)};
    return RGB(r, g, b);
  }
  return RGB(0, 0, 0);
}

static std::string colorRefToHex(COLORREF cr)
{
  char buf[8];
  snprintf(buf, sizeof(buf), "#%02X%02X%02X",
           GetRValue(cr), GetGValue(cr), GetBValue(cr));
  return buf;
}

static std::wstring makeFontPill(const fview::style::FontSpec& spec)
{
  std::wstring s{fview::m2w(resolveFontFamily(spec.family)) + L", "
    + std::to_wstring(static_cast<int>(spec.size)) + L"pt"};
  if (spec.italic)        { s += L" italic"; }
  if (spec.weight >= 700) { s += L" bold"; }
  return s;
}

/// @brief The stored orientation word, as this dialog shows it.
/// @details Lower case is the vocabulary the settings file shares with Linux, and it stays
///          that way on disk; sentence case is a display detail and belongs here.
[[nodiscard]] static std::wstring sentenceCase(std::wstring text)
{
  if (!text.empty())
  {
    text[0] = static_cast<wchar_t>(towupper(text[0]));
  }
  return text;
}

static std::wstring makePageLayoutPill(const fview::SheetLayout& print)
{
  // Empty means never chosen -- the driver's own default, whatever that turns out to be at
  // print time. Saying so is the honest reading: this pill used to open on a hardcoded
  // "Letter, Portrait" that was a guess printed as a fact, and stayed a guess on an A4
  // machine until the user opened Page Setup.
  const std::wstring paper{print.size.empty()
                             ? std::wstring{L"(printer default)"}
                             : fview::m2w(print.size)};
  const std::wstring orient{print.orientation.empty()
                              ? std::wstring{L"(printer default)"}
                              : sentenceCase(fview::m2w(print.orientation))};

  const fview::Margins& m{print.margins};
  wchar_t buf[200];
  swprintf_s(buf, L"%s, %s, left %.2f\", right %.2f\", top %.2f\", bottom %.2f\"",
             paper.c_str(), orient.c_str(),
             static_cast<double>(m.left),  static_cast<double>(m.right),
             static_cast<double>(m.top),   static_cast<double>(m.bottom));
  return buf;
}

/// @brief The weight this tab writes for a bold header/footer, and for a plain one.
/// @details PrintFontSpec::weight is the 100-1000 scale, and the row's Bold box is a view
///          of it rather than an override of its own — see the toggle handler.
constexpr int BOLD_WEIGHT{700};
constexpr int NORMAL_WEIGHT{400};

/// @brief Is @p ctrlId one of the element colour patches?
/// @details Every swatch is named here rather than tested as an ID range. The range this
///          replaced ran COLOR_BODY..COLOR_INCOMPLETE with bookmark bolted on by name, and
///          adding the header/footer row would have had to notice both halves of that, in
///          two dispatch sites, to draw a patch at all.
[[nodiscard]] static bool isPrintSwatch(int ctrlId)
{
  switch (ctrlId)
  {
  case IDC_TPRINT_COLOR_HF:
  case IDC_TPRINT_COLOR_TITLE:
  case IDC_TPRINT_COLOR_BODY:
  case IDC_TPRINT_COLOR_BOOKMARK:
  case IDC_TPRINT_COLOR_INCOMPLETE:
  case IDC_TPRINT_COLOR_ERROR:
    return true;
  default:
    return false;
  }
}


static LRESULT CALLBACK noTextChkProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp,
                                       UINT_PTR, DWORD_PTR)
{
  switch (msg)
  {
  case WM_PAINT:
    DefSubclassProc(hwnd, msg, wp, lp);
    if (GetFocus() == hwnd)
    {
      HDC hdc{GetDC(hwnd)};
      RECT rc{};
      GetClientRect(hwnd, &rc);
      DrawFocusRect(hdc, &rc);
      ReleaseDC(hwnd, hdc);
    }
    return 0;
  case WM_SETFOCUS:
  case WM_KILLFOCUS:
    DefSubclassProc(hwnd, msg, wp, lp);
    InvalidateRect(hwnd, nullptr, TRUE);
    return 0;
  default:
    return DefSubclassProc(hwnd, msg, wp, lp);
  }
}

// ─── PrintTab ─────────────────────────────────────────────────────────────────

void PrintTab::create(HWND hParent, const fview::Settings& settings)
{
  _page = settings.layout.page;
  _ink = settings.appearance.page;
  _printer = settings.printer;
  _titles = settings.titles;
  _hwnd = CreateDialogParam(GetModuleHandle(nullptr),
                             MAKEINTRESOURCE(IDD_TAB_PRINT),
                             hParent, dlgProc,
                             reinterpret_cast<LPARAM>(this));
  initControls(settings);
}

void PrintTab::initControls(const fview::Settings& settings)
{
  (void)settings;
  // Nothing the controls say counts until they all say something -- see _loading.
  _loading = true;
  updateHfFontPill();
  updateBodyFontPill();
  updatePageLayoutPill();

  CheckDlgButton(_hwnd, IDC_TPRINT_SHOW_HEADER,
                 _page.header.show ? BST_CHECKED : BST_UNCHECKED);
  SetDlgItemTextW(_hwnd, IDC_TPRINT_HEADER_TEXT,
                  fview::m2w(_page.header.text).c_str());

  CheckDlgButton(_hwnd, IDC_TPRINT_SHOW_FOOTER,
                 _page.footer.show ? BST_CHECKED : BST_UNCHECKED);
  SetDlgItemTextW(_hwnd, IDC_TPRINT_FOOTER_TEXT,
                  fview::m2w(_page.footer.text).c_str());

  CheckDlgButton(_hwnd, IDC_TPRINT_SHOW_TITLES,
                 _page.showTitles ? BST_CHECKED : BST_UNCHECKED);
  CheckDlgButton(_hwnd, IDC_TPRINT_SHOW_PRINT_AREA,
                 _page.showPrintAreaBox ? BST_CHECKED : BST_UNCHECKED);

  // Body element bold/italic checkboxes
  refreshElementRows();
  // Displayed from headerFont, never written back here: CheckDlgButton sends no BN_CLICKED,
  // so a weight the font dialog set between Normal and Bold survives opening this tab and
  // pressing OK. Only a click on the box collapses it to 400 or 700.
  refreshHeaderFooterRow();

  for (const int id : {IDC_TPRINT_BOLD_BODY,        IDC_TPRINT_BOLD_TITLE,
                        IDC_TPRINT_BOLD_ERROR,        IDC_TPRINT_BOLD_INCOMPLETE,
                        IDC_TPRINT_BOLD_BOOKMARK,     IDC_TPRINT_BOLD_HF,
                        IDC_TPRINT_ITALIC_BODY,       IDC_TPRINT_ITALIC_TITLE,
                        IDC_TPRINT_ITALIC_ERROR,      IDC_TPRINT_ITALIC_INCOMPLETE,
                        IDC_TPRINT_ITALIC_BOOKMARK,   IDC_TPRINT_ITALIC_HF})
  {
    SetWindowSubclass(GetDlgItem(_hwnd, id), noTextChkProc, 0, 0);
  }

  // Line spacing edit + spin
  char spacingBuf[16];
  snprintf(spacingBuf, sizeof(spacingBuf), "%.2f", static_cast<double>(_ink.body.lineSpacing));
  SetDlgItemTextA(_hwnd, IDC_TPRINT_LINE_SPACING, spacingBuf);
  // No UDM_SETBUDDY here, deliberately. The up-down carries UDS_AUTOBUDDY and
  // UDS_ALIGNRIGHT in the .rc, which bind it to the edit above and size it from that
  // edit at creation. Setting the buddy again re-runs the alignment and shrinks the
  // buddy a SECOND time, leaving the edit 10 DU short of where the resource says it
  // ends. The resource comment beside the control carries the rest of the contract.
  HWND hSpin{GetDlgItem(_hwnd, IDC_TPRINT_LINE_SPACING_SPIN)};
  // 0.5 to 3.0, matching collectFromControls() below and the Display tab. This message is
  // not what governs — the up-down has no UDS_SETBUDDYINT, so UDN_DELTAPOS writes the text
  // itself and clamps there — but leaving the two disagreeing is how the Display tab came
  // to have a "fix" that changed nothing.
  SendMessage(hSpin, UDM_SETRANGE, 0, MAKELPARAM(30, 5));

  _loading = false;

  updateHeaderFooterEnabled();
  updatePreview();
}

void PrintTab::updateHfFontPill()
{
  SetDlgItemTextW(_hwnd, IDC_TPRINT_HF_FONT_PILL,
                  makeFontPill(_ink.furniture.font).c_str());
}

void PrintTab::updateBodyFontPill()
{
  SetDlgItemTextW(_hwnd, IDC_TPRINT_BODY_FONT_PILL,
                  makeFontPill(_ink.body.font).c_str());
}

fview::style::ElementStyle& PrintTab::bodyEl(fview::style::ElementId element)
{
  return styleFor(_ink.body, element);
}

const fview::style::ElementStyle& PrintTab::bodyEl(fview::style::ElementId element) const
{
  return styleFor(_ink.body, element);
}

void PrintTab::refreshElementRows()
{
  // The Bold and Italic boxes are a view of the element styles, so anything that writes
  // those styles wholesale -- loading the tab, or copying from the Display tab -- has to
  // come back through here or the boxes describe the previous values.
  CheckDlgButton(_hwnd, IDC_TPRINT_BOLD_BODY,       bodyEl(El::Text).bold     ? BST_CHECKED : BST_UNCHECKED);
  CheckDlgButton(_hwnd, IDC_TPRINT_ITALIC_BODY,     bodyEl(El::Text).italic   ? BST_CHECKED : BST_UNCHECKED);
  CheckDlgButton(_hwnd, IDC_TPRINT_BOLD_TITLE,      bodyEl(El::Title).bold    ? BST_CHECKED : BST_UNCHECKED);
  CheckDlgButton(_hwnd, IDC_TPRINT_ITALIC_TITLE,    bodyEl(El::Title).italic  ? BST_CHECKED : BST_UNCHECKED);
  CheckDlgButton(_hwnd, IDC_TPRINT_BOLD_ERROR,      bodyEl(El::Error).bold        ? BST_CHECKED : BST_UNCHECKED);
  CheckDlgButton(_hwnd, IDC_TPRINT_ITALIC_ERROR,    bodyEl(El::Error).italic      ? BST_CHECKED : BST_UNCHECKED);
  CheckDlgButton(_hwnd, IDC_TPRINT_BOLD_INCOMPLETE, bodyEl(El::Incomplete).bold   ? BST_CHECKED : BST_UNCHECKED);
  CheckDlgButton(_hwnd, IDC_TPRINT_ITALIC_INCOMPLETE, bodyEl(El::Incomplete).italic ? BST_CHECKED : BST_UNCHECKED);
  CheckDlgButton(_hwnd, IDC_TPRINT_BOLD_BOOKMARK,   bodyEl(El::Bookmark).bold     ? BST_CHECKED : BST_UNCHECKED);
  CheckDlgButton(_hwnd, IDC_TPRINT_ITALIC_BOOKMARK, bodyEl(El::Bookmark).italic   ? BST_CHECKED : BST_UNCHECKED);

  repaintSwatches();
}

void PrintTab::repaintSwatches()
{
  // EVERY patch, not the one that changed -- the rule DisplayTab::repaintElementGrid()
  // already follows. A body patch shows fview::elementStyle(), which ORs Body text's
  // emphasis into the others; "Text repaints all, others repaint one" would copy that fact
  // about the resolver into a second place, where it rots the day the resolver changes.
  // Six owner-draw rects cost nothing.
  for (const int id : {IDC_TPRINT_COLOR_BODY,  IDC_TPRINT_COLOR_TITLE,
                       IDC_TPRINT_COLOR_ERROR, IDC_TPRINT_COLOR_INCOMPLETE,
                       IDC_TPRINT_COLOR_BOOKMARK, IDC_TPRINT_COLOR_HF})
  {
    InvalidateRect(GetDlgItem(_hwnd, id), nullptr, TRUE);
  }
}

void PrintTab::updatePageLayoutPill()
{
  SetDlgItemTextW(_hwnd, IDC_TPRINT_PAGE_LAYOUT_PILL, makePageLayoutPill(_page).c_str());
}

void PrintTab::adoptPageSettings(const fview::SheetLayout& page,
                                 const fview::PrinterSettings& printer)
{
  _page.margins     = page.margins;
  _page.size        = page.size;
  _page.orientation = page.orientation;
  _printer.source   = printer.source;
  updatePageLayoutPill();
  // The margins moved, so the page bands did: the preview is drawn from _page and would
  // otherwise keep showing the layout the user just replaced.
  updatePreview();
}

void PrintTab::adoptColors(const fview::style::Appearance::Page& colors)
{
  // Ink only -- elements and strengths -- as fview::adoptColors() copies it: the fonts are
  // this tab's, and a scheme never carries any.
  _ink.body.elements      = colors.body.elements;
  _ink.body.layers        = colors.body.layers;
  _ink.furniture.elements = colors.furniture.elements;
  _ink.furniture.layers   = colors.furniture.layers;
  refreshElementRows();
  refreshHeaderFooterRow();
  updatePreview();
}

void PrintTab::refreshHeaderFooterRow()
{
  CheckDlgButton(_hwnd, IDC_TPRINT_BOLD_HF,
                 (BOLD_WEIGHT <= _ink.furniture.font.weight) ? BST_CHECKED : BST_UNCHECKED);
  CheckDlgButton(_hwnd, IDC_TPRINT_ITALIC_HF,
                 _ink.furniture.font.italic ? BST_CHECKED : BST_UNCHECKED);
  InvalidateRect(GetDlgItem(_hwnd, IDC_TPRINT_COLOR_HF), nullptr, TRUE);
}

void PrintTab::updateHeaderFooterEnabled()
{
  const bool hdrOn{IsDlgButtonChecked(_hwnd, IDC_TPRINT_SHOW_HEADER) == BST_CHECKED};
  EnableWindow(GetDlgItem(_hwnd, IDC_TPRINT_HEADER_TEXT),         hdrOn);
  EnableWindow(GetDlgItem(_hwnd, IDC_TPRINT_HEADER_PLACEHOLDERS), hdrOn);

  const bool ftrOn{IsDlgButtonChecked(_hwnd, IDC_TPRINT_SHOW_FOOTER) == BST_CHECKED};
  EnableWindow(GetDlgItem(_hwnd, IDC_TPRINT_FOOTER_TEXT),         ftrOn);
  EnableWindow(GetDlgItem(_hwnd, IDC_TPRINT_FOOTER_PLACEHOLDERS), ftrOn);
}

void PrintTab::updatePreview()
{
  InvalidateRect(GetDlgItem(_hwnd, IDC_TPRINT_PREVIEW), nullptr, TRUE);
}

void PrintTab::onChooseHfFont()
{
  LOGFONTW lf{toChooseFontLogFont(_ink.furniture.font)};

  CHOOSEFONTW cf{};
  cf.lStructSize = sizeof(cf);
  cf.hwndOwner   = _hwnd;
  cf.lpLogFont   = &lf;
  // No CF_EFFECTS. The colour lives on the header/footer patch in the element grid, where
  // it can be found — and where the other five already are.
  // Offering it here as well would be two editors for one value, which is the arrangement
  // this tab has been removing everywhere else.
  cf.Flags       = CF_SCREENFONTS | CF_INITTOLOGFONTSTRUCT;

  if (!ChooseFontW(&cf)) { return; }

  // The DirectWrite FAMILY, not the GDI face: FontSpec is family + weight + italic, which
  // is DirectWrite's model, so a style-specific face name never belonged in that field.
  // See guiwin32/FontResolve.h.
  _ink.furniture.font.family = familyFromLogFont(lf);
  _ink.furniture.font.size   = chosenPoints(cf);
  _ink.furniture.font.weight = lf.lfWeight;
  _ink.furniture.font.italic = lf.lfItalic != 0;
  // color intentionally not read — it is the grid's, not the font dialog's

  updateHfFontPill();
  // Bold and italic are a second view of what was just chosen, so the row has to follow.
  refreshHeaderFooterRow();
  updatePreview();
}

void PrintTab::onChooseBodyFont()
{
  // Open on what Body text prints as: the surface family and size, the Text element's
  // emphasis. The same shape as DisplayTab::onChooseFont().
  fview::style::FontSpec shown{_ink.body.font};
  shown.weight = bodyEl(El::Text).bold ? BOLD_WEIGHT : NORMAL_WEIGHT;
  shown.italic = bodyEl(El::Text).italic;
  LOGFONTW lf{toChooseFontLogFont(shown)};

  CHOOSEFONTW cf{};
  cf.lStructSize = sizeof(cf);
  cf.hwndOwner   = _hwnd;
  cf.lpLogFont   = &lf;
  // No CF_EFFECTS: body font color comes from element table, not ChooseFont
  cf.Flags       = CF_SCREENFONTS | CF_INITTOLOGFONTSTRUCT;

  if (!ChooseFontW(&cf)) { return; }

  // Family and size to the surface; bold and italic to the Text element: Body text is
  // the base element. Written into the FontSpec instead, emphasis would show on no checkbox
  // and no checkbox could remove it. The font is pinned to 400 and
  // upright so the element is the only place it lives -- which also leaves the pill showing
  // family and size, as on Linux.
  _ink.body.font.family = familyFromLogFont(lf);  // family, not face — see above
  _ink.body.font.size   = chosenPoints(cf);
  _ink.body.font.weight = NORMAL_WEIGHT;
  _ink.body.font.italic = false;
  bodyEl(El::Text).bold   = BOLD_WEIGHT <= lf.lfWeight;
  bodyEl(El::Text).italic = lf.lfItalic != 0;
  // color intentionally not read — stays per-element

  updateBodyFontPill();
  // Every row, not only Body text's: the others print with Text's emphasis ORed in.
  refreshElementRows();
  updatePreview();
}

void PrintTab::onPageSetup()
{
  // Asked for, not run here. This tab used to open PageSetupDlg itself, keep the margins,
  // and drop the page attributes into two display-only strings that died with the dialog --
  // which is how the pill could say Landscape while the printer kept printing portrait.
  // MainWindow owns the session DEVMODE and persists the result; adoptPageSettings() then
  // brings it back into _page so OK cannot overwrite it.
  if (_pageSetupCallback)
  {
    _pageSetupCallback();
  }
}

void PrintTab::onPrintTestPage()
{
  // The working copies, not the saved settings: the point of the test page is the tune loop — change a
  // margin, print, look, adjust — and a page printed from the saved copy would ignore the
  // very edit that prompted it. This is what Linux does for the same reason, and it works
  // here whether or not OK has been pressed.
  //
  // Harvest first. Claiming to print "what the dialog currently holds" and then reading a
  // copy that five controls never wrote to is how this shipped printing a header with no
  // {CENTER}/{RIGHT} sections while the dialog showed them.
  collectFromControls();
  if (!printTestPage(_hwnd, _page, _ink, _printer, _titles))
  {
    SPDLOG_INFO("PrintTab: test page not printed (cancelled or failed)");
  }
}

void PrintTab::onChooseColor(int swatchCtrlId)
{
  std::string& colorRef{colorForSwatch(swatchCtrlId)};

  static COLORREF customColors[16]{};
  CHOOSECOLORW cc{};
  cc.lStructSize  = sizeof(cc);
  cc.hwndOwner    = _hwnd;
  cc.rgbResult    = hexToColorRef(colorRef);
  cc.lpCustColors = customColors;
  cc.Flags        = CC_FULLOPEN | CC_RGBINIT;

  if (!ChooseColorW(&cc)) { return; }

  colorRef = colorRefToHex(cc.rgbResult);
  InvalidateRect(GetDlgItem(_hwnd, swatchCtrlId), nullptr, TRUE);
  updatePreview();
}

void PrintTab::onPlaceholderMenu(int btnCtrlId)
{
  const int editCtrlId{(btnCtrlId == IDC_TPRINT_HEADER_PLACEHOLDERS)
                       ? IDC_TPRINT_HEADER_TEXT
                       : IDC_TPRINT_FOOTER_TEXT};
  HWND hEdit{GetDlgItem(_hwnd, editCtrlId)};

  // The menu offers the markers themselves, not names for them. This was settled when the
  // Qt menu was built and it is the same reasoning as the swatch faces carrying #RRGGBB:
  // what goes into the field is what the entry says, so nothing has to be learnt about the
  // mapping. "Center section" also read as a section that centres its text, which is not
  // what {CENTER} does — it marks where the centre section begins.
  struct PlaceholderItem { UINT id; const wchar_t* token; };
  constexpr PlaceholderItem items[]{
    {1000, L"{LEFT}"},
    {1001, L"{CENTER}"},
    {1002, L"{RIGHT}"},
    {1003, L"{filename}"},
    {1004, L"{filepath}"},
    {1005, L"{directory}"},
    {1006, L"{date}"},
    {1007, L"{time}"},
    {1008, L"{page}"},
    {1009, L"{pages}"},
  };

  HMENU hMenu{CreatePopupMenu()};
  for (int i{0}; i < 3; ++i)
  {
    AppendMenuW(hMenu, MF_STRING, items[i].id, items[i].token);
  }
  AppendMenuW(hMenu, MF_SEPARATOR, 0, nullptr);
  for (int i{3}; i < 10; ++i)
  {
    AppendMenuW(hMenu, MF_STRING, items[i].id, items[i].token);
  }

  RECT btnRc;
  GetWindowRect(GetDlgItem(_hwnd, btnCtrlId), &btnRc);
  const int sel{TrackPopupMenu(hMenu,
                               TPM_RETURNCMD | TPM_RIGHTBUTTON,
                               btnRc.left, btnRc.bottom, 0, _hwnd, nullptr)};
  DestroyMenu(hMenu);

  if (sel < 1000 || sel > 1009) { return; }

  const std::wstring token{items[sel - 1000].token};

  // Smart insertion: if cursor is inside a {placeholder}, move insertion point
  // to just after the closing } so we don't split an existing token.
  DWORD selStart{};
  SendMessageW(hEdit, EM_GETSEL, reinterpret_cast<WPARAM>(&selStart), 0);

  DWORD insertPos{selStart};
  const int textLen{GetWindowTextLengthW(hEdit)};
  if (0 < textLen && 0 < selStart)
  {
    std::wstring text(static_cast<size_t>(textLen), L'\0');
    GetWindowTextW(hEdit, text.data(), textLen + 1);

    // Scan leftward for { or }
    size_t i{selStart};
    while (0 < i)
    {
      --i;
      if (text[i] == L'{')
      {
        // Inside a placeholder — scan right for the closing }
        const size_t close{text.find(L'}', i)};
        if (close != std::wstring::npos)
        {
          insertPos = static_cast<DWORD>(close + 1);
        }
        break;
      }
      if (text[i] == L'}')
      {
        break;  // Already outside; insert at cursor
      }
    }
  }

  SendMessageW(hEdit, EM_SETSEL, insertPos, insertPos);
  SendMessageW(hEdit, EM_REPLACESEL, TRUE,
               reinterpret_cast<LPARAM>(token.c_str()));
}

std::string& PrintTab::colorForSwatch(int ctrlId)
{
  switch (ctrlId)
  {
  case IDC_TPRINT_COLOR_BODY:       return bodyEl(El::Text).foreground;
  case IDC_TPRINT_COLOR_TITLE:      return bodyEl(El::Title).foreground;
  case IDC_TPRINT_COLOR_ERROR:      return bodyEl(El::Error).foreground;
  case IDC_TPRINT_COLOR_INCOMPLETE: return bodyEl(El::Incomplete).foreground;
  case IDC_TPRINT_COLOR_BOOKMARK:   return bodyEl(El::Bookmark).foreground;
  case IDC_TPRINT_COLOR_HF:         return styleFor(_ink.furniture, El::Text).foreground;
  default:                          return bodyEl(El::Text).foreground;
  }
}

std::pair<bool, bool> PrintTab::emphasisForSwatch(int ctrlId) const
{
  // The only row whose emphasis is the font's own rather than an override beside it.
  if (ctrlId == IDC_TPRINT_COLOR_HF)
  {
    return {BOLD_WEIGHT <= _ink.furniture.font.weight, _ink.furniture.font.italic};
  }

  // Body rows resolve through fview::elementStyle() -- the function the preview and the
  // printed page use -- not the row's own flags. Those flags are only the override; read
  // alone, a bold Body text would leave every other patch regular.
  El element{El::Text};
  switch (ctrlId)
  {
  case IDC_TPRINT_COLOR_TITLE:      element = El::Title;      break;
  case IDC_TPRINT_COLOR_ERROR:      element = El::Error;      break;
  case IDC_TPRINT_COLOR_INCOMPLETE: element = El::Incomplete; break;
  case IDC_TPRINT_COLOR_BOOKMARK:   element = El::Bookmark;   break;
  default:                          break;
  }
  const fview::PrintRunStyle run{fview::elementStyle(_ink.body, element)};
  return {run.bold, run.italic};
}

void PrintTab::drawSwatch(DRAWITEMSTRUCT* dis)
{
  // **Ink on paper, not a block of colour**. A printed element
  // is coloured text on a white sheet, so the patch is that: the #RRGGBB drawn in the
  // colour it names, in the element's own bold and italic, on white. A solid fill showed an
  // appearance the printer never produces — and on a page whose whole point is that nothing
  // is drawn white-on-white, a filled patch is the one thing on the tab that lies about
  // what will come out.
  //
  // This is the half of the Display tab's patch that carries over. The other half does not:
  // there, compose() resolves a foreground against a background and enforces contrast.
  // There is no composition here — PrintSettings is a flat set of colours with no layering,
  // and the background is the paper — so the value drawn is the value stored.
  const int ctrlId{static_cast<int>(dis->CtlID)};
  const std::string& hex{colorForSwatch(ctrlId)};
  const auto [bold, italic]{emphasisForSwatch(ctrlId)};

  FillRect(dis->hDC, &dis->rcItem,
           static_cast<HBRUSH>(GetStockObject(WHITE_BRUSH)));

  std::wstring face{fview::m2w(hex)};
  for (wchar_t& ch : face) { ch = static_cast<wchar_t>(towupper(ch)); }

  const int savedBk{SetBkMode(dis->hDC, TRANSPARENT)};
  const COLORREF savedText{SetTextColor(dis->hDC, hexToColorRef(hex))};
  HFONT faceFont{makeSwatchFont(_hwnd, bold, italic)};
  HFONT oldFont{static_cast<HFONT>(SelectObject(dis->hDC, faceFont))};
  RECT textRect{dis->rcItem};
  DrawTextW(dis->hDC, face.c_str(), -1, &textRect,
            DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
  SelectObject(dis->hDC, oldFont);
  DeleteObject(faceFont);
  SetTextColor(dis->hDC, savedText);
  SetBkMode(dis->hDC, savedBk);

  // Focus goes on the border in the element's own colour, as on the Display tab. A tint
  // over the face would change the very colour the patch exists to report.
  HPEN pen{CreatePen(PS_SOLID, 1,
                     (dis->itemState & ODS_FOCUS) ? hexToColorRef(hex)
                                                  : RGB(128, 128, 128))};
  HPEN oldPen{static_cast<HPEN>(SelectObject(dis->hDC, pen))};
  HBRUSH oldBrush{static_cast<HBRUSH>(SelectObject(dis->hDC, GetStockObject(NULL_BRUSH)))};
  Rectangle(dis->hDC, dis->rcItem.left, dis->rcItem.top,
            dis->rcItem.right, dis->rcItem.bottom);
  SelectObject(dis->hDC, oldBrush);
  SelectObject(dis->hDC, oldPen);
  DeleteObject(pen);
}

namespace
{

/// The white margin around the preview's page, in 96-DPI design pixels (DpiScale::px).
constexpr int PAGE_INSET_96{6};

/// Fonts are never scaled below this, so a pathological panel size cannot ask for a 0 pt
/// font that GDI then renders at some default of its own choosing.
constexpr float MINIMUM_PREVIEW_POINTS{2.0F};

/// Shaved off the computed fit so the sample clears the edge. The furniture gap is derived
/// from the device's resolution rather than the font size, so it does not shrink with the
/// text and the fit is a close estimate rather than an exact one.
constexpr float FIT_SAFETY{0.97F};

/// The sample line's states, as a printed line's LineInformation. The page sample lists only
/// what prints, so error and incomplete are all there is to carry.
fview::LineInformation printInformation(const fview::SampleLine& line)
{
  fview::LineInformation information{};
  information.isErrorMessage = line.isError;
  information.isIncomplete   = line.isIncomplete;
  return information;
}

/// @brief How far the fonts must shrink for the whole sample to fit, never above 1.
/// @details Both axes are measured and the tighter wins. Height is usually binding, and it
///          is the one that matters: each sample line demonstrates a different element, so
///          a preview that drops the last lines has stopped showing the error, incomplete
///          and bookmark colours being edited. Width matters too — a clipped line hides the
///          right-hand columns — so the fit takes the smaller.
[[nodiscard]] float fitScale(const PrintElements& elements,
                             const fview::SampleDocument& document, SIZE area)
{
  size_t widestChars{document.title.size()};
  for (const fview::SampleLine& line : document.lines)
  {
    widestChars = std::max(widestChars, line.text.size());
  }

  const int neededWidth{static_cast<int>(widestChars) * elements.metrics.charWidthPx};
  const int neededHeight{elements.layout.headerHeightPx + elements.layout.titleHeightPx
                         + elements.layout.footerHeightPx
                         + static_cast<int>(document.lines.size())
                             * elements.metrics.bodyLineHeightPx};

  float scale{1.0F};
  if (0 < neededWidth)
  {
    scale = std::min(scale, static_cast<float>(area.cx) / static_cast<float>(neededWidth));
  }
  if (0 < neededHeight)
  {
    scale = std::min(scale, static_cast<float>(area.cy) / static_cast<float>(neededHeight));
  }
  return scale;
}

}  // namespace

void PrintTab::drawPreview(DRAWITEMSTRUCT* dis)
{
  const RECT& rc{dis->rcItem};
  HDC hdc{dis->hDC};

  FillRect(hdc, &rc, static_cast<HBRUSH>(GetStockObject(WHITE_BRUSH)));

  // The panel's DPI now, not the session's: PrintElements sizes its fonts from it, and the
  // inset scales with it.
  const DpiScale panel{DpiScale::of(dis->hwndItem)};
  const int inset{panel.px(PAGE_INSET_96)};
  const SIZE area{rc.right - rc.left - 2 * inset,
                  rc.bottom - rc.top - 2 * inset};
  if (area.cx <= 0 || area.cy <= 0)
  {
    return;
  }

  const fview::SampleDocument document{fview::sampleDocument(_ink.body, fview::SampleMedium::Page)};

  // Titles are the engine's, not the body's, so the sample's title travels as one — and
  // only when the user asked for titles, so the checkbox is self-demonstrating.
  PrintConfiguration config{};
  config.page = _page;
  config.appearance = _ink;
  config.inputPath = document.values.filePath;
  if (_page.showTitles)
  {
    config.titles.push_back(fview::Title{document.title});
  }

  // Two passes, deliberately. The first engine answers how big the sample comes out at the
  // configured font sizes; if it does not fit, the FONTS are scaled and a second engine is
  // built from them. Scaling the fonts rather than the resolution is what actually shrinks
  // the text: the font metrics take their dpi from the DC, so handing the engine a smaller
  // dpi would move the bands without moving the glyphs inside them.
  {
    const PrintElements probe{hdc, config, area, panel.dpi};
    if (const float scale{fitScale(probe, document, area) * FIT_SAFETY}; scale < 1.0F)
    {
      config.appearance.furniture.font.size =
        std::max(MINIMUM_PREVIEW_POINTS, _ink.furniture.font.size * scale);
      config.appearance.body.font.size =
        std::max(MINIMUM_PREVIEW_POINTS, _ink.body.font.size * scale);
    }
  }

  PrintElements elements{hdc, config, area, panel.dpi};
  // The sample's date and time, not the clock's. A print job stamps today, which is right
  // for paper; a preview that changes between openings makes a settings change look like a
  // content change, which is why StyleSample fixes them. The
  // file path already comes from the sample, through config.inputPath.
  elements.jobDate = fview::m2w(document.values.date);
  elements.jobTime = fview::m2w(document.values.time);

  // Production coordinates from here: the painters lay out from (0,0) of the print area,
  // so the origin moves to where the panel's page begins — the GDI counterpart of the Qt
  // preview's translate(area.topLeft()).
  POINT savedOrigin{};
  SetViewportOrgEx(hdc, rc.left + inset, rc.top + inset, &savedOrigin);

  // Called exactly as PrintJob calls them, unguarded: each painter already returns early
  // when its band has zero height, which is what showHeader/showFooter/showTitles resolve
  // to inside computePageLayout(). Guarding again here would be a second, divergent copy
  // of that decision. Placeholders expand through the real path too, so the preview shows
  // what will print rather than the raw {tokens} the old hand-drawn one displayed.
  elements.paintHeader(hdc, document.values.page, document.values.totalPages);
  elements.paintTitles(hdc);

  // Truncation is the layout's decision, not a number chosen here: linesPerPage falls out
  // of the panel's height, so a shorter panel simply shows fewer lines.
  const int linesPerPage{elements.layout.linesPerPage};
  for (size_t i{0}; i < document.lines.size(); ++i)
  {
    if (0 < linesPerPage && static_cast<int>(i) >= linesPerPage)
    {
      break;
    }
    const fview::SampleLine& line{document.lines[i]};
    const std::wstring text{fview::m2w(line.text)};
    const fview::FormattedLineWide wide{printInformation(line), text};
    elements.paintBodyLine(hdc, wide, static_cast<int>(i), line.isBookmarked);
  }

  elements.paintFooter(hdc, document.values.page, document.values.totalPages);
  elements.paintPrintAreaBox(hdc);

  SetViewportOrgEx(hdc, savedOrigin.x, savedOrigin.y, nullptr);

  // An accent marking where the sample's page sits. Without it the preview floats on the
  // dialog background with no edge, which reads as unfinished rather than as a page.
  FrameRect(hdc, &rc, static_cast<HBRUSH>(GetStockObject(GRAY_BRUSH)));
}

void PrintTab::collectFromControls()
{
  if (_loading)
  {
    // Half the controls still hold nothing; harvesting now would overwrite the values
    // the other half is about to be filled from. See PrintTab.h.
    return;
  }


  char spacingBuf[32]{};
  GetDlgItemTextA(_hwnd, IDC_TPRINT_LINE_SPACING, spacingBuf, sizeof(spacingBuf));
  float spacing{1.0f};
  try { spacing = std::stof(spacingBuf); } catch (...) {}
  // 0.5 like the Display tab and like Qt: a font with heavy internal leading cannot be
  // tightened otherwise.
  _ink.body.lineSpacing = std::clamp(spacing, 0.5f, 3.0f);

  wchar_t buf[512];
  GetDlgItemTextW(_hwnd, IDC_TPRINT_HEADER_TEXT, buf, 512);
  _page.header.text = fview::w2m(std::wstring{buf});

  GetDlgItemTextW(_hwnd, IDC_TPRINT_FOOTER_TEXT, buf, 512);
  _page.footer.text = fview::w2m(std::wstring{buf});

  _page.header.show = IsDlgButtonChecked(_hwnd, IDC_TPRINT_SHOW_HEADER) == BST_CHECKED;
  _page.footer.show = IsDlgButtonChecked(_hwnd, IDC_TPRINT_SHOW_FOOTER) == BST_CHECKED;
  _page.showTitles = IsDlgButtonChecked(_hwnd, IDC_TPRINT_SHOW_TITLES) == BST_CHECKED;
  _page.showPrintAreaBox =
    IsDlgButtonChecked(_hwnd, IDC_TPRINT_SHOW_PRINT_AREA) == BST_CHECKED;
}

void PrintTab::applySettings(fview::Settings& settings)
{
  // Harvest here too rather than trusting every handler: this is the path that decides
  // what gets saved, so it should not depend on a control someone forgets to wire.
  collectFromControls();
  settings.layout.page = _page;
  settings.appearance.page = _ink;
  settings.printer = _printer;
}

INT_PTR CALLBACK PrintTab::dlgProc(HWND hDlg, UINT msg, WPARAM wp, LPARAM lp)
{
  if (msg == WM_INITDIALOG)
  {
    SetWindowLongPtr(hDlg, DWLP_USER, lp);
    return TRUE;
  }

  auto* tab{reinterpret_cast<PrintTab*>(
    GetWindowLongPtr(hDlg, DWLP_USER))};
  if (!tab) { return FALSE; }
  return tab->handleMessage(msg, wp, lp);
}

INT_PTR PrintTab::handleMessage(UINT msg, WPARAM wp, LPARAM lp)
{
  switch (msg)
  {
  case WM_COMMAND:
  {
    const int id{LOWORD(wp)};
    const int code{HIWORD(wp)};

    switch (id)
    {
    case IDC_TPRINT_HF_CHOOSE:
      if (code == BN_CLICKED) { onChooseHfFont(); return TRUE; }
      break;
    case IDC_TPRINT_BODY_CHOOSE:
      if (code == BN_CLICKED) { onChooseBodyFont(); return TRUE; }
      break;
    case IDC_TPRINT_PAGE_SETUP:
      if (code == BN_CLICKED) { onPageSetup(); return TRUE; }
      break;

    case IDC_TPRINT_TEST_PAGE:
      if (code == BN_CLICKED) { onPrintTestPage(); return TRUE; }
      break;
    case IDC_TPRINT_HEADER_PLACEHOLDERS:
      if (code == BN_CLICKED) { onPlaceholderMenu(id); return TRUE; }
      break;
    case IDC_TPRINT_FOOTER_PLACEHOLDERS:
      if (code == BN_CLICKED) { onPlaceholderMenu(id); return TRUE; }
      break;
    case IDC_TPRINT_SHOW_TITLES:
    case IDC_TPRINT_SHOW_PRINT_AREA:
      if (code == BN_CLICKED) { collectFromControls(); updatePreview(); return TRUE; }
      break;
    case IDC_TPRINT_SHOW_HEADER:
    case IDC_TPRINT_SHOW_FOOTER:
      if (code == BN_CLICKED)
      {
        collectFromControls();
        updateHeaderFooterEnabled();
        updatePreview();
        return TRUE;
      }
      break;
    case IDC_TPRINT_HEADER_TEXT:
    case IDC_TPRINT_FOOTER_TEXT:
      if (code == EN_CHANGE) { collectFromControls(); updatePreview(); return TRUE; }
      break;
    case IDC_TPRINT_LINE_SPACING:
      // Had no handler at all, so the preview never reflected a spacing change either —
      // and spacing sets the body line height, which is what linesPerPage divides by.
      if (code == EN_CHANGE) { collectFromControls(); updatePreview(); return TRUE; }
      break;
    default:
      if (code == BN_CLICKED && isPrintSwatch(id))
      {
        onChooseColor(id);
        return TRUE;
      }
      // Bold/Italic checkbox toggled — sync to the working copy and refresh preview
      if (code == BN_CLICKED)
      {
        const bool checked{IsDlgButtonChecked(_hwnd, id) == BST_CHECKED};
        // Any click repaints every patch (repaintSwatches() says why): Body text's emphasis
        // reaches all five body rows, so repainting only the clicked row's patch left the
        // other four showing the emphasis they had before it.
        bool handled{true};
        switch (id)
        {
        case IDC_TPRINT_BOLD_BODY:         bodyEl(El::Text).bold         = checked; break;
        case IDC_TPRINT_ITALIC_BODY:       bodyEl(El::Text).italic       = checked; break;
        case IDC_TPRINT_BOLD_TITLE:        bodyEl(El::Title).bold        = checked; break;
        case IDC_TPRINT_ITALIC_TITLE:      bodyEl(El::Title).italic      = checked; break;
        case IDC_TPRINT_BOLD_ERROR:        bodyEl(El::Error).bold        = checked; break;
        case IDC_TPRINT_ITALIC_ERROR:      bodyEl(El::Error).italic      = checked; break;
        case IDC_TPRINT_BOLD_INCOMPLETE:   bodyEl(El::Incomplete).bold   = checked; break;
        case IDC_TPRINT_ITALIC_INCOMPLETE: bodyEl(El::Incomplete).italic = checked; break;
        case IDC_TPRINT_BOLD_BOOKMARK:     bodyEl(El::Bookmark).bold     = checked; break;
        case IDC_TPRINT_ITALIC_BOOKMARK:   bodyEl(El::Bookmark).italic   = checked; break;
        // Header/footer writes the FONT, which the font dialog also writes. A click is a
        // deliberate choice, so collapsing an unusual weight to 400/700 here is fine; doing
        // it on load would not be, which is why initControls only reads.
        case IDC_TPRINT_BOLD_HF:
          _ink.furniture.font.weight = checked ? BOLD_WEIGHT : NORMAL_WEIGHT;
          updateHfFontPill();
          break;
        case IDC_TPRINT_ITALIC_HF:
          _ink.furniture.font.italic = checked;
          updateHfFontPill();
          break;
        default: handled = false; break;
        }
        if (handled)
        {
          repaintSwatches();
        }
        updatePreview();
        return TRUE;
      }
      break;
    }
    break;
  }

  case WM_NOTIFY:
  {
    auto* hdr{reinterpret_cast<NMHDR*>(lp)};
    if (hdr->idFrom == IDC_TPRINT_LINE_SPACING_SPIN && hdr->code == UDN_DELTAPOS)
    {
      auto* nm{reinterpret_cast<NMUPDOWN*>(lp)};
      char buf[32]{};
      GetDlgItemTextA(_hwnd, IDC_TPRINT_LINE_SPACING, buf, sizeof(buf));
      float val{1.0f};
      try { val = std::stof(buf); } catch (...) {}
      // 0.05 steps over 0.5 to 3.0, as on the Display tab. THIS is the range the user meets:
      // the control has no UDS_SETBUDDYINT, so the text written here is the value, and the
      // 1.0 floor that used to live on this line contradicted collectFromControls()' 0.5 —
      // the tab accepted a tighter spacing typed in but refused to spin down to it.
      val += (0 < nm->iDelta ? 0.05f : -0.05f);
      val = std::clamp(val, 0.5f, 3.0f);
      val = std::round(val * 100.0f) / 100.0f;  // avoid float drift (1.2 + 0.05 = 1.2500001)
      snprintf(buf, sizeof(buf), "%.2f", static_cast<double>(val));
      SetDlgItemTextA(_hwnd, IDC_TPRINT_LINE_SPACING, buf);
      collectFromControls();
      updatePreview();
      return TRUE;
    }
    break;
  }

  case WM_DRAWITEM:
  {
    auto* dis{reinterpret_cast<DRAWITEMSTRUCT*>(lp)};
    const int id{static_cast<int>(dis->CtlID)};

    if (isPrintSwatch(id))
    {
      drawSwatch(dis);
      return TRUE;
    }
    if (id == IDC_TPRINT_PREVIEW)
    {
      drawPreview(dis);
      return TRUE;
    }
    break;
  }
  }
  return FALSE;
}

