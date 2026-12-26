#include "QtTestPage.h"

#include <algorithm>
#include <array>
#include <string>
#include <vector>

#include <QMarginsF>
#include <QObject>
#include <QPainter>
#include <QPen>
#include <QPrintDialog>
#include <QRect>
#include <QWidget>

#include <FormattedData.h>   // common
#include <PrintTestPage.h>   // common
#include <StyleSample.h>     // common
#include <spdlog/spdlog.h>

#include "QtPrintEngine.h"

namespace
{

/// The two boxes are the measurement, so they print BLACK: grey ones are too faint to use.
constexpr int BOX_GREY{0};

/// The band rules stay grey — they are secondary evidence, and a reader must never confuse
/// a band boundary for the print area. Mid grey, not the near-white this started at, so
/// "subordinate" does not mean "invisible".
constexpr int BAND_GREY{128};

/// A HAIRLINE for both boxes and the band rules: fview::hairlineWidthPixels(), 1/600 in or
/// one device dot, whichever is WIDER. Taken at each use site, because it depends on the
/// device's resolution and this file draws on more than one.
///
/// Pixels are the wrong unit for it, in both directions:
///
///   * `setWidth(1)` is one DEVICE pixel. A print job runs in QPrinter::HighResolution's
///     1200 dpi logical space, so that is 1/1200 in — about 0.02 mm.
///   * 0.01 in comes out about 0.25 mm, far too heavy for an instrument you hold a ruler
///     against.
///
/// Grey lines are no good either: a laser halftones grey into a broken thread. And one
/// printer can report 600 dpi to Windows and 1200 to CUPS, so "one pixel" is two different
/// physical marks. A physical width, 1/600 in, is the rule both platforms share.

constexpr float MM_PER_INCH{25.4F};

/// Dash and dot geometry in MILLIMETRES, because Qt's is not. A QPen's dash pattern is
/// specified in units of the PEN'S WIDTH, so Qt::DashLine (4 on, 2 off) shrinks as the pen
/// is thinned: taking the boxes from 0.08 mm to 0.042 mm also halves the dash period, to
/// roughly 0.17 mm on and 0.085 mm off. That is at the floor of what a laser printer can
/// place, so the dashes smear into each other and the outer box reads as a solid line with a
/// shadow rather than as a dashed one. A dashed box that stops looking
/// dashed has stopped being the instrument it was drawn to be, so the pattern is pinned to
/// physical lengths and divided back out by the pen width below.
constexpr float DASH_ON_MM{1.5F};
constexpr float DASH_OFF_MM{0.8F};
constexpr float DOT_ON_MM{0.15F};
constexpr float DOT_OFF_MM{0.6F};

/// The line-width comb: one short segment per width, all in the same black, on the same
/// sheet, through the same fuser pass, so WIDTH is the only variable. Tuning line weight
/// across separate prints kept confounding it with something else — a magenta furniture
/// colour on one sheet, a shrinking dash period on another — and each round cost a sheet
/// and a reprint. These are device pixels, deliberately, because that is the unit the
/// printer actually resolves; the labels give the millimetres.
constexpr std::array<int, 6> COMB_WIDTHS_PX{1, 2, 3, 4, 6, 8};

/// Length of each comb segment, and the column its left end sits at.
constexpr float COMB_LENGTH_MM{30.0F};
constexpr int COMB_LABEL_COLUMNS{22};

/// @brief A physical length in millimetres, as device pixels, never thinner than one.
/// @details Named for the conversion it performs, not for what the caller does with the
///          result — the comb calls this on COMB_LENGTH_MM, a segment LENGTH, not a pen
///          width, so a name that said "line width" was wrong for that call site even
///          though the arithmetic is identical. The `std::max(1, …)` floor still applies:
///          a zero-length line at very low dpi would otherwise vanish rather than draw as
///          the shortest visible mark.
[[nodiscard]] int millimetresToPixels(float millimetres, int dpi)
{
  // NOLINTNEXTLINE(bugprone-incorrect-roundings): a length, never negative
  return std::max(1, static_cast<int>((millimetres * static_cast<float>(dpi) / MM_PER_INCH)
                                      + 0.5F));
}

/// @brief Rows the comb needs at the foot of the page: a heading plus one per width.
[[nodiscard]] int combRowCount()
{
  return static_cast<int>(COMB_WIDTHS_PX.size()) + 2;
}

/// @brief Leading spaces that clear the line number a reserved row still prints.
/// @details The reserved rows are blank of CONTENT but keep their numbers — that is what
///          preserves the last-number-equals-linesPerPage check — so anything drawn into
///          them through paintBodyLine(), which always starts at x = 0, has to step over
///          the number first. Mirrors testPageBody()'s own digit rule: at least three
///          digits, widening for a longer page, then one space.
[[nodiscard]] std::string numberIndent(int linesPerPage)
{
  const size_t digits{
    std::max<size_t>(3, std::to_string(std::max(0, linesPerPage)).size())};
  return std::string(digits + 1, ' ');
}

/// @brief Give @p pen a dash pattern of a fixed PHYSICAL length, whatever its width.
/// @details Qt measures dash patterns in pen widths, so the raw millimetre lengths are
///          divided by the width to cancel that out. setDashPattern() switches the pen to
///          CustomDashLine on its own, so no setStyle() call is needed or wanted after it.
void applyPhysicalDashes(QPen& pen, float onMm, float offMm, int dpi)
{
  const float width{static_cast<float>(std::max(1, pen.width()))};
  const float onPx{onMm * static_cast<float>(dpi) / MM_PER_INCH / width};
  const float offPx{offMm * static_cast<float>(dpi) / MM_PER_INCH / width};
  pen.setDashPattern({qreal{onPx}, qreal{offPx}});
}

[[nodiscard]] int toPixels(float inches, int dpi)
{
  // NOLINTNEXTLINE(bugprone-incorrect-roundings): a length, never negative
  return static_cast<int>((inches * static_cast<float>(dpi)) + 0.5F);
}

[[nodiscard]] fview::Margins toMargins(const QMarginsF& margins)
{
  return fview::Margins{.left = static_cast<float>(margins.left()),
                        .top = static_cast<float>(margins.top()),
                        .right = static_cast<float>(margins.right()),
                        .bottom = static_cast<float>(margins.bottom())};
}

void drawBox(QPainter& painter, const QRect& box, Qt::PenStyle style, int grey, int dpi)
{
  QPen pen{QColor{grey, grey, grey}};
  pen.setWidth(fview::hairlineWidthPixels(dpi, dpi));
  if (Qt::SolidLine == style)
  {
    pen.setStyle(style);
  }
  else
  {
    applyPhysicalDashes(pen, DASH_ON_MM, DASH_OFF_MM, dpi);
  }
  painter.setPen(pen);
  painter.setBrush(Qt::NoBrush);
  painter.drawRect(box);
}

/// The band boundaries computePageLayout() produced, drawn where it put them. The header
/// and footer separator rules are NOT drawn here — paintHeader() and paintFooter() already
/// draw those, and a second copy at the same y would be a second opinion about the same
/// number.
void drawBands(QPainter& painter, const QtPrintEngine& engine, int dpi)
{
  const fview::PageLayout& layout{engine.layout()};
  const int width{engine.metrics().printWidthPx};

  QPen pen{QColor{BAND_GREY, BAND_GREY, BAND_GREY}};
  pen.setWidth(fview::hairlineWidthPixels(dpi, dpi));
  applyPhysicalDashes(pen, DOT_ON_MM, DOT_OFF_MM, dpi);
  painter.setPen(pen);

  for (const int y : {layout.headerHeightPx, layout.bodyTopPx, layout.bodyBottomPx})
  {
    if (0 < y)
    {
      painter.drawLine(0, y, width, y);
    }
  }
}

/// @brief Draw the comb into the rows testPageBody() left blank at the foot of the page.
/// @details Labels go through paintBodyLine(), the same call the rest of the body uses, so
///          they pick up the body font and the body element's colour rather than inventing
///          their own. The segments are drawn in pure black regardless: the comb answers a
///          question about line WEIGHT, and a coloured line would halftone and confound it,
///          which is exactly what a magenta furniture rule does.
void drawWidthComb(QPainter& painter, const QtPrintEngine& engine, int dpi)
{
  const fview::PageLayout& layout{engine.layout()};
  const fview::PageMetrics& metrics{engine.metrics()};
  const int firstRow{layout.linesPerPage - combRowCount()};
  if (firstRow < 0)
  {
    return;
  }

  const std::string indent{numberIndent(layout.linesPerPage)};

  const std::string headingText{indent
                                + "line width comb - same ink, same pass, width is the "
                                  "only variable:"};
  const fview::FormattedLine heading{.information = fview::LineInformation{}, .text = headingText};
  engine.paintBodyLine(painter, heading, firstRow, false);

  const int lengthPx{millimetresToPixels(COMB_LENGTH_MM, dpi)};
  const int startX{COMB_LABEL_COLUMNS * metrics.charWidthPx};

  for (size_t index{0}; index < COMB_WIDTHS_PX.size(); ++index)
  {
    const int width{COMB_WIDTHS_PX[index]};
    const int row{firstRow + static_cast<int>(index) + 2};

    const std::string label{indent + "  " + std::to_string(width) + " px = "
                            + std::to_string(static_cast<double>(width) * 25.4
                                             / static_cast<double>(0 < dpi ? dpi : 1))
                                .substr(0, 5)
                            + " mm"};
    const fview::FormattedLine line{.information = fview::LineInformation{}, .text = label};
    engine.paintBodyLine(painter, line, row, false);

    // Vertically centred in its own row, so the segments sit on an even ladder and two
    // neighbouring weights can be compared without the eye correcting for drift.
    const int y{layout.bodyTopPx + (row * metrics.bodyLineHeightPx)
                + (metrics.bodyLineHeightPx / 2)};

    QPen pen{QColor{0, 0, 0}};
    pen.setWidth(width);
    pen.setStyle(Qt::SolidLine);
    painter.setPen(pen);
    painter.drawLine(startX, y, startX + lengthPx, y);
  }
}

}  // namespace

bool printTestPage(QWidget* parent, QPageLayout& sessionLayout,
                    QPrinter::PaperSource& sessionPaperSource,
                    const fview::SheetLayout& page,
                    const fview::style::Appearance::Page& appearance,
                    const std::vector<fview::Title>& titles)
{
  QPrinter printer{QPrinter::HighResolution};
  if (!printer.setPageLayout(sessionLayout))
  {
    SPDLOG_WARN("printTestPage: printer rejected the session page layout; using its default");
  }
  printer.setPaperSource(sessionPaperSource);

  QPrintDialog dialog{&printer, parent};
  dialog.setOption(QAbstractPrintDialog::PrintPageRange, false);
  dialog.setWindowTitle(QObject::tr("Print Test Page"));
  if (dialog.exec() != QDialog::Accepted)
  {
    return false;
  }

  sessionLayout = printer.pageLayout();
  sessionPaperSource = printer.paperSource();

  // Construct the engine BEFORE setFullPage(true). setFullPage() switches the page layout
  // into QPageLayout::FullPageMode, after which paintRectPixels() returns the whole SHEET
  // instead of the margined area — the engine would then lay its bands out for the paper
  // and the test page would measure something no ordinary page ever prints. Everything
  // below reads the layout in its standard mode, once, before the flip.
  const int dpi{printer.resolution()};
  const QRect paintRect{printer.pageLayout().paintRectPixels(dpi)};
  const QRect paperRect{printer.pageLayout().fullRectPixels(dpi)};

  QPageLayout inches{printer.pageLayout()};
  inches.setUnits(QPageLayout::Inch);
  const QMarginsF minimumMargins{inches.minimumMargins()};
  const QMarginsF effectiveMargins{inches.margins()};

  const QtPrintEngine engine{printer, page, appearance, titles};

  fview::TestPageFacts facts{};
  facts.dpi = dpi;
  facts.paperWidthPx = paperRect.width();
  facts.paperHeightPx = paperRect.height();
  facts.printWidthPx = engine.metrics().printWidthPx;
  facts.printHeightPx = engine.metrics().printHeightPx;
  facts.requested = page.margins;
  facts.minimum = toMargins(minimumMargins);
  facts.effective = toMargins(effectiveMargins);
  facts.linesPerPage = engine.layout().linesPerPage;
  facts.charsPerLine = engine.layout().charsPerLine;
  facts.boxLinePixels = fview::hairlineWidthPixels(dpi, dpi);
  facts.ruleLinePixels = engine.ruleWidthPixels();

  // Logged because a wrong number here prints as a confident, wrong measurement. The
  // translate is derived two ways — from paintRect's own origin and from the effective
  // margins — and they must agree; if they ever do not, this line is the evidence.
  SPDLOG_INFO("printTestPage: dpi={} paper={}x{} paint={}x{}+{}+{} marginPx=({},{}) "
              "minMargin=({:.3f},{:.3f},{:.3f},{:.3f}) lines={} chars={}",
              dpi, paperRect.width(), paperRect.height(), paintRect.width(),
              paintRect.height(), paintRect.x(), paintRect.y(),
              toPixels(facts.effective.left, dpi), toPixels(facts.effective.top, dpi),
              minimumMargins.left(), minimumMargins.top(), minimumMargins.right(),
              minimumMargins.bottom(), facts.linesPerPage, facts.charsPerLine);

  const std::vector<std::string> body{
    fview::testPageBody(facts.charsPerLine, facts.linesPerPage,
                        fview::testPageLegend(facts), combRowCount())};
  if (body.empty())
  {
    SPDLOG_ERROR("printTestPage: no room for any line on the page");
    return false;
  }

  printer.setFullPage(true);

  QPainter painter;
  if (!painter.begin(&printer))
  {
    SPDLOG_ERROR("printTestPage: QPainter::begin failed");
    return false;
  }

  // Paper coordinates, before the translate. The paper edge itself is deliberately not
  // drawn: a box there is by definition inside the non-printable border and could never
  // appear, so it would only ever read as a broken line.
  const QRect minimumBox{
    toPixels(facts.minimum.left, dpi), toPixels(facts.minimum.top, dpi),
    paperRect.width() - toPixels(facts.minimum.left + facts.minimum.right, dpi) - 1,
    paperRect.height() - toPixels(facts.minimum.top + facts.minimum.bottom, dpi) - 1};
  drawBox(painter, minimumBox, Qt::DashLine, BOX_GREY, dpi);
  drawBox(painter, QRect{paintRect.x(), paintRect.y(), paintRect.width() - 1,
                         paintRect.height() - 1},
          Qt::SolidLine, BOX_GREY, dpi);

  // From here down, production coordinates: PageLayout is relative to the print area's
  // top-left, which this translate puts under the origin.
  painter.translate(paintRect.topLeft());

  const fview::PlaceholderValues& values{fview::sampleValues()};
  engine.paintHeader(painter, values);
  engine.paintTitles(painter);
  drawBands(painter, engine, dpi);

  // Clipped to the body band exactly as QtPrintJob clips it, so a line that overruns the
  // page is cut where a real line would be cut.
  painter.setClipRect(0, engine.layout().bodyTopPx, engine.metrics().printWidthPx,
                      engine.layout().bodyBottomPx - engine.layout().bodyTopPx);
  for (size_t index{0}; index < body.size(); ++index)
  {
    const fview::FormattedLine line{.information = fview::LineInformation{}, .text = body[index]};
    engine.paintBodyLine(painter, line, static_cast<int>(index), false);
  }
  drawWidthComb(painter, engine, dpi);
  painter.setClipping(false);

  engine.paintFooter(painter, values);

  // paintPrintAreaBox() is deliberately NOT called: the solid box above is already at
  // exactly those coordinates, and honouring showPrintAreaBox here would let the checkbox
  // switch off the very instrument the user asked for.

  painter.end();
  SPDLOG_DEBUG("printTestPage: printed one page");
  return true;
}
