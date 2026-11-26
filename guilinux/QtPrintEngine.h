// QtPrintEngine.h
// Turns a paint device into fview::PageMetrics, then paints one page through
// fview::computePageLayout(). Owns every Qt type in the print path; the arithmetic
// lives in common/ and is tested there.
//
// Two constructors, one body: the printer builds pages for paper, the device+area one
// builds them for the settings preview at the widget's own resolution. The preview
// deliberately does NOT scale a printer-resolution page down — 10 pt body text off a
// 600 dpi engine lands at about 6 px in a 470 px panel, which is unreadable. Same
// arithmetic, different metrics source; both funnel through resolveMetrics().

#pragma once

#include <vector>

#include <QFont>
#include <QSize>

#include <FormattedData.h>
#include <PrintHeaderText.h>
#include <PrintLayout.h>
#include <PrintStyle.h>
#include <Settings.h>

class QPainter;
class QPaintDevice;
class QPrinter;

class QtPrintEngine
{
public:
  /// @brief Resolve metrics from a configured printer.
  /// @details Construct on the GUI thread: this is where QFont and QFontMetrics are
  ///          touched, keeping QFontDatabase off the worker.
  QtPrintEngine(const QPrinter& printer,
                fview::SheetLayout page,
                fview::style::Appearance::Page appearance,
                std::vector<fview::Title> titles);

  /// @brief Resolve metrics from any paint device and a printable area, for the settings
  ///        preview. @p areaPx is the area to lay a page out in — the panel's size, not a
  ///        sheet's — so linesPerPage comes out small and the body is naturally truncated.
  ///        Construct on the GUI thread, as above.
  QtPrintEngine(const QPaintDevice& device, QSize areaPx,
                fview::SheetLayout page,
                fview::style::Appearance::Page appearance,
                std::vector<fview::Title> titles);

  [[nodiscard]] const fview::PageLayout& layout() const { return _layout; }
  [[nodiscard]] const fview::PageMetrics& metrics() const { return _metrics; }
  /// Pen width used for the separator rules and the print-area outline, device pixels.
  /// Exposed so the test page can print it beside its own box width — line weight is being
  /// tuned by eye, and the two are only comparable if the sheet states both.
  [[nodiscard]] int ruleWidthPixels() const { return _ruleWidthPx; }

  void paintHeader(QPainter& painter, const fview::PlaceholderValues& values) const;
  void paintFooter(QPainter& painter, const fview::PlaceholderValues& values) const;
  void paintTitles(QPainter& painter) const;
  void paintBodyLine(QPainter& painter, const fview::FormattedLine& line,
                     int lineIndex, bool isBookmarked) const;
  /// Faint outline of the print area. Call last: a long body line would paint over it.
  void paintPrintAreaBox(QPainter& painter) const;

private:
  void resolveMetrics(const QPaintDevice& device, QSize areaPx, int dpi);
  [[nodiscard]] QFont bodyFontFor(const fview::PrintRunStyle& style) const;
  void paintFurnitureLine(QPainter& painter, const std::string& text, int yTop) const;

  fview::SheetLayout _page{};
  fview::style::Appearance::Page _ink{};
  std::vector<fview::Title> _titles{};
  fview::PageMetrics _metrics{};
  fview::PageLayout _layout{};
  QFont _headerFont{};
  QFont _bodyFont{};
  /// Pen width for the separator rules and the print-area outline, resolved from the
  /// device's resolution so it is a physical weight rather than a pixel count.
  int _ruleWidthPx{1};
};
