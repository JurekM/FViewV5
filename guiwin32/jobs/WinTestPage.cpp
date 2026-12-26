#include "WinTestPage.h"

#include <array>
#include <string>

#include <objbase.h>  // STDMETHOD — the PRINTDLGEXW block in commdlg.h is guarded by it
#include <commdlg.h>

#include <PrintTestPage.h>  // common
#include <spdlog/spdlog.h>

#include "Helpers.h"
#include "PrintConfiguration.h"
#include "PageAttributes.h"
#include "PrintElements.h"
#include "rendering/FormattedDataWide.h"

namespace
{

/// The two measurement boxes print BLACK. Grey ones are too faint to hold a ruler against:
/// a laser halftones grey into a broken thread.
constexpr COLORREF BOX_COLOUR{RGB(0, 0, 0)};

/// The band rules stay mid grey — secondary evidence, and a reader must never mistake a
/// band boundary for the print area.
constexpr COLORREF BAND_COLOUR{RGB(128, 128, 128)};

constexpr float MM_PER_INCH{25.4F};

// The hairline width rule lives in common/PrintLayout.h — 1/600 in, or one device dot,
// whichever is wider. Both halves of that were measured rather than reasoned; see
// fview::hairlineWidthPixels() for the 1200-over-600 laser and the dot-matrix case.

/// Dash and dot geometry in MILLIMETRES, pinned to physical lengths for the same reason Qt
/// pins them — but NOT by the same mechanism, and the difference is the trap.
///
/// Qt measures a dash pattern in units of the PEN'S WIDTH, so thinning the pen shrinks the
/// dashes with it; QtTestPage divides the millimetre figures back out by the width to
/// cancel that. **GDI does not do that.** `ExtCreatePen`'s PS_USERSTYLE array is in logical
/// units, independent of pen width, so the conversion here is millimetres straight to
/// device pixels with no division. Copying Qt's arithmetic across would have divided by a
/// width that never applied and produced dashes a whole pen-width too short.
constexpr float DASH_ON_MM{1.5F};
constexpr float DASH_OFF_MM{0.8F};
constexpr float DOT_ON_MM{0.15F};
constexpr float DOT_OFF_MM{0.6F};

/// The line-width comb: one short segment per width, same black, same sheet, same fuser
/// pass, so WIDTH is the only variable. Tuning line weight across separate prints kept
/// confounding it with something else, and each round cost a sheet and a reprint.
constexpr std::array<int, 6> COMB_WIDTHS_PX{1, 2, 3, 4, 6, 8};
constexpr float COMB_LENGTH_MM{30.0F};
constexpr int COMB_LABEL_COLUMNS{22};

[[nodiscard]] int millimetresToPixels(float millimetres, int dpi)
{
  // NOLINTNEXTLINE(bugprone-incorrect-roundings): a length, never negative
  const int px{static_cast<int>((millimetres * static_cast<float>(dpi) / MM_PER_INCH) + 0.5F)};
  return 1 < px ? px : 1;
}

[[nodiscard]] int combRowCount()
{
  return static_cast<int>(COMB_WIDTHS_PX.size()) + 2;
}

/// @brief Leading spaces that clear the line number a reserved row still prints.
/// @details The reserved rows are blank of CONTENT but keep their numbers — that is what
///          preserves the last-number-equals-linesPerPage check — so anything drawn into
///          them through paintBodyLine(), which always starts at x = 0, must step over the
///          number first. Mirrors testPageBody()'s own digit rule.
[[nodiscard]] std::string numberIndent(int linesPerPage)
{
  const size_t digits{
    std::max<size_t>(3, std::to_string(0 < linesPerPage ? linesPerPage : 0).size())};
  return std::string(digits + 1, ' ');
}

[[nodiscard]] float pixelsToInches(int pixels, int dpi)
{
  return 0 < dpi ? static_cast<float>(pixels) / static_cast<float>(dpi) : 0.0F;
}

/// @brief A pen whose dashes are a fixed physical length. See DASH_ON_MM on why no division.
[[nodiscard]] HPEN makeDashedPen(COLORREF colour, float onMm, float offMm, int dpi, int widthPx)
{
  const DWORD pattern[2]{static_cast<DWORD>(millimetresToPixels(onMm, dpi)),
                         static_cast<DWORD>(millimetresToPixels(offMm, dpi))};
  LOGBRUSH brush{};
  brush.lbStyle = BS_SOLID;
  brush.lbColor = colour;
  HPEN pen{ExtCreatePen(PS_GEOMETRIC | PS_USERSTYLE | PS_ENDCAP_FLAT,
                        static_cast<DWORD>(widthPx), &brush, 2, pattern)};
  // Not every driver honours PS_USERSTYLE. A dashed box that fails to be created would
  // otherwise draw nothing at all, which is worse than a solid one: the reader would take
  // a missing box for a margin that does not exist.
  return pen ? pen : CreatePen(PS_SOLID, widthPx, colour);
}

void drawBox(HDC hdc, const RECT& box, HPEN pen)
{
  HPEN oldPen{static_cast<HPEN>(SelectObject(hdc, pen))};
  HBRUSH oldBrush{static_cast<HBRUSH>(SelectObject(hdc, GetStockObject(NULL_BRUSH)))};
  Rectangle(hdc, box.left, box.top, box.right, box.bottom);
  SelectObject(hdc, oldBrush);
  SelectObject(hdc, oldPen);
}

/// The band boundaries computePageLayout() produced, drawn where it put them. The header
/// and footer separator rules are NOT drawn here — paintHeader() and paintFooter() already
/// draw those, and a second copy at the same y would be a second opinion about one number.
void drawBands(HDC hdc, const PrintElements& elements)
{
  HPEN pen{makeDashedPen(BAND_COLOUR, DOT_ON_MM, DOT_OFF_MM, elements.dpiY,
                         fview::hairlineWidthPixels(elements.dpiX, elements.dpiY))};
  HPEN oldPen{static_cast<HPEN>(SelectObject(hdc, pen))};

  for (const int y : {elements.layout.headerHeightPx, elements.layout.bodyTopPx,
                      elements.layout.bodyBottomPx})
  {
    if (0 < y)
    {
      MoveToEx(hdc, 0, y, nullptr);
      LineTo(hdc, elements.metrics.printWidthPx, y);
    }
  }

  SelectObject(hdc, oldPen);
  DeleteObject(pen);
}

/// @brief Draw the comb into the rows testPageBody() left blank at the foot of the page.
/// @details Labels go through paintBodyLine(), the same call the rest of the body uses, so
///          they pick up the body font and colour rather than inventing their own. The
///          segments are pure black regardless: the comb answers a question about line
///          WEIGHT, and a coloured line would halftone and confound it.
void drawWidthComb(HDC hdc, const PrintElements& elements)
{
  const int firstRow{elements.layout.linesPerPage - combRowCount()};
  if (firstRow < 0)
  {
    return;
  }

  const std::string indent{numberIndent(elements.layout.linesPerPage)};
  const std::wstring heading{
    fview::m2w(indent + "line width comb - same ink, same pass, width is the only variable:")};
  elements.paintBodyLine(hdc, fview::FormattedLineWide{.information = {}, .text = heading},
                         firstRow, false);

  const int lengthPx{millimetresToPixels(COMB_LENGTH_MM, elements.dpiX)};
  const int startX{COMB_LABEL_COLUMNS * elements.metrics.charWidthPx};

  for (size_t index{0}; index < COMB_WIDTHS_PX.size(); ++index)
  {
    const int width{COMB_WIDTHS_PX[index]};
    const int row{firstRow + static_cast<int>(index) + 2};

    const double millimetres{static_cast<double>(width) * 25.4
                             / static_cast<double>(0 < elements.dpiX ? elements.dpiX : 1)};
    const std::wstring label{fview::m2w(indent + "  " + std::to_string(width) + " px = "
                                        + std::to_string(millimetres).substr(0, 5) + " mm")};
    elements.paintBodyLine(hdc, fview::FormattedLineWide{.information = {}, .text = label}, row,
                           false);

    // Vertically centred in its own row, so the segments sit on an even ladder and two
    // neighbouring weights compare without the eye correcting for drift.
    const int y{elements.layout.bodyTopPx + (row * elements.metrics.bodyLineHeightPx)
                + (elements.metrics.bodyLineHeightPx / 2)};

    HPEN pen{CreatePen(PS_SOLID, width, RGB(0, 0, 0))};
    HPEN oldPen{static_cast<HPEN>(SelectObject(hdc, pen))};
    MoveToEx(hdc, startX, y, nullptr);
    LineTo(hdc, startX + lengthPx, y);
    SelectObject(hdc, oldPen);
    DeleteObject(pen);
  }
}

}  // namespace

bool printTestPage(HWND owner,
                   const fview::SheetLayout& page,
                   const fview::style::Appearance::Page& appearance,
                   const fview::PrinterSettings& printer,
                   const std::vector<fview::Title>& titles)
{
  PRINTDLGW pd{};
  pd.lStructSize = sizeof(pd);
  pd.hwndOwner   = owner;
  pd.Flags       = PD_RETURNDC | PD_NOPAGENUMS | PD_NOSELECTION;
  pd.nCopies     = 1;
  // Seeded from the settings handed in, not from MainWindow's session DEVMODE, and the
  // difference matters here: this page prints what the dialog CURRENTLY holds, so if the
  // user has just chosen A4 landscape in Page Setup the measurement has to come back on
  // A4 landscape. Those two are the same thing anyway -- PrintTab adopts the session's
  // attributes into its working copy -- but reading the working copy is what keeps this
  // page honest about the tune loop it exists to serve.
  pd.hDevMode    = createSeededDevMode(page, printer);
  // And the DEVNAMES beside it, always: a DEVMODE with no printer named next to it is
  // dropped and the dialog opens on the queue's own defaults. See PageAttributes.h.
  pd.hDevNames   = createSeededDevNames();

  if (!PrintDlgW(&pd) || !pd.hDC)
  {
    if (pd.hDC)
    {
      DeleteDC(pd.hDC);
    }
    GlobalFree(pd.hDevMode);
    GlobalFree(pd.hDevNames);
    return false;
  }
  GlobalFree(pd.hDevMode);
  GlobalFree(pd.hDevNames);

  PrintConfiguration config{};
  config.page = page;
  config.appearance = appearance;
  config.titles = titles;
  config.inputPath = "print-test-page";

  // Takes ownership of the DC; measured here, and also the target below.
  const PrintElements elements{pd.hDC, config};
  HDC hdc{elements.hdc.get()};

  fview::TestPageFacts facts{};
  facts.dpi = elements.dpiX;
  facts.paperWidthPx = elements.paperWidthPx;
  facts.paperHeightPx = elements.paperHeightPx;
  facts.printWidthPx = elements.metrics.printWidthPx;
  facts.printHeightPx = elements.metrics.printHeightPx;
  facts.requested = page.margins;
  // The unprintable border. Left and top are the offset itself; right and bottom are what
  // is left over once the printable area is placed, which is NOT generally the same figure.
  facts.minimum = fview::Margins{
    .left = pixelsToInches(elements.hwOffsetXPx, elements.dpiX),
    .top = pixelsToInches(elements.hwOffsetYPx, elements.dpiY),
    .right = pixelsToInches(
      elements.paperWidthPx - elements.hwOffsetXPx - elements.printableWidthPx, elements.dpiX),
    .bottom = pixelsToInches(
      elements.paperHeightPx - elements.hwOffsetYPx - elements.printableHeightPx, elements.dpiY)};
  facts.effective = fview::Margins{
    .left = pixelsToInches(static_cast<int>(elements.marginPx.left), elements.dpiX),
    .top = pixelsToInches(static_cast<int>(elements.marginPx.top), elements.dpiY),
    .right = pixelsToInches(static_cast<int>(elements.marginPx.right), elements.dpiX),
    .bottom = pixelsToInches(static_cast<int>(elements.marginPx.bottom), elements.dpiY)};
  facts.linesPerPage = elements.layout.linesPerPage;
  facts.charsPerLine = elements.layout.charsPerLine;
  facts.boxLinePixels = fview::hairlineWidthPixels(elements.dpiX, elements.dpiY);
  facts.ruleLinePixels = elements.ruleWidthPixels();

  // Logged because a wrong number here prints as a confident, wrong measurement.
  SPDLOG_INFO("printTestPage: dpi={}x{} paper={}x{} print={}x{} hwOffset=({},{}) "
              "marginPx=({},{},{},{}) origin=({},{}) lines={} chars={}",
              elements.dpiX, elements.dpiY, elements.paperWidthPx, elements.paperHeightPx,
              elements.metrics.printWidthPx, elements.metrics.printHeightPx,
              elements.hwOffsetXPx, elements.hwOffsetYPx, elements.marginPx.left,
              elements.marginPx.top, elements.marginPx.right, elements.marginPx.bottom,
              elements.originXPx, elements.originYPx, facts.linesPerPage, facts.charsPerLine);

  const std::vector<std::string> body{
    fview::testPageBody(facts.charsPerLine, facts.linesPerPage, fview::testPageLegend(facts),
                        combRowCount())};
  if (body.empty())
  {
    SPDLOG_ERROR("printTestPage: no room for any line on the page");
    return false;
  }

  DOCINFOW docInfo{};
  docInfo.cbSize = sizeof(docInfo);
  docInfo.lpszDocName = L"FView print test page";
  if (StartDocW(hdc, &docInfo) <= 0)
  {
    SPDLOG_ERROR("printTestPage: StartDoc failed");
    return false;
  }
  StartPage(hdc);

  // --- Paper coordinates -------------------------------------------------------------
  // GDI's origin is the printable-area corner, so stepping OUT by the hardware offset puts
  // (0,0) on the sheet corner. The paper edge itself is deliberately not drawn: a box there
  // is by definition inside the non-printable border and could never appear, so it would
  // only ever read as a broken line.
  SetViewportOrgEx(hdc, -elements.hwOffsetXPx, -elements.hwOffsetYPx, nullptr);

  const int hairline{fview::hairlineWidthPixels(elements.dpiX, elements.dpiY)};
  HPEN dashed{makeDashedPen(BOX_COLOUR, DASH_ON_MM, DASH_OFF_MM, elements.dpiX, hairline)};
  const RECT minimumBox{.left = elements.hwOffsetXPx, .top = elements.hwOffsetYPx,
                        .right = elements.hwOffsetXPx + elements.printableWidthPx,
                        .bottom = elements.hwOffsetYPx + elements.printableHeightPx};
  drawBox(hdc, minimumBox, dashed);
  DeleteObject(dashed);

  HPEN solid{CreatePen(PS_SOLID, hairline, BOX_COLOUR)};
  const RECT printAreaBox{
    .left = static_cast<LONG>(elements.marginPx.left),
    .top = static_cast<LONG>(elements.marginPx.top),
    .right = static_cast<LONG>(elements.marginPx.left) + elements.metrics.printWidthPx,
    .bottom = static_cast<LONG>(elements.marginPx.top) + elements.metrics.printHeightPx};
  drawBox(hdc, printAreaBox, solid);
  DeleteObject(solid);

  // --- Production coordinates --------------------------------------------------------
  // From here down every coordinate is the one a real page uses: PageLayout is relative to
  // the print area's top-left, which this puts under the origin.
  SetViewportOrgEx(hdc, elements.originXPx, elements.originYPx, nullptr);

  // Production clips its FURNITURE too, not just its body: PrintJob::beginPage() sets this
  // rect before paintHeader() and paintTitles(), so a long title is cut at the right margin
  // like any other line. This page painted them unclipped, so a long title ran to the
  // hardware edge -- on the one page whose whole job is to show what production does.
  //
  // Cleared again before the diagnostics: the bands and the comb are this page's own
  // instrumentation, not a rehearsal of production, and they are entitled to the sheet.
  IntersectClipRect(hdc, 0, 0, elements.metrics.printWidthPx, elements.layout.bodyBottomPx);
  elements.paintHeader(hdc, 1, 1);
  elements.paintTitles(hdc);
  SelectClipRgn(hdc, nullptr);

  drawBands(hdc, elements);

  // Clipped to the body band exactly as PrintJob clips it, so a line that overruns the page
  // is cut where a real line would be cut.
  IntersectClipRect(hdc, 0, elements.layout.bodyTopPx, elements.metrics.printWidthPx,
                    elements.layout.bodyBottomPx);
  for (size_t index{0}; index < body.size(); ++index)
  {
    const std::wstring text{fview::m2w(body[index])};
    elements.paintBodyLine(hdc, fview::FormattedLineWide{.information = {}, .text = text},
                           static_cast<int>(index), false);
  }
  drawWidthComb(hdc, elements);
  SelectClipRgn(hdc, nullptr);

  // paintFooter() clears the clip itself; called last so the footer sits over nothing.
  elements.paintFooter(hdc, 1, 1);

  // paintPrintAreaBox() is deliberately NOT called. The solid box drawn above is already at
  // exactly those coordinates, and honouring showPrintAreaBox here would let a checkbox
  // switch off the very instrument the user asked to print — while leaving the dashed
  // minimum-margin box in place, so the sheet would look like it had measured something.

  EndPage(hdc);
  EndDoc(hdc);
  SPDLOG_DEBUG("printTestPage: printed one page");
  return true;
}
