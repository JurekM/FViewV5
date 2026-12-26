// DisplayTab.cpp
#include "DisplayTab.h"
#include "DialogFonts.h"
#include "DpiScale.h"
#include "FontResolve.h"
#include <tuple>
#include <StyleSample.h>    // common — the one sample document both previews show
#include <TextConvert.h>    // common — the sample is UTF-8, this renderer UTF-16
#include "rendering/FormattedDataWide.h"
#include <StyleComposer.h>  // common — compose(), the one definition of a line's look
#include "resource.h"
#include "Helpers.h"
#include "Utilities.h"
#include <commdlg.h>
#include <commctrl.h>
#include <spdlog/spdlog.h>
#include <algorithm>
#include <format>
#include <stdexcept>

// ─── Local helpers ────────────────────────────────────────────────────────────

using fview::style::ElementId;

namespace
{

/// The display order of the element rows. **Dialog data, deliberately not model data**:
/// ElementId means identity and indexes ElementTable, the alpha array and StateSet, so
/// carrying a cosmetic order there would make a presentation change a model edit. Mirrors
/// guilinux/SettingsDialog.cpp's array of the same name, so the two tabs read alike.
constexpr std::array<ElementId, fview::style::ELEMENT_COUNT> ROW_ORDER{
  ElementId::Text,
  ElementId::CurrentLine,
  ElementId::Bookmark,
  ElementId::SearchMatch,
  ElementId::SearchMatchActive,
  ElementId::Selection,
  ElementId::Title,
  ElementId::Incomplete,
  ElementId::Error};

/// @brief Every element appears in ROW_ORDER exactly once.
/// @details guiwin32/ is not compiled into fviewTests, so this cannot be a unit test; a
///          static_assert gives the same no-silent-omission guarantee at compile time.
///          Catches an element left out and one listed twice.
///
///          This is the check whose absence stranded "gutter" here. The old list was six
///          hardcoded strings against a model of eight elements, and one of the six named
///          an element that had been deleted: elementFromName() returned nullopt, that row
///          was skipped on load AND on save, and it sat showing seed values while quietly
///          discarding every edit. Nothing failed, which is why it survived.
constexpr bool rowOrderCoversEveryElement()
{
  std::array<bool, fview::style::ELEMENT_COUNT> seen{};
  for (const ElementId element : ROW_ORDER)
  {
    const size_t index{static_cast<size_t>(element)};
    if (seen.size() <= index || seen[index])
    {
      return false;
    }
    seen[index] = true;
  }
  for (const bool wasSeen : seen)
  {
    if (!wasSeen)
    {
      return false;
    }
  }
  return true;
}
static_assert(rowOrderCoversEveryElement(),
              "ROW_ORDER must list every ElementId exactly once");

/// @brief Row index of @p element, for reading the working arrays by identity.
constexpr size_t rowOf(ElementId element)
{
  for (size_t row{0}; row < ROW_ORDER.size(); ++row)
  {
    if (ROW_ORDER[row] == element)
    {
      return row;
    }
  }
  return 0;  // unreachable: the static_assert above proves every element is present
}

/// @brief Is @p ctrlId one of the foreground swatches?
bool isForegroundSwatch(int ctrlId)
{
  return IDC_TDISPLAY_FG_BASE <= ctrlId
         && ctrlId < IDC_TDISPLAY_FG_BASE + static_cast<int>(fview::style::ELEMENT_COUNT);
}

/// @brief Is @p ctrlId any swatch, foreground or background?
/// @details Bounded by ELEMENT_COUNT rather than by a named last element, so a row added
///          to ROW_ORDER is handled without anyone remembering to widen a range check.
bool isSwatch(int ctrlId)
{
  return isForegroundSwatch(ctrlId)
         || (IDC_TDISPLAY_BG_BASE <= ctrlId
             && ctrlId < IDC_TDISPLAY_BG_BASE + static_cast<int>(fview::style::ELEMENT_COUNT));
}

/// @brief Total size of the fabricated sample file, for the scroll model's bounds.
uint64_t sampleFileSize(const fview::SampleDocument& document)
{
  const std::vector<fview::SampleLineOffsets> offsets{fview::sampleLineOffsets(document)};
  return offsets.empty() ? 0 : offsets.back().nextOffset;
}

/// @brief Search-match highlights for the sample's match rows.
/// @details A span row's span covers its two hex cells (SAMPLE_SPAN_COLUMNS), so the numbers
///          sit in the colours they describe and the description stays on the line's own. An
///          ACTIVE match sets only isActive, because applySpan() clears the inactive bit where
///          the two overlap and a row carrying both would preview an appearance no rendered
///          line ever has. The sample is ASCII, so its columns are the same in UTF-16.
std::vector<fview::MatchHighlight> previewHighlights(const fview::SampleDocument& document)
{
  const std::vector<fview::SampleLineOffsets> offsets{fview::sampleLineOffsets(document)};
  std::vector<fview::MatchHighlight> highlights;
  for (size_t i{0}; i < document.lines.size() && i < offsets.size(); ++i)
  {
    const fview::SampleLine& line{document.lines[i]};
    if (!line.isSearchMatch && !line.isActiveSearchMatch)
    {
      continue;
    }
    highlights.push_back(fview::MatchHighlight{
      .lineOffset = offsets[i].fileOffset, .wcharStart = 0,
      .wcharLength = fview::SAMPLE_SPAN_COLUMNS, .isActive = line.isActiveSearchMatch});
  }
  return highlights;
}

/// @brief fview::RgbColor as a GDI COLORREF.
COLORREF toColorRef(fview::RgbColor colour)
{
  return RGB(colour.red, colour.green, colour.blue);
}

/// @brief The states a row's sample is composed from — dialog data, not a model rule.
/// @details Text composes bare, since compose() already starts from the text element.
///          An active search match sets only its own bit: applySpan() clears the inactive
///          bit where spans overlap, so setting both would preview an appearance no
///          rendered line ever has. Mirrors guilinux/SettingsDialog.cpp's function of the
///          same name.
fview::style::StateSet sampleStatesFor(ElementId element)
{
  fview::style::StateSet states;
  switch (element)
  {
  case ElementId::Text:              break;
  case ElementId::Error:             states.set(static_cast<size_t>(ElementId::Error)); break;
  case ElementId::Incomplete:        states.set(static_cast<size_t>(ElementId::Incomplete)); break;
  case ElementId::Title:             states.set(static_cast<size_t>(ElementId::Title)); break;
  case ElementId::Bookmark:          states.set(static_cast<size_t>(ElementId::Bookmark)); break;
  case ElementId::SearchMatch:       states.set(static_cast<size_t>(ElementId::SearchMatch)); break;
  case ElementId::SearchMatchActive: states.set(static_cast<size_t>(ElementId::SearchMatchActive)); break;
  case ElementId::CurrentLine:       states.set(static_cast<size_t>(ElementId::CurrentLine)); break;
  case ElementId::Selection:         states.set(static_cast<size_t>(ElementId::Selection)); break;
  case ElementId::Count:             break;  // not an element; never reaches a row
  }
  return states;
}

/// @brief Is @p ctrlId one of the bold checkboxes? Bounded by ELEMENT_COUNT, like the
///        swatch predicates, so a new row is covered without widening a range by hand.
bool isBoldCheck(int ctrlId)
{
  return IDC_TDISPLAY_BOLD_BASE <= ctrlId
         && ctrlId < IDC_TDISPLAY_BOLD_BASE + static_cast<int>(fview::style::ELEMENT_COUNT);
}

/// @brief Is @p ctrlId one of the italic checkboxes?
bool isItalicCheck(int ctrlId)
{
  return IDC_TDISPLAY_ITALIC_BASE <= ctrlId
         && ctrlId < IDC_TDISPLAY_ITALIC_BASE + static_cast<int>(fview::style::ELEMENT_COUNT);
}

/// The label each row carries. Mirrors the Qt tab's wording exactly — the two dialogs
/// describe the same elements and should name them the same way.
const wchar_t* rowLabel(ElementId element)
{
  switch (element)
  {
  case ElementId::Text:              return L"Text";
  case ElementId::CurrentLine:       return L"Current line";
  case ElementId::Bookmark:          return L"Bookmark";
  case ElementId::SearchMatch:       return L"Search match";
  case ElementId::SearchMatchActive: return L"Active search match";
  case ElementId::Title:             return L"Title";
  case ElementId::Incomplete:        return L"Incomplete line";
  case ElementId::Error:             return L"Error";
  case ElementId::Selection:         return L"Selection";
  case ElementId::Count:             break;  // not an element; never reaches a row
  }
  return L"";
}

COLORREF hexToColorRef(const std::string& hex)
{
  // Black fallback for invalid input (this tab edits the value, so red-as-error
  // would be misleading here). parseHexColor also can't throw on malformed hex
  // digits the way the previous std::stoi-based parser could.
  const auto rgb{
    fview::parseHexColor(hex).value_or(fview::RgbColor{.red = 0, .green = 0, .blue = 0})};
  return RGB(rgb.red, rgb.green, rgb.blue);
}

std::string colorRefToHex(COLORREF cr)
{
  return std::format("#{:02X}{:02X}{:02X}", GetRValue(cr), GetGValue(cr), GetBValue(cr));
}

LRESULT CALLBACK noTextChkProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp,
                               UINT_PTR /*subclassId*/, DWORD_PTR /*refData*/)
{
  switch (msg)
  {
  case WM_PAINT:
    DefSubclassProc(hwnd, msg, wp, lp);
    if (GetFocus() == hwnd)
    {
      HDC hdc{GetDC(hwnd)};
      RECT rect{};
      GetClientRect(hwnd, &rect);
      DrawFocusRect(hdc, &rect);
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

}  // namespace

// ─── DisplayTab ──────────────────────────────────────────────────────────────

void DisplayTab::create(HWND hParent, const fview::Settings& settings,
                        std::vector<fview::SchemeChoice> schemes)
{
  _schemes = std::move(schemes);
  _hwnd = CreateDialogParam(GetModuleHandle(nullptr),
                             MAKEINTRESOURCE(IDD_TAB_DISPLAY),
                             hParent, dlgProc,
                             reinterpret_cast<LPARAM>(this));
  initControls(settings);
}

void DisplayTab::initControls(const fview::Settings& settings)
{
  // Load font from the display surface. One font per surface, no per-element override:
  // the dialog has always said "Family and size shared by all elements".
  const fview::style::Surface& body{settings.appearance.display.body};
  _surface.font.family = body.font.family;
  _surface.font.size   = body.font.size;

  // Load layout options
  _lineSpacing   = settings.appearance.display.body.lineSpacing;
  _showHScrollBar = settings.layout.display.showHorizontalScrollBar;
  _showTitles     = settings.layout.display.showTitles;
  _showGutter     = settings.layout.display.showGutter;

  SetDlgItemTextA(_hwnd, IDC_TDISPLAY_LINE_SPACING, std::format("{:.2f}", _lineSpacing).c_str());

  // No UDM_SETBUDDY here, deliberately. The up-down carries UDS_AUTOBUDDY and
  // UDS_ALIGNRIGHT in the .rc, which bind it to the edit above and size it from that
  // edit at creation. Setting the buddy again re-runs the alignment and shrinks the
  // buddy a SECOND time, leaving the edit 10 DU short of where the resource says it
  // ends. The resource comment beside the control carries the rest of the contract.
  HWND hSpin{GetDlgItem(_hwnd, IDC_TDISPLAY_LINE_SPACING_SPIN)};
  // 0.5 to 3.0, matching Qt's spin box. The old floor of 1.0 made a font with heavy
  // internal leading impossible to tighten up, which is a real use rather than an edge.
  SendMessage(hSpin, UDM_SETRANGE, 0, MAKELPARAM(30, 5));

  CheckDlgButton(_hwnd, IDC_TDISPLAY_SHOW_HSCROLLBAR,
                 _showHScrollBar ? BST_CHECKED : BST_UNCHECKED);

  // The whole surface, not element by element: it is the model's own type, so there is
  // nothing to copy field-wise and nothing that can be forgotten in the copying.
  _surface = body;

  // Row labels come from the model's identity, not from the resource: a row's text and the
  // element it edits cannot then disagree.
  refreshEmphasisBoxes();
  for (size_t row{0}; row < ROW_ORDER.size(); ++row)
  {
    const int index{static_cast<int>(row)};
    SetDlgItemTextW(_hwnd, IDC_TDISPLAY_LABEL_BASE + index, rowLabel(ROW_ORDER[row]));
    SetWindowSubclass(GetDlgItem(_hwnd, IDC_TDISPLAY_BOLD_BASE + index),
                      noTextChkProc, 0, 0);
    SetWindowSubclass(GetDlgItem(_hwnd, IDC_TDISPLAY_ITALIC_BASE + index),
                      noTextChkProc, 0, 0);
  }

  CheckDlgButton(_hwnd, IDC_TDISPLAY_SHOW_TITLES,
                 _showTitles ? BST_CHECKED : BST_UNCHECKED);
  CheckDlgButton(_hwnd, IDC_TDISPLAY_SHOW_GUTTER,
                 _showGutter ? BST_CHECKED : BST_UNCHECKED);

  // The .rc lists its grid controls as BASE+n and this code addresses them the same way,
  // but nothing makes the resource and ROW_ORDER agree on HOW MANY. A row present in one
  // and missing from the other fails silently — the old "gutter" row is what that looks
  // like — so check it once, here, where the log will say so.
  for (size_t row{0}; row < ROW_ORDER.size(); ++row)
  {
    const int index{static_cast<int>(row)};
    if (!GetDlgItem(_hwnd, IDC_TDISPLAY_FG_BASE + index)
        || !GetDlgItem(_hwnd, IDC_TDISPLAY_BG_BASE + index)
        || !GetDlgItem(_hwnd, IDC_TDISPLAY_BOLD_BASE + index)
        || !GetDlgItem(_hwnd, IDC_TDISPLAY_ITALIC_BASE + index)
        || !GetDlgItem(_hwnd, IDC_TDISPLAY_LABEL_BASE + index))
    {
      SPDLOG_ERROR("DisplayTab: element row {} ({}) has no controls in IDD_TAB_DISPLAY — "
                   "the resource and ROW_ORDER disagree",
                   row, fview::style::nameOf(ROW_ORDER[row]));
    }
  }

  // The picker starts on its first entry, FView. It lists what can be loaded; it does not
  // say what the patches hold, so it never tries to guess which scheme they resemble.
  HWND picker{GetDlgItem(_hwnd, IDC_TDISPLAY_SCHEME)};
  for (const fview::SchemeChoice& choice : _schemes)
  {
    SendMessageW(picker, CB_ADDSTRING, 0,
                 reinterpret_cast<LPARAM>(fview::m2w(fview::schemeLabel(choice)).c_str()));
  }
  SendMessageW(picker, CB_SETCURSEL, 0, 0);

  updateFontPill();
  // Swatches repaint via WM_DRAWITEM; trigger preview
  InvalidateRect(GetDlgItem(_hwnd, IDC_TDISPLAY_PREVIEW), nullptr, TRUE);
}

void DisplayTab::refreshEmphasisBoxes()
{
  for (size_t row{0}; row < ROW_ORDER.size(); ++row)
  {
    const int index{static_cast<int>(row)};
    CheckDlgButton(_hwnd, IDC_TDISPLAY_BOLD_BASE + index,
                   styleFor(_surface, ROW_ORDER[row]).bold ? BST_CHECKED : BST_UNCHECKED);
    CheckDlgButton(_hwnd, IDC_TDISPLAY_ITALIC_BASE + index,
                   styleFor(_surface, ROW_ORDER[row]).italic ? BST_CHECKED : BST_UNCHECKED);
  }
}

void DisplayTab::adoptColors(const fview::style::Surface& colors)
{
  // Ink only, as fview::adoptColors() copies it: the font and spacing stay this tab's.
  _surface.elements = colors.elements;
  _surface.layers   = colors.layers;
  refreshEmphasisBoxes();
  repaintElementGrid();
  updatePreview();
}

void DisplayTab::onLoadScheme()
{
  const LRESULT selected{SendDlgItemMessageW(_hwnd, IDC_TDISPLAY_SCHEME, CB_GETCURSEL, 0, 0)};
  if (selected == CB_ERR || _schemes.size() <= static_cast<size_t>(selected) || !_loadScheme)
  {
    return;
  }
  _loadScheme(_schemes[static_cast<size_t>(selected)]);
}

void DisplayTab::updateFontPill()
{
  // The RESOLVED family, not the stored one: an empty family means "whatever the chain
  // finds", and a pill reading ", 10pt" tells the user nothing about what they will get.
  const std::wstring pill{fview::m2w(resolveFontFamily(_surface.font.family)) + L", "
    + std::to_wstring(static_cast<int>(_surface.font.size)) + L"pt"};
  SetDlgItemTextW(_hwnd, IDC_TDISPLAY_FONT_PILL, pill.c_str());
}

void DisplayTab::updatePreview()
{
  InvalidateRect(GetDlgItem(_hwnd, IDC_TDISPLAY_PREVIEW), nullptr, TRUE);
}

void DisplayTab::onChooseFont()
{
  // Pre-load with the Text element's current settings.
  const size_t textRow{rowOf(ElementId::Text)};
  fview::style::FontSpec shown{_surface.font};
  shown.weight = styleFor(_surface, ROW_ORDER[textRow]).bold ? FW_BOLD : FW_NORMAL;
  shown.italic = styleFor(_surface, ROW_ORDER[textRow]).italic;
  LOGFONTW lf{toChooseFontLogFont(shown)};
  const COLORREF cr{hexToColorRef(styleFor(_surface, ROW_ORDER[textRow]).foreground)};

  CHOOSEFONTW cf{};
  cf.lStructSize = sizeof(cf);
  cf.hwndOwner   = _hwnd;
  cf.lpLogFont   = &lf;
  cf.rgbColors   = cr;
  cf.Flags       = CF_SCREENFONTS | CF_EFFECTS | CF_INITTOLOGFONTSTRUCT;

  if (!ChooseFontW(&cf)) { return; }

  // Apply family + size → all elements (shared)
  // The DirectWrite FAMILY, not the GDI face ChooseFontW names. This renderer IS
  // DirectWrite, and it indexes families: storing "Copperplate Gothic Light" asked for a
  // family that does not exist and got a substitute -- while "Edwardian Script ITC", whose face and family names agree,
  // worked. See guiwin32/FontResolve.h.
  _surface.font.family = familyFromLogFont(lf);
  _surface.font.size   = chosenPoints(cf);

  // Apply colour + bold + italic to the Text element only.
  styleFor(_surface, ROW_ORDER[textRow]).foreground = colorRefToHex(cf.rgbColors);
  styleFor(_surface, ROW_ORDER[textRow]).bold     = 700 <= lf.lfWeight;
  styleFor(_surface, ROW_ORDER[textRow]).italic   = lf.lfItalic != 0;

  // Sync the Text row's checkboxes and repaint its patches. Text happens to be row 0
  // today; rowOf() says so rather than assuming it, because ROW_ORDER is presentation
  // data and may be reordered without anyone thinking about this function.
  const int textIndex{static_cast<int>(textRow)};
  CheckDlgButton(_hwnd, IDC_TDISPLAY_BOLD_BASE + textIndex,
                 styleFor(_surface, ROW_ORDER[textRow]).bold ? BST_CHECKED : BST_UNCHECKED);
  CheckDlgButton(_hwnd, IDC_TDISPLAY_ITALIC_BASE + textIndex,
                 styleFor(_surface, ROW_ORDER[textRow]).italic ? BST_CHECKED : BST_UNCHECKED);
  InvalidateRect(GetDlgItem(_hwnd, IDC_TDISPLAY_FG_BASE + textIndex), nullptr, TRUE);
  InvalidateRect(GetDlgItem(_hwnd, IDC_TDISPLAY_BG_BASE + textIndex), nullptr, TRUE);

  updateFontPill();
  updatePreview();
}

void DisplayTab::onChooseColor(int swatchCtrlId)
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
  // Repaint BOTH patches in the row, not just the clicked one. They are two views of one
  // composed result, so changing either changes both — the background moves the composed
  // foreground through enforceContrast(), and the foreground can move under the blend.
  repaintElementGrid();
  updatePreview();
}


void DisplayTab::repaintElementGrid()
{
  // EVERY row, not the one that changed. The patches show `compose()`'s output, and every
  // composition starts from Text: change Text's colours and the blended elements --
  // currentLine, searchMatch, searchMatchActive -- move with it, and enforceContrast()
  // re-decides against the new base for all of them. Repainting only the edited row left
  // the rest showing the previous base's answer.
  //
  // Whole grid rather than "Text repaints all, others repaint one": that rule would encode
  // which elements the composer happens to derive today, in a second place, where it would
  // rot the moment the composer changed. Ten owner-draw rects cost nothing -- which is why
  // this takes no row any more.
  for (size_t index{0}; index < fview::style::ELEMENT_COUNT; ++index)
  {
    const int offset{static_cast<int>(index)};
    InvalidateRect(GetDlgItem(_hwnd, IDC_TDISPLAY_FG_BASE + offset), nullptr, TRUE);
    InvalidateRect(GetDlgItem(_hwnd, IDC_TDISPLAY_BG_BASE + offset), nullptr, TRUE);
  }
}

std::string& DisplayTab::colorForSwatch(int ctrlId)
{
  if (isForegroundSwatch(ctrlId))
  {
    return styleFor(_surface,
                    ROW_ORDER[static_cast<size_t>(ctrlId - IDC_TDISPLAY_FG_BASE)]).foreground;
  }
  return styleFor(_surface,
                  ROW_ORDER[static_cast<size_t>(ctrlId - IDC_TDISPLAY_BG_BASE)]).background;
}

void DisplayTab::drawSwatch(DRAWITEMSTRUCT* dis)
{
  // **Painted from compose(), not from the stored fields.** The patch shows the ELEMENT as
  // it will actually render, which is not the same thing as the two hex values behind it:
  //   * compose() ends in enforceContrast(), so a foreground equal to its background is
  //     rendered as something readable. Painting the raw pair instead drew one flat block
  //     and hid the very problem the patch exists to reveal.
  //   * Current line carries an alpha in LayerSpec and tints rather than fills. Its stored
  //     colours are black on black; only composition turns that into the faint band a real
  //     current line gets. The raw pair rendered as black on black, which is not an
  //     appearance any line has ever had.
  //
  // The FACE TEXT stays the raw value this patch edits, so the two patches in a row remain
  // distinguishable and you can still read what you chose — which matters precisely because
  // the composed foreground may differ from it.
  const int ctrlId{static_cast<int>(dis->CtlID)};
  const bool isForeground{isForegroundSwatch(ctrlId)};
  const size_t row{static_cast<size_t>(
    ctrlId - (isForeground ? IDC_TDISPLAY_FG_BASE : IDC_TDISPLAY_BG_BASE))};
  const ElementId element{ROW_ORDER[row]};

  const fview::style::ResolvedStyle resolved{
    fview::style::compose(_surface, sampleStatesFor(element))};
  const COLORREF foreground{toColorRef(resolved.foreground)};
  const COLORREF background{toColorRef(resolved.background)};

  HBRUSH hBr{CreateSolidBrush(background)};
  FillRect(dis->hDC, &dis->rcItem, hBr);
  DeleteObject(hBr);

  const fview::style::ElementStyle& stored{styleFor(_surface, element)};
  const std::wstring hex{
    fview::m2w(isForeground ? stored.foreground : stored.background)};

  const int savedBk{SetBkMode(dis->hDC, TRANSPARENT)};
  const COLORREF savedText{SetTextColor(dis->hDC, foreground)};
  HFONT face{makeSwatchFont(_hwnd, resolved.bold, resolved.italic)};
  HFONT oldFace{static_cast<HFONT>(SelectObject(dis->hDC, face))};
  RECT textRect{dis->rcItem};
  DrawTextW(dis->hDC, hex.c_str(), -1, &textRect,
            DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
  SelectObject(dis->hDC, oldFace);
  DeleteObject(face);
  SetTextColor(dis->hDC, savedText);
  SetBkMode(dis->hDC, savedBk);

  // Focus goes on the border in the composed foreground — already contrast-checked against
  // this very background. A focus TINT would make the clicked patch stop matching its
  // partner, which reads as the two colours having diverged.
  HPEN pen{CreatePen(PS_SOLID, 1, (dis->itemState & ODS_FOCUS) ? foreground : RGB(128, 128, 128))};
  HPEN oldPen{static_cast<HPEN>(SelectObject(dis->hDC, pen))};
  HBRUSH oldBrush{static_cast<HBRUSH>(SelectObject(dis->hDC, GetStockObject(NULL_BRUSH)))};
  Rectangle(dis->hDC, dis->rcItem.left, dis->rcItem.top,
            dis->rcItem.right, dis->rcItem.bottom);
  SelectObject(dis->hDC, oldBrush);
  SelectObject(dis->hDC, oldPen);
  DeleteObject(pen);
}

bool DisplayTab::ensurePreviewResources(HDC hdc)
{
  if (!_d2dFactory)
  {
    if (FAILED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED,
                                 _d2dFactory.put())))
    {
      SPDLOG_ERROR("DisplayTab: no Direct2D factory; preview stays blank");
      return false;
    }
  }
  if (!_writeFactory)
  {
    if (FAILED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory),
                                   reinterpret_cast<IUnknown**>(_writeFactory.put()))))
    {
      SPDLOG_ERROR("DisplayTab: no DirectWrite factory; preview stays blank");
      return false;
    }
  }
  if (!_previewTarget)
  {
    // A DC target: created once, re-bound to the control's HDC on every WM_DRAWITEM.
    const D2D1_RENDER_TARGET_PROPERTIES props{D2D1::RenderTargetProperties(
      D2D1_RENDER_TARGET_TYPE_DEFAULT,
      D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_IGNORE),
      0.0F, 0.0F, D2D1_RENDER_TARGET_USAGE_GDI_COMPATIBLE)};
    if (FAILED(_d2dFactory->CreateDCRenderTarget(&props, _previewTarget.put())))
    {
      SPDLOG_ERROR("DisplayTab: no DC render target; preview stays blank");
      return false;
    }
  }
  if (!_previewCache)
  {
    _previewCache = std::make_unique<LineCache>();
    _previewView = std::make_unique<VirtualScrollView>(*_previewCache);
    // No HWND: this view owns no scrollbars, and updateVerticalScrollbar() returns early
    // on a null handle, so the shared render path needs no preview-specific branch.
    _previewView->initialize(nullptr);
  }
  (void)hdc;
  return true;
}

void DisplayTab::drawPreview(DRAWITEMSTRUCT* dis)
{
  const RECT& rect{dis->rcItem};
  if (!ensurePreviewResources(dis->hDC))
  {
    return;
  }

  // The preview control's DPI now, set where the target gets its surface -- as the main
  // window's renderer does.
  {
    const auto dpi{static_cast<float>(DpiScale::of(dis->hwndItem).dpi)};
    _previewTarget->SetDpi(dpi, dpi);
  }

  if (FAILED(_previewTarget->BindDC(dis->hDC, &rect)))
  {
    SPDLOG_WARN("DisplayTab: BindDC failed; preview not drawn this pass");
    return;
  }

  // Style rebuilt from the working surface each pass — that is what makes an edit show.
  // Appearance carries three surfaces; only display.body is edited here, and the preview
  // only reads that one.
  fview::style::Appearance appearance{};
  appearance.display.body = _surface;
  _previewStyle = std::make_unique<DisplayStyle>();
  _previewStyle->applySettings(appearance);
  _previewStyle->setLineSpacing(_lineSpacing);
  _previewStyle->createResources(*_previewTarget, *_writeFactory);

  // The shared document, its numbers read from the surface being edited, converted to the
  // wide types this renderer reads. Offsets are fabricated but consistent, which matters: the
  // cache looks lines up by offset.
  const fview::SampleDocument document{fview::sampleDocument(_surface, fview::SampleMedium::Display)};
  _previewCache->clear();
  if (auto wide{convertToWide(fview::sampleBlock(document))})
  {
    _previewCache->addBlock(wide);
  }

  const int width{rect.right - rect.left};
  const int height{rect.bottom - rect.top};
  // Pixels in, DIPs out -- the preview's view measures in DIPs, as the main window's does.
  const DpiScale previewScale{DpiScale::of(dis->hwndItem)};
  _previewView->resize(previewScale.dips(width), previewScale.dips(height));

  VirtualScrollView::LayoutConfig layout{};
  // The gutter as the window will draw it. It has no row in the grid, but its colours
  // derive from Text, which is on this page, and its switch sits just above. Forcing it off
  // would make the preview disagree with the window.
  layout.showGutter = _showGutter;
  layout.topMargin = 4.0F;
  _previewView->setLayout(layout);

  // Titles come from the sample document, so the checkbox shows what it does.
  _previewView->setTitles({fview::Title{document.title}}, _showTitles);
  _previewView->restart(L"", sampleFileSize(document), 0);

  // Bookmarks and the current line are states the sample carries, so the preview shows
  // them the way the view does rather than by tinting a row itself.
  _previewBookmarks.clear();
  _previewSelection.clear();
  const std::vector<fview::SampleLineOffsets> offsets{fview::sampleLineOffsets(document)};
  for (size_t i{0}; i < document.lines.size() && i < offsets.size(); ++i)
  {
    if (document.lines[i].isBookmarked)
    {
      _previewBookmarks.set(offsets[i].fileOffset);
    }
    if (document.lines[i].isCurrentLine)
    {
      _previewView->setCurrentLine(offsets[i].fileOffset);
    }
    // The selected row is drawn by the real path too: a selection over its hex cells.
    if (document.lines[i].isSelected)
    {
      _previewSelection.anchor = fview::SelectionPoint{.lineOffset = offsets[i].fileOffset, .charIndex = 0};
      _previewSelection.active = fview::SelectionPoint{.lineOffset = offsets[i].fileOffset,
                                                       .charIndex = fview::SAMPLE_SPAN_COLUMNS};
      _previewSelection.hasSelection = true;
    }
  }

  _previewTarget->BeginDraw();
  _previewTarget->SetTransform(D2D1::Matrix3x2F::Identity());
  (void)_previewView->render(*_previewTarget, *_previewStyle, _previewSelection,
                             _previewBookmarks, previewHighlights(document));
  if (FAILED(_previewTarget->EndDraw()))
  {
    // Device loss on a DC target: drop it and rebuild on the next repaint.
    _previewTarget.reset();
  }
}

void DisplayTab::applySettings(fview::Settings& settings) const
{
  char buf[32]{};
  GetDlgItemTextA(_hwnd, IDC_TDISPLAY_LINE_SPACING, buf, sizeof(buf));
  float spacing{1.2F};
  // NOLINTNEXTLINE(bugprone-empty-catch): text that is not a number keeps the value
  try { spacing = std::stof(buf); } catch (...) {}
  settings.appearance.display.body.lineSpacing = std::clamp(spacing, 0.5F, 3.0F);

  settings.layout.display.showHorizontalScrollBar =
    (IsDlgButtonChecked(_hwnd, IDC_TDISPLAY_SHOW_HSCROLLBAR) == BST_CHECKED);
  settings.layout.display.showTitles =
    (IsDlgButtonChecked(_hwnd, IDC_TDISPLAY_SHOW_TITLES) == BST_CHECKED);
  settings.layout.display.showGutter =
    (IsDlgButtonChecked(_hwnd, IDC_TDISPLAY_SHOW_GUTTER) == BST_CHECKED);

  // One assignment, font included. The old loop skipped any name the model did not know,
  // which read as defensive and was in fact the bug: "gutter" took that branch on every
  // save, so edits to that row were discarded in silence. There is no per-element path
  // left to skip, and no separate font copy either — _surface carries it.
  settings.appearance.display.body = _surface;
}

INT_PTR CALLBACK DisplayTab::dlgProc(HWND hDlg, UINT msg, WPARAM wp, LPARAM lp)
{
  if (msg == WM_INITDIALOG)
  {
    SetWindowLongPtr(hDlg, DWLP_USER, lp);
    return TRUE;
  }

  auto* tab{reinterpret_cast<DisplayTab*>(
    GetWindowLongPtr(hDlg, DWLP_USER))};
  if (!tab) { return FALSE; }
  return tab->handleMessage(msg, wp, lp);
}

INT_PTR DisplayTab::handleMessage(UINT msg, WPARAM wp, LPARAM lp)
{
  switch (msg)
  {
  case WM_COMMAND:
  {
    const int id{LOWORD(wp)};
    const int code{HIWORD(wp)};

    if (id == IDC_TDISPLAY_CHOOSE_FONT && code == BN_CLICKED)
    {
      onChooseFont();
      return TRUE;
    }

    if (id == IDC_TDISPLAY_LOAD_SCHEME && code == BN_CLICKED)
    {
      onLoadScheme();
      return TRUE;
    }

    // Swatch click (owner-drawn buttons)
    if (code == BN_CLICKED && isSwatch(id))
    {
      onChooseColor(id);
      return TRUE;
    }

    // Bold/Italic checkbox changed
    if (code == BN_CLICKED && (isBoldCheck(id) || isItalicCheck(id)))
    {
      const bool isBold{isBoldCheck(id)};
      const int base{isBold ? IDC_TDISPLAY_BOLD_BASE : IDC_TDISPLAY_ITALIC_BASE};
      const int idx{id - base};
      const bool checked{IsDlgButtonChecked(_hwnd, id) == BST_CHECKED};
      if (isBold) { styleFor(_surface, ROW_ORDER[idx]).bold   = checked; }
      else        { styleFor(_surface, ROW_ORDER[idx]).italic = checked; }
      // The patches carry the composed bold/italic on their faces, so they restyle too.
      repaintElementGrid();
      updatePreview();
      return TRUE;
    }

    // The sample is drawn at the current spacing and with or without the title row, so
    // both have to be read back as they are changed. Without this the two controls look
    // inert: you set them, nothing moves, and the only way to see the effect is to close
    // the dialog and reopen it.
    if (id == IDC_TDISPLAY_LINE_SPACING && code == EN_CHANGE)
    {
      char buf[16]{};
      GetDlgItemTextA(_hwnd, IDC_TDISPLAY_LINE_SPACING, buf, sizeof(buf));
      // NOLINTNEXTLINE(bugprone-empty-catch): text that is not a number keeps the value
      try { _lineSpacing = std::stof(buf); } catch (...) { }
      updatePreview();
      return TRUE;
    }

    if (id == IDC_TDISPLAY_SHOW_TITLES && code == BN_CLICKED)
    {
      _showTitles = (IsDlgButtonChecked(_hwnd, IDC_TDISPLAY_SHOW_TITLES) == BST_CHECKED);
      updatePreview();
      return TRUE;
    }

    if (id == IDC_TDISPLAY_SHOW_GUTTER && code == BN_CLICKED)
    {
      _showGutter = (IsDlgButtonChecked(_hwnd, IDC_TDISPLAY_SHOW_GUTTER) == BST_CHECKED);
      updatePreview();
      return TRUE;
    }
    break;
  }

  case WM_NOTIFY:
  {
    auto* hdr{reinterpret_cast<NMHDR*>(lp)};
    if (hdr->idFrom == IDC_TDISPLAY_LINE_SPACING_SPIN && hdr->code == UDN_DELTAPOS)
    {
      auto* nm{reinterpret_cast<NMUPDOWN*>(lp)};
      char buf[32]{};
      GetDlgItemTextA(_hwnd, IDC_TDISPLAY_LINE_SPACING, buf, sizeof(buf));
      float val{1.2F};
      // NOLINTNEXTLINE(bugprone-empty-catch): text that is not a number keeps the value
      try { val = std::stof(buf); } catch (...) {}
      // 0.05 steps over 0.5 to 3.0, matching the Qt spin box. THIS is the range that
      // governs: the up-down's own UDM_SETRANGE never reaches the edit, because the
      // control has no UDS_SETBUDDYINT and this handler writes the text itself. Changing
      // the former without the latter looks like a fix and does nothing.
      val += (0 < nm->iDelta ? 0.05F : -0.05F);
      val = std::clamp(val, 0.5F, 3.0F);
      val = std::round(val * 100.0F) / 100.0F;  // avoid float drift (1.2 + 0.05 = 1.2500001)
      SetDlgItemTextA(_hwnd, IDC_TDISPLAY_LINE_SPACING, std::format("{:.2f}", val).c_str());
      _lineSpacing = val;
      updatePreview();
      return TRUE;
    }
    break;
  }

  case WM_DRAWITEM:
  {
    auto* dis{reinterpret_cast<DRAWITEMSTRUCT*>(lp)};
    const int id{static_cast<int>(dis->CtlID)};

    if (isSwatch(id))
    {
      drawSwatch(dis);
      return TRUE;
    }
    if (id == IDC_TDISPLAY_PREVIEW)
    {
      drawPreview(dis);
      return TRUE;
    }
    break;
  }
  }
  return FALSE;
}

