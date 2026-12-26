#include "QtPrintEngine.h"
#include "FontResolve.h"

#include <algorithm>
#include <utility>

#include <QColor>
#include <QFontMetrics>
#include <QPainter>
#include <QPaintDevice>
#include <QPen>
#include <QPrinter>
#include <QRect>
#include <QString>

#include <spdlog/spdlog.h>

namespace
{

constexpr float FURNITURE_GAP_POINTS{5.0F};

QColor toQColor(const fview::RgbColor& colour)
{
  return QColor{colour.red, colour.green, colour.blue};
}

QFont makeFont(const fview::style::FontSpec& spec)
{
  // Resolved: an empty family means "the platform chain", and QFont{""} is whatever Qt
  // substitutes rather than the monospace face the page is laid out for.
  QFont font{QString::fromStdString(resolveFontFamily(spec.family))};
  // As on screen (DisplayStyleQt.cpp): without it a family this machine lacks prints in
  // DejaVu Sans, proportional; an installed face is kept either way.
  font.setStyleHint(QFont::Monospace);
  font.setPointSizeF(spec.size);
  font.setWeight(static_cast<QFont::Weight>(spec.weight));
  font.setItalic(spec.italic);
  return font;
}

}  // namespace

QtPrintEngine::QtPrintEngine(const QPrinter& printer,
                             fview::SheetLayout page,
                             fview::style::Appearance::Page appearance,
                             std::vector<fview::Title> titles)
  : _page{std::move(page)}
  , _ink{std::move(appearance)}
  , _titles{std::move(titles)}
{
  const int dpi{printer.resolution()};
  resolveMetrics(printer, printer.pageLayout().paintRectPixels(dpi).size(), dpi);
}

// The preview's path. logicalDpiY() rather than a hardcoded 96: a HiDPI desktop reports
// more, and the same 10 pt font must occupy proportionally more pixels there or the bands
// would be laid out for a screen the user does not have.
QtPrintEngine::QtPrintEngine(const QPaintDevice& device, QSize areaPx,
                             fview::SheetLayout page,
                             fview::style::Appearance::Page appearance,
                             std::vector<fview::Title> titles)
  : _page{std::move(page)}
  , _ink{std::move(appearance)}
  , _titles{std::move(titles)}
{
  resolveMetrics(device, areaPx, device.logicalDpiY());
}

void QtPrintEngine::resolveMetrics(const QPaintDevice& device, QSize areaPx, int dpi)
{
  _headerFont = makeFont(_ink.furniture.font);
  _bodyFont   = makeFont(_ink.body.font);

  // The paint device argument is essential, not decorative. QFontMetrics{font}
  // alone answers for the SCREEN (~96 dpi); QPainter on this printer renders the
  // same font at the device's resolution. On a 1200 dpi printer that is a 13x
  // discrepancy — measured here: 16 px vs 209 px line spacing for 10 pt Courier,
  // 8 px vs 100 px average char width. Without the device, the layout allocates
  // 16 px rows for glyphs drawn 209 px tall, so each printed line shows a sliver
  // of itself, the header and footer bands become hairlines, and charsPerLine comes
  // out ~12x too large so the autowidth wrap never engages. Every one of those was
  // observed on the first real PDF.
  const QFontMetrics headerMetrics{_headerFont, &device};
  const QFontMetrics bodyMetrics{_bodyFont, &device};

  _metrics.printWidthPx  = areaPx.width();
  _metrics.printHeightPx = areaPx.height();
  // lineSpacing() is Qt's equivalent of GDI's tmHeight + tmExternalLeading.
  _metrics.bodyLineHeightPx = static_cast<int>(
    // NOLINTNEXTLINE(bugprone-incorrect-roundings): a length, never negative
    static_cast<float>(bodyMetrics.lineSpacing()) * _ink.body.lineSpacing + 0.5F);
  _metrics.headerLineHeightPx = headerMetrics.lineSpacing();
  _metrics.charWidthPx = 0 < bodyMetrics.averageCharWidth()
                           ? bodyMetrics.averageCharWidth() : 1;
  _metrics.spacingPx = static_cast<int>(
    // NOLINTNEXTLINE(bugprone-incorrect-roundings): a length, never negative
    FURNITURE_GAP_POINTS * static_cast<float>(dpi) / 72.0F + 0.5F);

  // Weight of the header and footer separator rules and the print-area outline:
  // fview::hairlineWidthPixels(), which is 1/600 in or one device dot, whichever is WIDER.
  //
  // Not a device-pixel count: one printer can report 600 dpi to Windows and 1200 to CUPS,
  // so "one pixel" is two different physical marks. A physical unit is what makes two
  // platforms comparable; measured on paper, 1/600 in reads best on both. It also still does the right thing at the other end of the range this engine serves —
  // 1 px in the settings preview, where the device is a ~96 dpi widget.
  _ruleWidthPx = fview::hairlineWidthPixels(dpi, dpi);

  _layout = fview::computePageLayout(_metrics, _page, _titles.size());

  // Log the resolved metrics: this is the one place where a plausible-looking but
  // wrong input silently produces a ruined page, and the numbers are meaningless to
  // eyeball anywhere else. A line height that is not roughly (points * dpi / 72) is
  // the signature of metrics taken against the wrong device.
  SPDLOG_DEBUG("QtPrintEngine: dpi={} print={}x{} bodyLine={} headerLine={} charW={} "
              "spacing={} linesPerPage={} charsPerLine={}",
              dpi, _metrics.printWidthPx, _metrics.printHeightPx,
              _metrics.bodyLineHeightPx, _metrics.headerLineHeightPx,
              _metrics.charWidthPx, _metrics.spacingPx,
              _layout.linesPerPage, _layout.charsPerLine);
}

QFont QtPrintEngine::bodyFontFor(const fview::PrintRunStyle& style) const
{
  QFont font{_bodyFont};
  if (style.bold)
  {
    font.setWeight(QFont::Bold);
  }
  // Guarded, like the bold above it. setItalic(false) writes UPRIGHT, so an unguarded call
  // discarded an italic chosen for the page body font on every run that was not itself
  // italic — which is nearly all of them. An element's emphasis is added to the surface
  // font, never assigned over it, as in the bold branch.
  if (style.italic)
  {
    font.setItalic(true);
  }
  return font;
}

void QtPrintEngine::paintFurnitureLine(QPainter& painter, const std::string& text,
                                       int yTop) const
{
  const fview::HeaderSections sections{fview::splitSections(text)};
  const QRect band{0, yTop, _metrics.printWidthPx, _metrics.headerLineHeightPx};

  painter.setFont(_headerFont);
  painter.setPen(toQColor(fview::headerStyle(_ink.furniture).colour));

  if (!sections.left.empty())
  {
    painter.drawText(band, Qt::AlignLeft | Qt::AlignVCenter,
                     QString::fromStdString(sections.left));
  }
  if (!sections.center.empty())
  {
    painter.drawText(band, Qt::AlignHCenter | Qt::AlignVCenter,
                     QString::fromStdString(sections.center));
  }
  if (!sections.right.empty())
  {
    painter.drawText(band, Qt::AlignRight | Qt::AlignVCenter,
                     QString::fromStdString(sections.right));
  }
}

void QtPrintEngine::paintHeader(QPainter& painter,
                                const fview::PlaceholderValues& values) const
{
  if (0 == _layout.headerHeightPx)
  {
    return;
  }

  paintFurnitureLine(painter, fview::expandPlaceholders(_page.header.text, values), 0);

  // The rule needs its own pen: paintFurnitureLine() above leaves a text pen behind, and a
  // pen built from a colour is one device pixel wide — a hairline at print resolution.
  QPen rule{toQColor(fview::headerStyle(_ink.furniture).colour)};
  rule.setWidth(_ruleWidthPx);
  painter.setPen(rule);
  painter.drawLine(0, _layout.headerSeparatorY,
                   _metrics.printWidthPx, _layout.headerSeparatorY);
}

void QtPrintEngine::paintFooter(QPainter& painter,
                                const fview::PlaceholderValues& values) const
{
  if (0 == _layout.footerHeightPx)
  {
    return;
  }

  // paintFurnitureLine() sets the header/footer pen before this draws — call it first,
  // matching paintHeader() above, so the rule doesn't inherit whatever pen the last
  // body line left behind (red after an error line, the bookmark colour, etc.).
  paintFurnitureLine(painter, fview::expandPlaceholders(_page.footer.text, values),
                     _layout.footerY);

  QPen rule{toQColor(fview::headerStyle(_ink.furniture).colour)};
  rule.setWidth(_ruleWidthPx);
  painter.setPen(rule);
  painter.drawLine(0, _layout.footerSeparatorY,
                   _metrics.printWidthPx, _layout.footerSeparatorY);
}

void QtPrintEngine::paintTitles(QPainter& painter) const
{
  if (0 == _layout.titleHeightPx)
  {
    return;
  }

  const fview::PrintRunStyle style{fview::titleStyle(_ink.body)};
  painter.setFont(bodyFontFor(style));
  painter.setPen(toQColor(style.colour));

  int y{_layout.headerHeightPx};
  for (const auto& title : _titles)
  {
    const QRect row{0, y, _metrics.printWidthPx, _metrics.bodyLineHeightPx};
    painter.drawText(row, Qt::AlignLeft | Qt::AlignVCenter,
                     QString::fromStdString(title.text));
    y += _metrics.bodyLineHeightPx;
  }
}

void QtPrintEngine::paintBodyLine(QPainter& painter, const fview::FormattedLine& line,
                                  int lineIndex, bool isBookmarked) const
{
  const fview::PrintRunStyle style{
    fview::pickPrintStyle(line.information, isBookmarked, _ink.body)};

  painter.setFont(bodyFontFor(style));
  painter.setPen(toQColor(style.colour));

  const int y{_layout.bodyTopPx + lineIndex * _metrics.bodyLineHeightPx};
  const QRect row{0, y, _metrics.printWidthPx, _metrics.bodyLineHeightPx};
  painter.drawText(row, Qt::AlignLeft | Qt::AlignVCenter,
                   QString::fromUtf8(line.text.data(),
                                     static_cast<qsizetype>(line.text.size())));
}

void QtPrintEngine::paintPrintAreaBox(QPainter& painter) const
{
  if (!_page.showPrintAreaBox)
  {
    return;
  }

  // A thin solid line at ~25% grey, not a fat pale one: a pale fill dithers into a
  // dotted line on a mono printer. Inset by 1 px so it cannot be clipped away.
  QPen pen{QColor{191, 191, 191}};
  pen.setWidth(_ruleWidthPx);
  painter.setPen(pen);
  painter.setBrush(Qt::NoBrush);
  painter.drawRect(0, 0, _metrics.printWidthPx - 1, _metrics.printHeightPx - 1);
}
