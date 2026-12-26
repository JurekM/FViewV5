#include "DisplayPreview.h"

#include "DisplayStyleQt.h"
#include "LineRenderer.h"

#include <algorithm>

#include <QPaintEvent>
#include <QPainter>

#include <LineCache.h>       // common
#include <ScrollModel.h>     // common
#include <StdBookmarkStore.h> // common
#include <StyleSample.h>     // common

namespace
{

/// A resolved fallback for a metric that would otherwise be 0 before the first font is
/// created — same guard ContentView::paintEvent() applies.
[[nodiscard]] float orFallback(float value, float fallback)
{
  return 0 < value ? value : fallback;
}

}  // namespace

DisplayPreview::DisplayPreview(const fview::Settings& working, QWidget* parent)
  : QWidget{parent}, _working{working}
{
  // No setMinimumSize() here: SettingsDialog.cpp sets it right after constructing this
  // widget, which is the call that actually governs — a value set here would just be
  // immediately overwritten.
}

void DisplayPreview::refresh()
{
  update();
}

void DisplayPreview::paintEvent(QPaintEvent* event)
{
  QWidget::paintEvent(event);

  DisplayStyleQt style{};
  style.applySettings(_working.appearance, _working.appearance.display.body.lineSpacing);

  // The table's numbers are a readout of the surface being edited, so the document is built
  // from it on every paint.
  const fview::SampleDocument document{
    fview::sampleDocument(_working.appearance.display.body, fview::SampleMedium::Display)};

  fview::LineCacheT<char> cache{};
  cache.openBatch();
  cache.addBlock(fview::sampleBlock(document));
  cache.closeBatch();

  const auto offsets{fview::sampleLineOffsets(document)};
  const uint64_t sampleSize{offsets.back().nextOffset};

  fview::ScrollModelT<char> model{cache};
  model.setLayout(fview::LayoutConfig::fromSettings(_working.layout.display));
  (void)model.restart(sampleSize, 0);   // (fileSize, offset) — no path parameter

  fview::StdBookmarkStore bookmarks{};
  std::vector<fview::MatchHighlight> highlights{};
  fview::SelectionStateT<char> selection{};
  for (size_t index{0}; index < document.lines.size(); ++index)
  {
    const fview::SampleLine& sample{document.lines[index]};
    if (sample.isBookmarked)
    {
      bookmarks.set(offsets[index].fileOffset);
    }
    if (sample.isCurrentLine)
    {
      model.setCurrentLine(offsets[index].fileOffset);
    }
    // A span row's span covers its two hex cells, so the numbers sit in the colours they
    // describe and the description stays on the line's own.
    if (sample.isSearchMatch || sample.isActiveSearchMatch)
    {
      highlights.push_back(fview::MatchHighlight{
        .lineOffset = offsets[index].fileOffset, .wcharStart = 0,
        .wcharLength = fview::SAMPLE_SPAN_COLUMNS, .isActive = sample.isActiveSearchMatch});
    }
    if (sample.isSelected)
    {
      selection.anchor = fview::SelectionPoint{.lineOffset = offsets[index].fileOffset, .charIndex = 0};
      selection.active = fview::SelectionPoint{.lineOffset = offsets[index].fileOffset,
                                               .charIndex = fview::SAMPLE_SPAN_COLUMNS};
      selection.hasSelection = true;
    }
  }

  QPainter painter{this};
  painter.setFont(style.font());
  painter.fillRect(rect(), style.backgroundColor());

  // Mirrors the geometry setup inline in ContentView::paintEvent() — there is no separate
  // computeGeometry() to call — built from this widget's own size rather than a viewport's.
  // renderLines() does not paint the background or the gutter column, which is why both are
  // done here first, exactly as ContentView's paint pass does before it calls renderLines().
  const float lineHeight{orFallback(style.lineHeight(), 10.0F)};
  const float charWidth{orFallback(style.charWidth(), 8.0F)};
  const float vpWidth{static_cast<float>(width())};
  const float vpHeight{static_cast<float>(std::max(height(), 0))};
  const bool showGutter{_working.layout.display.showGutter};

  // The live view's own pair, so the preview's gutter cannot drift from the window's.
  const float offsetGutterWidth{gutterWidth(showGutter, charWidth)};
  paintGutterColumn(painter, style, offsetGutterWidth, vpHeight);

  ViewportGeometry geom{};
  geom.lineHeight = lineHeight;
  geom.charWidth = charWidth;
  geom.yMax = vpHeight;
  geom.textClipLeft = showGutter ? offsetGutterWidth + 1.0F : 0.0F;
  geom.viewportWidth = vpWidth;
  geom.topMargin = static_cast<float>(_working.layout.display.topMargin);
  // No horizontal-offset term here (unlike ContentView's geom.textLeft): the preview never
  // scrolls sideways.
  geom.textLeft = offsetGutterWidth + fview::TEXT_MARGIN_DIP;

  // The pinned band, through the live view's own painter — which is why renderTitleBand()
  // sits in LineRenderer.h beside renderLines() rather than inside ContentView, out of a
  // dialog's reach, where the Display tab's Title row would preview as plain text.
  //
  // Gated on layout.display.showTitles, matching the Print tab's preview, which follows its
  // own "Show titles on every page" checkbox. Shown unconditionally first, on the argument
  // that a style sample should demonstrate every element regardless — but the two previews
  // then behaved differently on one dialog, and that was the defect. The checkbox is on this tab, directly above the grid, so a Title row that
  // previews only when titles are on is discoverable rather than dead.
  const std::vector<std::string> titles{document.title};
  const bool showTitles{_working.layout.display.showTitles};
  const float bandHeight{titleBandHeight(titles, showTitles, lineHeight)};
  renderTitleBand(painter, titles, showTitles, style, lineHeight, geom.textLeft, vpWidth,
                  geom.topMargin);

  // One quantity on both sides: the band's height is added to where the body starts and
  // taken off the room it has. ContentView does the same, and those two disagreeing by a
  // line is what spins a repaint loop.
  geom.topMargin += bandHeight;
  geom.yMax = std::max(0.0F, geom.yMax - bandHeight);

  (void)renderLines(painter, geom, model, style, bookmarks, highlights, &selection);
}
