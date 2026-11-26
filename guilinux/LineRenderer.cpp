#include "LineRenderer.h"

#include <algorithm>

#include <QString>

using fview::GUTTER_MARGIN_DIP;
using fview::MAX_FILE_OFFSET;

/// The states a whole line carries, as opposed to the spans within it.
/// Error/incomplete/title are mutually exclusive line classes; bookmark and
/// current-line stack freely on top of any of them.
[[nodiscard]] fview::style::StateSet lineStates(const fview::LineInformation& information,
                                                bool isBookmarked, bool isCurrentLine)
{
  fview::style::StateSet states;
  if (information.isErrorMessage)
  {
    states.set(static_cast<size_t>(fview::style::ElementId::Error));
  }
  else if (information.isIncomplete)
  {
    states.set(static_cast<size_t>(fview::style::ElementId::Incomplete));
  }
  if (isBookmarked)
  {
    states.set(static_cast<size_t>(fview::style::ElementId::Bookmark));
  }
  if (isCurrentLine)
  {
    states.set(static_cast<size_t>(fview::style::ElementId::CurrentLine));
  }
  return states;
}

/// The search highlights that fall on one line, as character spans.
/// MatchHighlight carries wchar positions on Windows; in the Qt build the cache is
/// UTF-8 and these are QString character indices, which is what the runs need.
[[nodiscard]] std::vector<fview::style::MatchSpan> matchSpans(
  const std::vector<fview::MatchHighlight>& highlights, uint64_t lineOffset)
{
  std::vector<fview::style::MatchSpan> spans;
  for (const fview::MatchHighlight& highlight : highlights)
  {
    if (highlight.lineOffset == lineOffset && 0 < highlight.wcharLength)
    {
      spans.push_back(fview::style::MatchSpan{.start = highlight.wcharStart, .length = highlight.wcharLength,
                                              .isActive = highlight.isActive});
    }
  }
  return spans;
}

float gutterWidth(bool showGutter, float charWidth)
{
  return showGutter ? charWidth * 10.0F + fview::GUTTER_MARGIN_DIP * 2.0F : 0.0F;
}

void paintGutterColumn(QPainter& painter, const DisplayStyleQt& style, float width,
                       float height)
{
  if (width <= 0.0F)
  {
    return;
  }
  painter.fillRect(QRectF{0.0F, 0.0F, width, height}, style.gutterBackgroundColor());
  painter.setPen(style.gutterTextColor());
  painter.drawLine(QPointF{width, 0.0F}, QPointF{width, height});
}

float titleBandHeight(const std::vector<std::string>& titles, bool show,
                      float lineHeight)
{
  if (!show || titles.empty())
  {
    return 0.0F;
  }
  // A separator rule beneath the band, so pinned lines read as pinned rather than as the
  // first lines of the file. One pixel, matching the gutter's own separator.
  return static_cast<float>(titles.size()) * lineHeight + 1.0F;
}

void renderTitleBand(QPainter& painter, const std::vector<std::string>& titles, bool show,
                     const DisplayStyleQt& style, float lineHeight, float textLeft,
                     float viewportWidth, float topMargin)
{
  const float height{titleBandHeight(titles, show, lineHeight)};
  if (height <= 0.0F)
  {
    return;
  }

  // Titles render in the TITLE element's colours and weight, on the surface's shared font.
  //
  // "Titles are lines of this file, so they should look like the lines they came from" was
  // said about the FONT, and about the font it still holds: family and size come from the
  // surface, so a title cannot drift into a different face from the body it heads. The
  // statement then outlived its subject — colours arrived later and inherited it — and the
  // band was painted entirely in the text style, which left ElementId::Title rendered by
  // nothing at all on this platform. The Display tab has offered a Title row throughout;
  // editing it changed nothing on screen.
  //
  // So the split is deliberate: shared font, own colour and own bold/italic.
  fview::style::StateSet titleStates;
  titleStates.set(static_cast<size_t>(fview::style::ElementId::Title));
  const fview::style::ResolvedStyle title{compose(style.surface(), titleStates)};

  painter.fillRect(QRectF{0.0F, topMargin, viewportWidth, height},
                   DisplayStyleQt::toColor(title.background));

  // Emphasis added, not assigned — see renderLines(). setBold(false) would write weight
  // 400 over a weight the user chose for the surface.
  QFont titleFont{style.font()};
  if (title.bold)
  {
    titleFont.setBold(true);
  }
  if (title.italic)
  {
    titleFont.setItalic(true);
  }
  painter.setFont(titleFont);
  painter.setPen(DisplayStyleQt::toColor(title.foreground));

  float yPos{topMargin};
  for (const std::string& line : titles)
  {
    painter.drawText(QPointF{textLeft, yPos + style.ascent()},
                     QString::fromUtf8(line.data(), static_cast<qsizetype>(line.size())));
    yPos += lineHeight;
  }

  painter.setPen(style.gutterTextColor());
  painter.drawLine(QPointF{0.0F, yPos}, QPointF{viewportWidth, yPos});
}

fview::LineInformation renderLines(
  QPainter& painter, const ViewportGeometry& geom,
  fview::ScrollModelT<char>& model,
  const DisplayStyleQt& style, const fview::Bookmarks& bookmarks,
  const std::vector<fview::MatchHighlight>& highlights,
  const fview::SelectionStateT<char>* selection)
{
  // Match colours are no longer literals here: they come from the surface, and a
  // run carrying a match composes them like any other state.
  const auto& cache{model.cache()};
  auto& info{model.info()};
  const auto& layout{model.getLayout()};
  const uint64_t currentLineOffset{model.getCurrentLine()};

  fview::LineInformation lastLine{};
  lastLine.fileOffset = MAX_FILE_OFFSET;

  const bool wantEnd{info.totalSize <= info.topOffset};
  const uint64_t lastByte{0 < info.totalSize ? info.totalSize - 1 : 0};
  const uint64_t wantOffset{wantEnd ? lastByte : info.topOffset};
  auto iter{cache.find(wantOffset)};
  auto end{cache.end()};

  info.topOffset = iter.valid() ? (*iter).information.fileOffset : wantOffset;
  info.topNextOffset = iter.valid() ? (*iter).information.nextOffset() : info.topOffset;

  const QRectF textClipRect{geom.textClipLeft, 0.0F,
                            geom.viewportWidth - geom.textClipLeft, geom.yMax};

  float yPos{geom.topMargin};

  for (; yPos < geom.yMax && iter != end; ++iter)
  {
    const auto line{*iter};

    // A line at the same offset as the previous one is the re-requested
    // completion of an incomplete line: re-render it at the same vertical spot.
    if (line.information.fileOffset == lastLine.fileOffset)
    {
      yPos -= geom.lineHeight;
    }

    lastLine = line.information;

    info.bottomOffset = line.information.fileOffset;
    info.nextOffset = line.information.nextOffset();
    ++info.linesRendered;

    // Track longest line seen for horizontal scrollbar (never decreases)
    info.maxSeenLineLength = std::max(info.maxSeenLineLength, line.text.length());

    if (layout.showGutter)
    {
      const QString offsetText{
        QStringLiteral("%1").arg(line.information.fileOffset, 10, 16, QLatin1Char{'0'})
          .toUpper()};
      painter.setPen(style.gutterTextColor());
      painter.drawText(QPointF{GUTTER_MARGIN_DIP, yPos + style.ascent()}, offsetText);
    }

    const QString text{QString::fromUtf8(line.text.data(),
                                          static_cast<qsizetype>(line.text.size()))};
    const fview::style::StateSet states{
      lineStates(line.information,
                 bookmarks.isBookmarked(line.information.fileOffset,
                                             line.information.nextOffset()),
                 line.information.fileOffset == currentLineOffset)};

    // The row's own background first, across the full width: a run only spans the
    // characters it covers, and an empty line has no runs at all, but a bookmarked
    // or current line must still tint the whole row.
    const fview::style::ResolvedStyle lineStyle{compose(style.surface(), states)};
    painter.fillRect(QRectF{geom.textClipLeft, yPos,
                            geom.viewportWidth - geom.textClipLeft, geom.lineHeight},
                     DisplayStyleQt::toColor(lineStyle.background));

    painter.save();
    painter.setClipRect(textClipRect);

    // Selection columns are display columns, the same units as the runs (QString positions
    // times charWidth), which is what the overlay pass this replaced measured them in too.
    const auto lineLength{static_cast<size_t>(text.length())};
    fview::style::SelectionSpan selected{};
    if (selection != nullptr)
    {
      const auto [first, last]{selection->columnsOn(line.information.fileOffset, lineLength)};
      selected = fview::style::SelectionSpan{.start = first, .length = last - first};
    }
    const std::vector<fview::style::StyleRun> runs{
      composeRuns(style.surface(), states,
                  matchSpans(highlights, line.information.fileOffset),
                  lineLength, selected)};
    for (const fview::style::StyleRun& run : runs)
    {
      const float runLeft{geom.textLeft + static_cast<float>(run.start) * geom.charWidth};
      const float runRight{runLeft + static_cast<float>(run.length) * geom.charWidth};
      const float fillRight{std::min(runRight, geom.viewportWidth)};
      if (runLeft < fillRight)
      {
        painter.fillRect(QRectF{runLeft, yPos, fillRight - runLeft, geom.lineHeight},
                         DisplayStyleQt::toColor(run.style.background));
      }

      // ADD emphasis; never replace it. setBold(false) writes weight 400 and
      // setItalic(false) writes upright, so calling them unconditionally threw away a
      // weight or a slant the user chose in the font dialog — every run reset the surface
      // font to Normal/upright, on screen and in both previews. The
      // surface font is the base and an element's bold/italic is emphasis on top of it.
      QFont runFont{style.font()};
      if (run.style.bold)
      {
        runFont.setBold(true);
      }
      if (run.style.italic)
      {
        runFont.setItalic(true);
      }
      painter.setFont(runFont);
      painter.setPen(DisplayStyleQt::toColor(run.style.foreground));
      painter.drawText(QPointF{runLeft, yPos + style.ascent()},
                       text.mid(static_cast<qsizetype>(run.start),
                                static_cast<qsizetype>(run.length)));
    }
    painter.setFont(style.font());
    painter.restore();

    yPos += geom.lineHeight;
  }

  // Fill the area below the last rendered line with the dead-zone color
  // (background shifted towards grey) so the empty area is visually distinct
  if (yPos < geom.yMax)
  {
    painter.fillRect(QRectF{0.0F, yPos, geom.viewportWidth, geom.yMax - yPos},
                     style.deadZoneColor());
  }

  return lastLine;
}
