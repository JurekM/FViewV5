// LineRenderer.h
// The renderer for a column of formatted lines — used by the live view AND by the Display
// tab's preview, which is the entire point of it being here rather than inside ContentView.
//
// A public ContentView member would not be enough: a dialog would still need a whole
// ContentView, which owns a DataProviderT
// worker thread and two scrollbars. All four collaborators it actually reads are
// independently constructible, so the extraction is four member reads becoming four
// parameters and nothing else.
//
// The alternative — a second painter in the settings dialog — is what this exists to prevent.
// That is how the gutter came to be #F2F2F2 on Windows and Qt::lightGray on Linux before the
// style model landed: two implementations of one appearance, drifting quietly.

#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include <QPainter>

#include <Bookmarks.h>
#include <LineCache.h>
#include <ScrollModel.h>
#include <SelectionState.h>
#include <StyleComposer.h>

#include "DisplayStyleQt.h"

// Geometry shared by the paint passes (port of VirtualScrollView::ViewportGeometry)
struct ViewportGeometry
{
  float lineHeight{0.0F};
  float charWidth{0.0F};
  float yMax{0.0F};
  float textClipLeft{0.0F};
  float viewportWidth{0.0F};
  float topMargin{0.0F};
  float textLeft{0.0F};
};

[[nodiscard]] fview::style::StateSet lineStates(const fview::LineInformation& information,
                                                bool isBookmarked, bool isCurrentLine);

[[nodiscard]] std::vector<fview::style::MatchSpan> matchSpans(
  const std::vector<fview::MatchHighlight>& highlights, uint64_t lineOffset);

/// @brief Width of the offset gutter: 10 hex digits with GUTTER_MARGIN_DIP on each side; 0
///        when the gutter is hidden.
/// @details The gutter is one of the two regions deliberately outside compose(), so nothing
///          else keeps its painters in step. Two copies of this formula and of
///          paintGutterColumn() is how the gutter came to differ between platforms once
///          before; the live view and the Display tab's preview both call these.
[[nodiscard]] float gutterWidth(bool showGutter, float charWidth);

/// @brief Fill the gutter column and draw its separator rule. No-op for a zero @p width.
void paintGutterColumn(QPainter& painter, const DisplayStyleQt& style, float width,
                       float height);

/// @brief Height of the pinned title band, separator rule included; 0 when nothing is pinned.
[[nodiscard]] float titleBandHeight(const std::vector<std::string>& titles, bool show,
                                    float lineHeight);

/// @brief Draw the pinned title band. The live view's, and the Display tab's preview.
/// @details Here for the same reason renderLines() is: the band has its own composed style
///          (ElementId::Title on the surface's font), and a preview that painted its own
///          version would show something the window never draws. Inside
///          ContentView, where no dialog could reach it, the Display tab's Title row would
///          preview as plain text.
void renderTitleBand(QPainter& painter, const std::vector<std::string>& titles, bool show,
                     const DisplayStyleQt& style, float lineHeight, float textLeft,
                     float viewportWidth, float topMargin);

/// @brief Draw the visible lines. The live view's renderer, and the Display tab's preview.
/// @param model mutable: the body updates RenderInfo (topOffset, bottomOffset,
///        linesRendered, maxSeenLineLength) as it walks.
/// @param selection composed with every other state, so nothing paints over the lines
///        afterwards; null where there is none to show (the Display tab's preview).
/// @returns the last line drawn; fileOffset is MAX_FILE_OFFSET when nothing was drawn.
[[nodiscard]] fview::LineInformation renderLines(
  QPainter& painter, const ViewportGeometry& geom,
  fview::ScrollModelT<char>& model,
  const DisplayStyleQt& style, const fview::Bookmarks& bookmarks,
  const std::vector<fview::MatchHighlight>& highlights,
  const fview::SelectionStateT<char>* selection = nullptr);
