#include "PrintPreview.h"

#include "QtPrintEngine.h"

#include <algorithm>
#include <vector>

#include <QPaintEvent>
#include <QPainter>

#include <FormattedData.h>  // common
#include <StyleSample.h>    // common

namespace
{

constexpr int PAGE_INSET_PX{8};

/// Fonts are never scaled below this, so a pathological panel size cannot ask for a 0 pt
/// font that Qt then renders at some default of its own choosing.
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
/// @details Both axes are measured and the tighter wins. Height is usually the binding one,
///          and it is the one that matters: each sample line demonstrates a different
///          element, so a preview that drops the last three lines has stopped showing the
///          error, incomplete and bookmark colours the user is editing. Width matters too —
///          a clipped line hides the right-hand columns — so the fit takes the smaller.
///          At ordinary sizes this returns 1 and the preview renders at true size.
[[nodiscard]] float fitScale(const QtPrintEngine& engine,
                             const fview::SampleDocument& document, QSize area)
{
  const fview::PageLayout& layout{engine.layout()};
  const fview::PageMetrics& metrics{engine.metrics()};

  size_t widestChars{document.title.size()};
  for (const fview::SampleLine& line : document.lines)
  {
    widestChars = std::max(widestChars, line.text.size());
  }

  const int neededWidth{static_cast<int>(widestChars) * metrics.charWidthPx};
  const int neededHeight{layout.headerHeightPx + layout.titleHeightPx + layout.footerHeightPx
                         + static_cast<int>(document.lines.size())
                             * metrics.bodyLineHeightPx};

  float scale{1.0F};
  if (0 < neededWidth)
  {
    scale = std::min(scale, static_cast<float>(area.width()) /
                              static_cast<float>(neededWidth));
  }
  if (0 < neededHeight)
  {
    scale = std::min(scale, static_cast<float>(area.height()) /
                              static_cast<float>(neededHeight));
  }
  return scale;
}

}  // namespace

PrintPreview::PrintPreview(const fview::SheetLayout& page,
                           const fview::style::Appearance::Page& ink,
                           QWidget* parent)
  : QWidget{parent}, _page{page}, _ink{ink}
{
  setAutoFillBackground(true);
  QPalette palette{this->palette()};
  palette.setColor(QPalette::Window, Qt::white);
  setPalette(palette);
  setMinimumSize(430, 280);
}

void PrintPreview::paintEvent(QPaintEvent* event)
{
  QWidget::paintEvent(event);

  const fview::SampleDocument document{fview::sampleDocument(_ink.body, fview::SampleMedium::Page)};

  // Title lines are the engine's, not the body's, so the sample's title travels as one —
  // and only when the user asked for titles, so the checkbox is self-demonstrating.
  std::vector<fview::Title> titles{};
  if (_page.showTitles)
  {
    titles.push_back(fview::Title{document.title});
  }

  const QRect area{rect().adjusted(PAGE_INSET_PX, PAGE_INSET_PX,
                                   -PAGE_INSET_PX, -PAGE_INSET_PX)};
  if (area.width() <= 0 || area.height() <= 0)
  {
    return;
  }

  // Two passes, deliberately. The first engine answers how big the sample comes out at the
  // configured font sizes; if it does not fit, the fonts are scaled and a second engine is
  // built from them. Scaling the FONTS rather than the resolution is what actually shrinks
  // the text: QFontMetrics takes its dpi from the paint device, so handing the engine a
  // smaller dpi would move the bands without moving the glyphs inside them.
  fview::style::Appearance::Page scaled{_ink};
  {
    const QtPrintEngine probe{*this, area.size(), _page, _ink, titles};
    if (const float scale{fitScale(probe, document, area.size()) * FIT_SAFETY};
        scale < 1.0F)
    {
      scaled.furniture.font.size =
        std::max(MINIMUM_PREVIEW_POINTS, _ink.furniture.font.size * scale);
      scaled.body.font.size =
        std::max(MINIMUM_PREVIEW_POINTS, _ink.body.font.size * scale);
    }
  }

  const QtPrintEngine engine{*this, area.size(), _page, scaled, titles};

  QPainter painter{this};

  // An accent marking where the sample's page sits, drawn before the translate so it frames
  // the whole panel. Without it the preview floats on the dialog background with no edge,
  // which reads as unfinished rather than as a page.
  painter.setPen(palette().mid().color());
  painter.setBrush(Qt::NoBrush);
  painter.drawRect(rect().adjusted(0, 0, -1, -1));

  painter.translate(area.topLeft());

  // Called exactly as QtPrintJob calls them, unguarded: each paint method already returns
  // early when its band has zero height, which is what showHeader/showFooter/showTitles
  // resolve to inside computePageLayout(). Guarding again here would be a second, divergent
  // copy of that decision.
  engine.paintHeader(painter, document.values);
  engine.paintTitles(painter);

  // Truncation is the layout's decision, not a magic number here: linesPerPage falls out of
  // the panel's height, so a shorter panel simply shows fewer lines. The print-area outline
  // is deliberately not drawn — it would trace this panel's edge, which says nothing about
  // the user's margins.
  const int linesToDraw{
    std::min(engine.layout().linesPerPage, static_cast<int>(document.lines.size()))};
  for (int index{0}; index < linesToDraw; ++index)
  {
    const fview::SampleLine& sample{document.lines[static_cast<size_t>(index)]};
    const fview::FormattedLine line{.information = printInformation(sample), .text = sample.text};
    engine.paintBodyLine(painter, line, index, sample.isBookmarked);
  }

  engine.paintFooter(painter, document.values);

  // Last, as QtPrintJob draws it, and for the same reason: a long body line would otherwise
  // paint over it. It self-guards on showPrintAreaBox. Here it traces the sample's own paint
  // area rather than a sheet's, which is what makes the checkbox visible at all.
  engine.paintPrintAreaBox(painter);
}
