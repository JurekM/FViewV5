// PrintElements.cpp
// The page painters. Separate from PrintJob so that anything holding a
// PrintElements can draw a page — the print job, and the print test page that measures
// what the job produces. Mirrors guilinux/QtPrintEngine's method set deliberately: the
// two trees should describe a printed page in the same words.
//
// **Metrics source and draw target are two different DCs, and that is the point.** The DC
// handed to the constructor is measured (fonts, resolution, paper) and never drawn on by
// these functions; the DC passed to each paint call is drawn on. Usually they are the same
// printer DC, but a preview measures the printer and draws to a screen or memory DC, and
// nothing here needs to know which case it is in.

#include "PrintElements.h"

#include <PrintHeaderText.h>  // common

#include <string>

namespace
{

// Build the placeholder values for one page. Expansion itself and the {LEFT}/{CENTER}/
// {RIGHT} split are common/PrintHeaderText.cpp — a single left-to-right scan that never
// re-examines its own output, unlike the sequential-replaceAll version this replaced
// (a file named "report {page}.txt" with header "{filename}" printed as "report 42.txt").
// jobDate/jobTime are formatted once, at
// job start, as wide strings (GetDateFormatW/GetTimeFormatW); PlaceholderValues wants
// UTF-8, hence the w2m() here rather than storing them twice.
fview::PlaceholderValues buildPlaceholderValues(const PrintConfiguration& config, int pageNum,
                                                int totalPages, const std::wstring& jobDate,
                                                const std::wstring& jobTime)
{
  fview::PlaceholderValues values{};
  values.filePath = config.inputPath;
  const size_t sep{config.inputPath.find_last_of("\\/")};
  values.fileName  = sep == std::string::npos ? config.inputPath : config.inputPath.substr(sep + 1);
  values.directory = sep == std::string::npos ? std::string{} : config.inputPath.substr(0, sep);
  values.date = fview::w2m(jobDate);
  values.time = fview::w2m(jobTime);
  values.page = pageNum;
  values.totalPages = totalPages;
  return values;
}

// Rendering-ready (wide-string) counterpart of fview::HeaderSections.
struct HFSections { std::wstring left, center, right; };

HFSections toWide(const fview::HeaderSections& sections)
{
  return {.left = fview::m2w(sections.left), .center = fview::m2w(sections.center),
          .right = fview::m2w(sections.right)};
}

// Draw text in the left, center, and right sections of a horizontal band.
void drawHFSections(HDC hdc, const HFSections& sec, int x, int right, int y)
{
  auto textOut{[&](const std::wstring& text, int textX)
    {
      TextOutW(hdc, textX, y, text.c_str(), static_cast<int>(text.size()));
    }};

  if (!sec.left.empty())
  {
    textOut(sec.left, x);
  }
  if (!sec.center.empty())
  {
    SIZE sz{};
    GetTextExtentPoint32W(hdc, sec.center.c_str(),
                          static_cast<int>(sec.center.size()), &sz);
    textOut(sec.center, (x + right - sz.cx) / 2);
  }
  if (!sec.right.empty())
  {
    SIZE sz{};
    GetTextExtentPoint32W(hdc, sec.right.c_str(),
                          static_cast<int>(sec.right.size()), &sz);
    textOut(sec.right, right - sz.cx);
  }
}

// The furniture rules are a hairline; the width rule is fview::hairlineWidthPixels()
// in common/PrintLayout.h, shared with the test page that measures it.

void drawRule(HDC hdc, COLORREF colour, int y, int right, int widthPx)
{
  HPEN hPen{CreatePen(PS_SOLID, widthPx, colour)};
  HPEN hOldPen{static_cast<HPEN>(SelectObject(hdc, hPen))};
  MoveToEx(hdc, 0, y, nullptr);
  LineTo(hdc, right, y);
  SelectObject(hdc, hOldPen);
  DeleteObject(hPen);
}

}  // namespace

int PrintElements::ruleWidthPixels() const
{
  return fview::hairlineWidthPixels(dpiX, dpiY);
}

void PrintElements::paintHeader(HDC target, int pageNumber, int totalPages) const
{
  if (!config.page.header.show || layout.headerHeightPx <= 0)
  {
    return;
  }

  const auto values{buildPlaceholderValues(config, pageNumber, totalPages, jobDate, jobTime)};
  const std::string expanded{
    fview::expandPlaceholders(config.page.header.text, values)};
  const HFSections sections{toWide(fview::splitSections(expanded))};

  SelectObject(target, headerFont.get());
  SetTextColor(target, headerColor);
  SetBkMode(target, TRANSPARENT);
  drawHFSections(target, sections, 0, metrics.printWidthPx, 0);

  drawRule(target, headerColor, layout.headerSeparatorY, metrics.printWidthPx,
           ruleWidthPixels());
}

void PrintElements::paintTitles(HDC target) const
{
  if (!config.page.showTitles || config.titles.empty())
  {
    return;
  }

  // Titles stack immediately below the header band — layout.bodyTopPx is where they end,
  // so headerHeightPx is where they start. Both come from computePageLayout(), so a change
  // to the band arithmetic moves the titles and the body together or moves neither.
  SelectObject(target, fontForLine(false, false, true));
  SetTextColor(target, titleColor);
  SetBkMode(target, TRANSPARENT);

  for (size_t i{0}; i < config.titles.size(); ++i)
  {
    const std::wstring wtext{fview::m2w(config.titles[i].text)};
    TextOutW(target, 0,
             layout.headerHeightPx + static_cast<int>(i) * metrics.bodyLineHeightPx,
             wtext.c_str(), static_cast<int>(wtext.size()));
  }
}

void PrintElements::paintBodyLine(HDC target, const fview::FormattedLineWide& line,
                                  int lineIndex, bool isBookmarked) const
{
  COLORREF colour{textColor};
  if (line.information.isErrorMessage)
  {
    colour = errorColor;
  }
  else if (line.information.isIncomplete)
  {
    colour = incompleteColor;
  }
  else if (isBookmarked)
  {
    colour = bookmarkColor;
  }

  SelectObject(target, fontForLine(line.information.isErrorMessage,
                                   line.information.isIncomplete,
                                   false,  // body lines are never title lines
                                   isBookmarked));

  SetTextColor(target, colour);
  SetBkMode(target, TRANSPARENT);
  TextOutW(target, 0,
           layout.bodyTopPx + lineIndex * metrics.bodyLineHeightPx,
           line.text.data(), static_cast<int>(line.text.size()));
}

void PrintElements::paintFooter(HDC target, int pageNumber, int totalPages) const
{
  if (!config.page.footer.show || layout.footerHeightPx <= 0)
  {
    return;
  }

  // The footer sits below the body clip region, so the restriction has to go before it is
  // drawn. The caller's clip is not restored: every page sets its own in beginPage().
  SelectClipRgn(target, nullptr);

  drawRule(target, headerColor, layout.footerSeparatorY, metrics.printWidthPx,
           ruleWidthPixels());

  const auto values{buildPlaceholderValues(config, pageNumber, totalPages, jobDate, jobTime)};
  const std::string expanded{
    fview::expandPlaceholders(config.page.footer.text, values)};
  const HFSections sections{toWide(fview::splitSections(expanded))};

  SelectObject(target, headerFont.get());
  SetTextColor(target, headerColor);
  SetBkMode(target, TRANSPARENT);
  drawHFSections(target, sections, 0, metrics.printWidthPx, layout.footerY);
}

void PrintElements::paintPrintAreaBox(HDC target) const
{
  if (!config.page.showPrintAreaBox)
  {
    return;
  }

  // See the header: the box outlives the body clip, and paintFooter() only lifts that clip
  // when there is a footer to draw.
  SelectClipRgn(target, nullptr);

  // A thin solid line at ~25% grey, not a fat pale one: a pale fill dithers into a dotted
  // line on a mono printer. Matches the Qt engine, greys included.
  const int width{ruleWidthPixels()};
  HPEN pen{CreatePen(PS_SOLID, width, RGB(191, 191, 191))};
  HPEN oldPen{static_cast<HPEN>(SelectObject(target, pen))};
  HBRUSH oldBrush{static_cast<HBRUSH>(SelectObject(target, GetStockObject(NULL_BRUSH)))};

  // GDI centres a pen on the path, so half of a wide one would fall outside the print area
  // at every edge — and the outline is meant to show where that area IS. Inset by half the
  // width to keep the whole stroke inside it. Rectangle()'s right/bottom are exclusive, so
  // these coordinates describe the same boundary as the Qt engine's drawRect(w-1, h-1).
  const int inset{width / 2};
  Rectangle(target, inset, inset, metrics.printWidthPx - inset, metrics.printHeightPx - inset);

  SelectObject(target, oldBrush);
  SelectObject(target, oldPen);
  DeleteObject(pen);
}
