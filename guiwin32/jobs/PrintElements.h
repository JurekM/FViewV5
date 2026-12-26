#pragma once

#include <algorithm>
#include <windows.h>
#include <wil/resource.h>

#include <PrintLayout.h>  // common

#include "FontResolve.h"
#include "Helpers.h"
#include "PrintStyle.h"
#include "PrintConfiguration.h"
#include "Utilities.h"
#include "rendering/FormattedDataWide.h"

/// @brief Page details and Windows resources needed for rendering while printing.
struct PrintElements
{
  /// @brief Printer device context
  wil::unique_hdc hdc{};

  /// @brief Print settings from the application, kept for diagnostics and render-time flags.
  PrintConfiguration config{};

  /// @brief Device-pixel inputs to the shared band arithmetic.
  fview::PageMetrics metrics{};

  /// @brief The page's bands — **relative to the print area's top-left**, per
  /// `common/PrintLayout.h`'s contract. Computed by `fview::computePageLayout()`, the same
  /// function the Qt engine calls; this tree used to do the identical arithmetic itself in
  /// paper coordinates, which is how the coordinate-space defect below became possible.
  fview::PageLayout layout{};

  /// @brief Viewport origin that puts GDI's (0,0) at the print area's top-left.
  /// @details Three coordinate spaces meet here and only one of them is PageLayout's:
  ///   * the **sheet** corner, which `PHYSICALWIDTH`/`PHYSICALHEIGHT` measure from;
  ///   * the **printable-area** corner, `PHYSICALOFFSETX/Y` inside the sheet, which is where
  ///     GDI puts its origin by default and where a driver's unprintable border ends;
  ///   * the **print area** — the margined region content occupies — which is what
  ///     `PageLayout` is relative to and which this offset selects.
  /// So the origin moves by (margin − hardware offset), not by either term alone. Drawing
  /// with GDI's default origin while holding paper-space coordinates is what shifted every
  /// page by the hardware offset — one margin grew by it and the opposite shrank (measured
  /// at 0.40" margins: left 0.5625", right just under 0.25").
  ///
  /// **Apply after every `StartPage()`**, which resets DC attributes including the viewport
  /// origin: a once-only call at construction would correct page one and no other.
  int originXPx{0};
  int originYPx{0};

  /// @brief Device resolution, and the paper's full extent in device pixels
  /// (`PHYSICALWIDTH`/`PHYSICALHEIGHT` — the whole sheet, not the printable part).
  int dpiX{0};
  int dpiY{0};
  int paperWidthPx{0};
  int paperHeightPx{0};

  /// @brief Where the printable area starts (`PHYSICALOFFSETX/Y`), device pixels — the
  /// driver's unprintable border on the left and top, and GDI's default origin.
  int hwOffsetXPx{0};
  int hwOffsetYPx{0};

  /// @brief The printable area's extent (`HORZRES`/`VERTRES`), device pixels.
  /// @details Needed to get the unprintable border on the RIGHT and BOTTOM, which is
  /// `paper − offset − printable` and is not generally equal to the left/top offset. The
  /// print test page draws that border as its dashed box, so assuming symmetry there would
  /// print a confidently wrong measurement.
  int printableWidthPx{0};
  int printableHeightPx{0};

  /// @brief The margins actually used, device pixels, after the clamp in margins().
  /// @details Not necessarily what the settings asked for: a margin smaller than the
  /// driver's unprintable border is raised to it, because ink outside that border does not
  /// exist. The print test page reports requested and effective side by side for exactly
  /// this reason — the difference is the answer to "can I shrink my margins?".
  RECT marginPx{};

  bool supportsColor{false};   // false → use greyscale fallback

  // GDI resources
  wil::unique_hfont headerFont{};
  wil::unique_hfont textFont{};       // body text element font
  wil::unique_hfont titleFont{};      // title line element font
  wil::unique_hfont errorFont{};      // error element font
  wil::unique_hfont incompleteFont{}; // incomplete element font
  wil::unique_hfont bookmarkFont{};   // bookmark element font
  HFONT hOriginalFont{};       // Do not delete this font, it is owned by the DC.

  std::wstring jobDate{};  // formatted date captured at job start
  std::wstring jobTime{};  // formatted time captured at job start

  COLORREF headerColor{RGB(0, 0, 0)};    // header and footer text
  COLORREF textColor{RGB(0, 0, 0)};      // normal text lines
  COLORREF titleColor{RGB(0, 0, 0)};     // title lines
  COLORREF errorColor{RGB(0, 0, 0)};     // error lines
  COLORREF incompleteColor{RGB(0, 0, 0)}; // incomplete lines
  COLORREF bookmarkColor{RGB(0, 0, 0)};  // bookmark lines

  /// @brief Resolve metrics from a printer DC: the page is the sheet it will print on.
  PrintElements(HDC dc, const PrintConfiguration& configuration)
    : hdc{dc}
    , config{configuration}
  {
    const SIZE dpi{.cx = GetDeviceCaps(dc, LOGPIXELSX), .cy = GetDeviceCaps(dc, LOGPIXELSY)};
    const SIZE hwOffsetPx{.cx = GetDeviceCaps(dc, PHYSICALOFFSETX),
                          .cy = GetDeviceCaps(dc, PHYSICALOFFSETY)};
    const SIZE paperPx{.cx = GetDeviceCaps(dc, PHYSICALWIDTH),
                       .cy = GetDeviceCaps(dc, PHYSICALHEIGHT)};
    const RECT marg{margins(configuration.page.margins, dpi, hwOffsetPx)};

    dpiX = dpi.cx;
    dpiY = dpi.cy;
    paperWidthPx = paperPx.cx;
    paperHeightPx = paperPx.cy;
    hwOffsetXPx = hwOffsetPx.cx;
    hwOffsetYPx = hwOffsetPx.cy;
    printableWidthPx = GetDeviceCaps(dc, HORZRES);
    printableHeightPx = GetDeviceCaps(dc, VERTRES);
    marginPx = marg;

    // See originXPx's comment: from the printable-area corner GDI starts at, out to the
    // sheet corner, then back in by the margin.
    originXPx = static_cast<int>(marg.left) - hwOffsetPx.cx;
    originYPx = static_cast<int>(marg.top) - hwOffsetPx.cy;

    metrics.printWidthPx = static_cast<int>(paperPx.cx - marg.left - marg.right);
    metrics.printHeightPx = static_cast<int>(paperPx.cy - marg.top - marg.bottom);

    initFromMetrics(dc, dpi);
  }

  /// @brief Resolve metrics from any DC and an explicit print area, for the settings
  ///        preview.
  /// @param printAreaPx the area to lay a page out in — **the panel's size, not a sheet's,
  ///        and already the print area**, so the configured margins are not applied on top
  ///        of it. linesPerPage therefore comes out small and the body truncates naturally,
  ///        which is the preview's whole trick: a short panel simply shows fewer lines
  ///        instead of needing a line limit invented here.
  /// @details The DC is a metrics source only — it is measured for font extents and never
  ///          drawn on, exactly as in the printing case. There is no paper, so there is no
  ///          hardware offset and no origin shift: the caller translates to wherever the
  ///          panel sits. Mirrors QtPrintEngine's second constructor.
  /// @param screenDpi the panel's current DPI (DpiScale::of). Required: a screen DC reports
  ///        the session's starting scale to a per-monitor-aware process, so reading it
  ///        left the preview's fonts small after a scaling change. Printing uses the other
  ///        constructor and a printer DC, whose resolution is always its own.
  PrintElements(HDC metricsDc, const PrintConfiguration& configuration, SIZE printAreaPx,
                UINT screenDpi)
    : hdc{nullptr}
    , config{configuration}
  {
    const SIZE dpi{.cx = static_cast<LONG>(screenDpi), .cy = static_cast<LONG>(screenDpi)};
    dpiX = dpi.cx;
    dpiY = dpi.cy;
    paperWidthPx = printAreaPx.cx;
    paperHeightPx = printAreaPx.cy;
    printableWidthPx = printAreaPx.cx;
    printableHeightPx = printAreaPx.cy;
    metrics.printWidthPx = printAreaPx.cx;
    metrics.printHeightPx = printAreaPx.cy;

    initFromMetrics(metricsDc, dpi);
  }

private:
  /// @brief Everything that depends only on the DC's resolution and the settings: fonts,
  ///        font-derived metrics, the band layout, colours and the job timestamp.
  /// @details Shared by both constructors so the preview cannot resolve a page differently
  ///          from the printer — which is the entire point of the preview.
  void initFromMetrics(HDC dc, SIZE dpi)
  {
    const PrintConfiguration& configuration{config};
    supportsColor = GetDeviceCaps(dc, NUMCOLORS) != 2;

    headerFont.reset(makeFont(configuration.appearance.furniture.font, dpi));

    // One font and one colour per element, built up front rather than per line -- and both
    // resolved by fview::elementStyle(), which is the same function pickPrintStyle() uses.
    // Sharing that resolver is what stops the painter and the style decision drifting on
    // what "bold" means for an element whose surface font is already bold.
    const fview::style::Surface& body{configuration.appearance.body};
    auto makeBodyElemFont{[&](fview::style::ElementId element) -> HFONT {
      const fview::PrintRunStyle run{fview::elementStyle(body, element)};
      fview::style::FontSpec spec{body.font};
      if (run.bold) { spec.weight = 700; }
      spec.italic = run.italic;
      return makeFont(spec, dpi);
    }};
    using El = fview::style::ElementId;
    textFont.reset(makeBodyElemFont(El::Text));
    titleFont.reset(makeBodyElemFont(El::Title));
    errorFont.reset(makeBodyElemFont(El::Error));
    incompleteFont.reset(makeBodyElemFont(El::Incomplete));
    bookmarkFont.reset(makeBodyElemFont(El::Bookmark));

    hOriginalFont = static_cast<HFONT>(SelectObject(dc, headerFont.get()));

    const TEXTMETRICW htm{getTextMetrics(dc, headerFont.get())};
    const TEXTMETRICW ttm{getTextMetrics(dc, textFont.get())};

    metrics.bodyLineHeightPx = static_cast<int>(
      // NOLINTNEXTLINE(bugprone-incorrect-roundings): a length, never negative
      static_cast<float>(ttm.tmHeight + ttm.tmExternalLeading)
      * body.lineSpacing + 0.5F);
    metrics.headerLineHeightPx = static_cast<int>(htm.tmHeight + htm.tmExternalLeading);
    metrics.charWidthPx = 8 < ttm.tmAveCharWidth ? static_cast<int>(ttm.tmAveCharWidth) : 8;
    metrics.spacingPx = static_cast<int>(pt2px(5.0F, dpi.cy));

    // The bands themselves: one implementation, shared with the Qt engine.
    layout = fview::computePageLayout(metrics, configuration.page, configuration.titles.size());

    const auto colourOf{[](const fview::PrintRunStyle& run) {
      return RGB(run.colour.red, run.colour.green, run.colour.blue);
    }};
    headerColor     = colourOf(fview::headerStyle(configuration.appearance.furniture));
    textColor       = colourOf(fview::elementStyle(body, El::Text));
    titleColor      = colourOf(fview::elementStyle(body, El::Title));
    errorColor      = colourOf(fview::elementStyle(body, El::Error));
    incompleteColor = colourOf(fview::elementStyle(body, El::Incomplete));
    bookmarkColor   = colourOf(fview::elementStyle(body, El::Bookmark));

    if (!supportsColor)
    {
      headerColor = toGreyscale(headerColor);
      textColor = toGreyscale(textColor);
      titleColor = toGreyscale(titleColor);
      errorColor = toGreyscale(errorColor);
      incompleteColor = toGreyscale(incompleteColor);
      bookmarkColor = toGreyscale(bookmarkColor);
    }

    SYSTEMTIME st{};
    GetLocalTime(&st);
    wchar_t dateBuf[32]{};
    wchar_t timeBuf[32]{};
    GetDateFormatW(LOCALE_USER_DEFAULT, DATE_SHORTDATE, &st, nullptr, dateBuf, 32);
    GetTimeFormatW(LOCALE_USER_DEFAULT, 0,              &st, nullptr, timeBuf, 32);
    jobDate = dateBuf;
    jobTime = timeBuf;
  }

public:

  // --- Painters (PrintElements.cpp) ------------------------------------------------
  // Every coordinate they use is relative to the print area's top-left, so the caller must
  // have put the viewport origin there first — see originXPx. @p target is the DC being
  // DRAWN on, which is not necessarily the DC this was constructed from and measured
  // against: a preview measures the printer and draws somewhere else entirely.

  /// @brief Header text and its separator rule. No-op when the header is off.
  void paintHeader(HDC target, int pageNumber, int totalPages) const;

  /// @brief The title band, directly below the header. No-op when titles are off or empty.
  void paintTitles(HDC target) const;

  /// @brief One body line, @p lineIndex rows down from the top of the body band.
  void paintBodyLine(HDC target, const fview::FormattedLineWide& line, int lineIndex,
                     bool isBookmarked) const;

  /// @brief Footer text and its separator rule. **Clears the clip region** — the footer is
  ///        outside the body band, and each page sets its own clip when it begins.
  void paintFooter(HDC target, int pageNumber, int totalPages) const;

  /// @brief A faint rectangle around the print area. No-op unless showPrintAreaBox is on
  ///        (it is off by default).
  /// @details **Draw it last.** It spans the whole print area, so a body line long enough to
  ///          reach the margin would paint over it if the order were reversed. Clears the
  ///          clip itself rather than relying on paintFooter having done so: that one
  ///          returns early when the footer is off, and the box's bottom edge sits below the
  ///          body band, so it would be clipped away exactly when there is no footer.
  void paintPrintAreaBox(HDC target) const;

  /// @brief Width of the separator rules in device pixels — one hardware dot at this
  ///        device's resolution. Reported in the test page's legend so a sheet says what
  ///        drew it. See WinTestPage.cpp's HAIRLINE_INCHES for why this is not just 1.
  [[nodiscard]] int ruleWidthPixels() const;

  // Select the right body font for a line based on its type flags.
  [[nodiscard]] HFONT fontForLine(bool isError, bool isIncomplete, bool isTitle, bool isBookmark = false) const
  {
    if (isTitle)      { return titleFont.get(); }
    if (isError)      { return errorFont.get(); }
    if (isIncomplete) { return incompleteFont.get(); }
    if (isBookmark)   { return bookmarkFont.get(); }
    return textFont.get();
  }

  // Make a GDI font from a style::FontSpec. An empty family means "resolve from
  // defaultFontFamilyChain()", which GDI does for us: an unmatched face name falls back to
  // the closest match for the requested pitch and charset.
  static HFONT makeFont(const fview::style::FontSpec& spec, const SIZE& dpi)
  {
    const float pointSize{4.0F < spec.size ? spec.size : 10.0F};
    LOGFONTW lf{};
    lf.lfHeight   = static_cast<long>(-(pointSize * static_cast<float>(dpi.cy) / 72.0F));
    lf.lfWeight   = spec.weight;
    lf.lfItalic   = spec.italic ? TRUE : FALSE;
    lf.lfCharSet  = DEFAULT_CHARSET;
    lf.lfQuality  = DEFAULT_QUALITY;
    // Only guides GDI's substitute for a face this machine lacks -- Courier New rather than
    // Arial. An installed face is still matched, proportional or not.
    lf.lfPitchAndFamily = FIXED_PITCH | FF_MODERN;
    // Resolved: an empty family means "the platform chain", and handing GDI an empty
    // lfFaceName gets the system's own default -- which is how the Print tab came to
    // preview in a proportional Windows font while its summary said Consolas.
    const std::wstring family{fview::m2w(resolveFontFamily(spec.family))};
    wcsncpy_s(lf.lfFaceName, family.c_str(), LF_FACESIZE - 1);
    lf.lfFaceName[LF_FACESIZE - 1] = L'\0';
    HFONT hfont{CreateFontIndirectW(&lf)};
    if (!hfont)
    {
      hfont = static_cast<HFONT>(GetStockObject(SYSTEM_FIXED_FONT));
    }
    return hfont;
  }

  static TEXTMETRICW getTextMetrics(HDC dc, HFONT hFont)
  {
    HFONT hOldFont{static_cast<HFONT>(SelectObject(dc, hFont))};
    TEXTMETRICW tm{};
    GetTextMetricsW(dc, &tm);
    SelectObject(dc, hOldFont);
    return tm;
  }

  static long pt2px(float pointSize, int dpi)
  {
    const long px{static_cast<long>(pointSize * static_cast<float>(dpi) / 72.0F) + 2};
    return 7 < px ? px : 8;
  }

  static long margin(float inches, int dpi, int hwOffset)
  {
    auto px{static_cast<long>(inches * static_cast<float>(dpi))};
    return hwOffset < px ? px : hwOffset;
  }

  static RECT margins(const fview::Margins& inches, const SIZE& dpi, const SIZE& hwOffset)
  {
    RECT rect{};
    rect.left = margin(inches.left, dpi.cx, hwOffset.cx);
    rect.top = margin(inches.top, dpi.cy, hwOffset.cy);
    rect.right = margin(inches.right, dpi.cx, hwOffset.cx);
    rect.bottom = margin(inches.bottom, dpi.cy, hwOffset.cy);
    return rect;
  }

  static COLORREF toGreyscale(COLORREF colour)
  {
    const auto grey{static_cast<BYTE>(
      0.299F * static_cast<float>(GetRValue(colour)) +
      0.587F * static_cast<float>(GetGValue(colour)) +
      0.114F * static_cast<float>(GetBValue(colour)))};
    return RGB(grey, grey, grey);
  }

  static COLORREF hexToRgb(const std::string& hexColor)
  {
    // Invalid input prints red so a malformed color in the settings file is visible
    const auto rgb{
      fview::parseHexColor(hexColor).value_or(fview::RgbColor{.red = 255, .green = 0, .blue = 0})};
    return RGB(rgb.red, rgb.green, rgb.blue);
  }

};
