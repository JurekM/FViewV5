#include "VirtualScrollView.h"
#include "BookmarkStore.h"
#include <wil/result.h>
#include <sstream>
#include <iomanip>
#include <algorithm>
#include <vector>
#include <StyleComposer.h>  // common — per-segment composition
#include <TextConvert.h>    // common — titles are stored UTF-8, drawn UTF-16
#include <spdlog/spdlog.h>

#if defined(min)
#undef min
#endif

#if defined(max)
#undef max
#endif

using fview::GUTTER_MARGIN_DIP;
using fview::MAX_FILE_OFFSET;
using fview::TEXT_MARGIN_DIP;

namespace
{
/// The states a whole line carries, as opposed to the spans within it.
/// Error/incomplete/title are mutually exclusive line classes; bookmark and
/// current-line stack freely on top of any of them.
/// @note Mirrors the Qt renderer's helper of the same name in ContentView.cpp. Two
///       copies, deliberately: this one reads a wide LineInformation and that one a
///       narrow one, and the mapping is three lines of enum plumbing rather than
///       policy. If a third renderer appears, share it.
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
/// MatchHighlight positions are already UTF-16 code units here, which is what the
/// wide text buffer and charWidth arithmetic both use.
[[nodiscard]] std::vector<fview::style::MatchSpan> matchSpans(
  const std::vector<fview::MatchHighlight>& highlights, uint64_t lineOffset)
{
  std::vector<fview::style::MatchSpan> spans;
  for (const fview::MatchHighlight& highlight : highlights)
  {
    if (highlight.lineOffset == lineOffset && 0 < highlight.wcharLength)
    {
      spans.push_back(fview::style::MatchSpan{.start = highlight.wcharStart,
                                              .length = highlight.wcharLength,
                                              .isActive = highlight.isActive});
    }
  }
  return spans;
}

/// The columns of one line the selection covers, as the span composeRuns() takes.
[[nodiscard]] fview::style::SelectionSpan selectionSpan(const SelectionState& selection, uint64_t lineOffset,
                                                        size_t lineLength)
{
  const auto [first, last]{selection.columnsOn(lineOffset, lineLength)};
  return fview::style::SelectionSpan{.start = first, .length = last - first};
}
}  // namespace

// Constructor
VirtualScrollView::VirtualScrollView(LineCache& lineCache)
  : _lineCache{lineCache}
  , _model{lineCache}
{}

// Initialize view (stores HWND and owner for message posting)
bool VirtualScrollView::initialize(HWND renderHwnd)
{
  _hwndRender = renderHwnd;
  return true;
}

// Cleanup resources (no longer owns device-dependent resources)
void VirtualScrollView::cleanup()
{
  // Nothing to clean up - resources owned by DisplayStyle
}

// Set viewport size
void VirtualScrollView::resize(float widthDips, float heightDips)
{
  _viewportWidth = widthDips;
  _viewportHeight = heightDips;

  // Note: Visible line count will be updated on next render() call
  // when DisplayStyle is available
}

void VirtualScrollView::setTitles(const std::vector<fview::Title>& titles, bool show)
{
  _titles.clear();
  _titles.reserve(titles.size());
  for (const fview::Title& title : titles)
  {
    _titles.push_back(fview::utf8ToWide(title.text));
  }
  _showTitles = show;
}

float VirtualScrollView::titleBandHeight(float lineHeight) const
{
  if (!_showTitles || _titles.empty())
  {
    return 0.0F;
  }
  // A separator rule beneath the band, so pinned lines read as pinned rather than as the
  // first lines of the file. One pixel, matching the gutter's own separator.
  return static_cast<float>(_titles.size()) * lineHeight + 1.0F;
}

void VirtualScrollView::renderTitleBand(ID2D1RenderTarget& renderTarget,
                                        const DisplayStyle& style,
                                        const ViewportGeometry& geom, float topMargin) const
{
  const float height{titleBandHeight(geom.lineHeight)};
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
  // nothing at all on either platform. The Display tab has offered a Title row throughout;
  // editing it changed nothing on screen.
  //
  // So the split is deliberate: shared font, own colour and own bold/italic.
  fview::style::StateSet titleStates;
  titleStates.set(static_cast<size_t>(fview::style::ElementId::Title));

  const DisplayStyle::BrushPair title{style.brushesFor(titleStates)};
  const fview::style::ResolvedStyle resolved{
    fview::style::compose(style.getSurface(), titleStates)};

  renderTarget.FillRectangle(
    D2D1::RectF(0.0F, topMargin, geom.viewportWidth, topMargin + height), title.background);

  float yPos{topMargin};
  for (const std::wstring& titleText : _titles)
  {
    renderTarget.DrawText(titleText.c_str(), static_cast<UINT32>(titleText.size()),
                          style.getTextFormat(resolved.bold, resolved.italic),
                          D2D1::RectF(geom.textLeft, yPos, geom.viewportWidth,
                                      yPos + geom.lineHeight),
                          title.foreground, D2D1_DRAW_TEXT_OPTIONS_CLIP);
    yPos += geom.lineHeight;
  }

  const DisplayStyle::BrushPair gutter{style.brushesFor(DisplayStyle::Area::Gutter)};
  renderTarget.DrawLine(D2D1::Point2F(0.0F, yPos),
                        D2D1::Point2F(geom.viewportWidth, yPos), gutter.foreground, 1.0F);
}

// Render visible lines
VirtualScrollView::MoreDataRequest
VirtualScrollView::render(ID2D1RenderTarget& renderTarget,
                          const DisplayStyle& style,
                          const SelectionState& selection,
                          const fview::BookmarkStore& bookmarks,
                          const std::vector<MatchHighlight>& highlights)
{
  auto& info{_model.info()};
  const auto& layout{_model.getLayout()};

  // Everything here is in DIPs: the viewport arrives in them (ContentWindow converts
  // WM_SIZE at the Win32 boundary), and so do DirectWrite's line
  // height and char width. No DPI is read or kept here.

  // Update visible line count from style metrics, allow for partial lines
  {
    float lineHeight{style.getLineHeight()};
    lineHeight = 0 < lineHeight ? lineHeight : 10.0F;
    const float viewportHeight{0.0F < _viewportHeight ? _viewportHeight : 0.0F};
    // Attention: This code depends on linesVisible being exact.
    //            If this is overestimated we will enter an endless WM_PAINT loop here.
    // The walk below starts at geom.topMargin, so the margin comes out of the budget —
    // omitting it overestimated by one at any height where viewportHeight mod lineHeight
    // <= topMargin, which is the loop this comment warned about and did not prevent.
    // fview::visibleLineBudget() is the single definition, shared with the Qt renderer.
    //
    // The pinned band is subtracted here and added to geom.topMargin below, from the same
    // call: one quantity on both sides of the equation, which is what makes it impossible
    // for the budget and the walk to drift apart as the band grows or shrinks.
    info.linesVisible = fview::visibleLineBudget(viewportHeight, lineHeight, info.topMargin,
                                                 titleBandHeight(lineHeight));
  }

  // Calculate gutter width based on character width (10 hex digits + margins on each side)
  if (layout.showGutter)
  {
    float charWidth{style.getCharWidth()};
    charWidth = 0 < charWidth ? charWidth : 8.0F;
    // Gutter displays 10 hex digits (e.g., "000000ABCD" for 64-bit offsets)
    // Add GUTTER_MARGIN_DIP on left and right sides
    info.offsetGutterWidth = charWidth * 10.0F + GUTTER_MARGIN_DIP * 2.0F;
  }
  else
  {
    info.offsetGutterWidth = 0.0F;
  }

  // Calculate visible columns for horizontal scrolling
  {
    float charWidth{style.getCharWidth()};
    charWidth = 0 < charWidth ? charWidth : 8.0F;
    // Text area: from (gutter + 2px margin) to viewport edge
    const float textAreaWidth{_viewportWidth - info.offsetGutterWidth - TEXT_MARGIN_DIP};
    info.visibleColumns = 0 < textAreaWidth ? static_cast<size_t>(textAreaWidth / charWidth) : 80;
  }

  // Note: maxSeenLineLength is NOT reset here - it persists across vertical scrolls
  // and only resets when opening a new file (in restart())

  // Clear background
  renderTarget.Clear(style.brushesFor(fview::style::StateSet{}).background->GetColor());

  // Draw offset gutter background and separator (only if gutter is shown)
  if (layout.showGutter)
  {
    const D2D1_RECT_F gutterRect{D2D1::RectF(
      0.0F,
      0.0F,
      info.offsetGutterWidth,
      _viewportHeight)};
    const DisplayStyle::BrushPair gutter{style.brushesFor(DisplayStyle::Area::Gutter)};
    renderTarget.FillRectangle(gutterRect, gutter.background);

    // Draw gutter separator line
    renderTarget.DrawLine(
      D2D1::Point2F(info.offsetGutterWidth, 0.0F),
      D2D1::Point2F(info.offsetGutterWidth, _viewportHeight),
      gutter.foreground,
      1.0F);
  }

  // Initialize rendering state
  info.bottomOffset = 0;
  info.linesRendered = 0;

  // Build viewport geometry shared by both rendering passes
  float geomCharWidth{style.getCharWidth()};
  geomCharWidth = 0 < geomCharWidth ? geomCharWidth : 8.0F;
  ViewportGeometry geom;
  geom.lineHeight = style.getLineHeight();
  geom.charWidth = geomCharWidth;
  geom.yMax = _viewportHeight;
  geom.textClipLeft = layout.showGutter ? info.offsetGutterWidth + 1.0F : 0.0F;
  geom.textClipRect = D2D1::RectF(
    geom.textClipLeft,
    0.0F,
    _viewportWidth,
    _viewportHeight);
  geom.viewportWidth = _viewportWidth;
  geom.topMargin = info.topMargin + titleBandHeight(geom.lineHeight);
  geom.textLeft = info.offsetGutterWidth + TEXT_MARGIN_DIP -
                  static_cast<float>(info.horizontalOffset) * geomCharWidth;

  // Before the body, so a long title cannot paint over the first body line; the band's own
  // fill covers the strip the body no longer occupies.
  renderTitleBand(renderTarget, style, geom, info.topMargin);

  // The visible lines, selection included: it is composed with every other state, so there
  // is no second pass painting over them.
  const fview::LineInformation lastLine{renderLines(renderTarget, style, geom, bookmarks, highlights, selection)};
  _model.setEndOfFileInWindow(lastLine.isEndOfFile);

  if (info.nextOffset == 0 && info.totalSize != 0)
  {
    auto crange{_lineCache.cacheRange()};
    SPDLOG_DEBUG("LOADING: RenderInfo total={} top={} tnext={} bottom={} next={} visible={} rendered={} cache-({},{})",
                info.totalSize, info.topOffset, info.topNextOffset, info.bottomOffset,
                info.nextOffset, info.linesVisible, info.linesRendered, crange.start, crange.next);

    // Draw "Loading..." message
    const D2D1_RECT_F textRect{D2D1::RectF(
      info.offsetGutterWidth + TEXT_MARGIN_DIP,  // 2px margin after gutter
      info.topMargin,
      _viewportWidth,
      _viewportHeight)};

    const wchar_t* msg{L"Loading..."};
    renderTarget.DrawText(
      msg,
      static_cast<UINT32>(wcslen(msg)),
      style.getTextFormat(),
      textRect,
      style.brushesFor(fview::style::StateSet{}).foreground,
      D2D1_DRAW_TEXT_OPTIONS_CLIP);
  }

  // Update horizontal scrollbar based on visible content
  updateVerticalScrollbar();
  updateHorizontalScrollbar();

  SPDLOG_TRACE("RENDERINFO: {}", info.toString());

  // Determine if we need more data
  return _model.createDataRequest(lastLine);
}

fview::LineInformation VirtualScrollView::renderLines(ID2D1RenderTarget& renderTarget,
                                                        const DisplayStyle& style,
                                                        const ViewportGeometry& geom,
                                                        const fview::BookmarkStore& bookmarks,
                                                        const std::vector<MatchHighlight>& highlights,
                                                        const SelectionState& selection)
{
  auto& info{_model.info()};
  const auto& layout{_model.getLayout()};
  const uint64_t currentLineOffset{_model.getCurrentLine()};

  fview::LineInformation lastLine{};
  lastLine.fileOffset = MAX_FILE_OFFSET;

  const bool wantEnd{info.totalSize <= info.topOffset};
  auto lastByte{info.totalSize ? info.totalSize - 1 : 0};
  auto wantOffset{wantEnd ? lastByte : info.topOffset};
  auto it{_lineCache.find(wantEnd ? wantOffset : info.topOffset)};
  auto end{_lineCache.end()};

  SPDLOG_TRACE("START-RENDER: wantOffset={} topOffset={} totalSize={} itValid={} itOffset={} wantEnd={} lastByte={}",
               wantOffset, info.topOffset, info.totalSize,
               it.valid() ? "true" : "false",
               it.valid() ? (*it).information.fileOffset : 0,
               wantEnd, lastByte);

  info.topOffset = it.valid() ? (*it).information.fileOffset : wantOffset;
  info.topNextOffset = it.valid() ? (*it).information.nextOffset() : info.topOffset;
  float yPos{geom.topMargin};

  for (; yPos < geom.yMax && it != end; ++it)
  {
    const auto& line{*it};

    // It is legal to have a line at the same offset as the last line rendered.
    // This is a result of re-requesting the same line after an incomplete line.
    // In this case we should re-render the same line again at the previous line's
    // vertical offset.
    if (line.information.fileOffset == lastLine.fileOffset)
    {
      yPos -= geom.lineHeight;
    }

    lastLine = line.information;

    info.bottomOffset = line.information.fileOffset;
    info.nextOffset = line.information.nextOffset();
    ++info.linesRendered;

    // Track longest line seen for horizontal scrollbar (never decreases)
    const size_t lineLength{line.text.length()};
    if (info.maxSeenLineLength < lineLength)
    {
      info.maxSeenLineLength = lineLength;
    }

    // Draw file offset in gutter (hex format, only if gutter is shown)
    if (layout.showGutter)
    {
      std::wstringstream offsetText;
      offsetText << std::hex << std::uppercase << std::setw(10) << std::setfill(L'0')
        << line.information.fileOffset;
      const std::wstring offsetStr{offsetText.str()};

      const D2D1_RECT_F offsetRect{D2D1::RectF(
        GUTTER_MARGIN_DIP,
        yPos,
        info.offsetGutterWidth - GUTTER_MARGIN_DIP,
        yPos + geom.lineHeight)};

      renderTarget.DrawText(
        offsetStr.c_str(),
        static_cast<UINT32>(offsetStr.length()),
        style.getTextFormat(),
        offsetRect,
        style.brushesFor(DisplayStyle::Area::Gutter).foreground,
        D2D1_DRAW_TEXT_OPTIONS_CLIP);
    }

    // Draw line content with horizontal scroll offset (clipped to text area)
    const bool isBookmarked{bookmarks.isBookmarked(line.information.fileOffset,
                                             line.information.nextOffset())};
    const bool isCurrentLine{line.information.fileOffset == currentLineOffset};

    const fview::style::StateSet states{
      lineStates(line.information, isBookmarked, isCurrentLine)};

    // The row's own background first, across the full width: a run spans only the
    // characters it covers, and an empty line yields no runs at all, yet a bookmarked
    // or current line must still tint the whole row.
    {
      const D2D1_RECT_F bgRect{D2D1::RectF(geom.textClipLeft, yPos, geom.viewportWidth, yPos + geom.lineHeight)};
      renderTarget.FillRectangle(bgRect, style.brushesFor(states).background);
    }

    renderTarget.PushAxisAlignedClip(geom.textClipRect, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);

    // Compose the line per segment: line states hold across every run, match spans
    // apply only where they land. The state set is already in hand, so the brush
    // table is indexed by it rather than by the composed colour.
    const std::vector<fview::style::StyleRun> runs{
      fview::style::composeRuns(style.getSurface(), states,
                                matchSpans(highlights, line.information.fileOffset),
                                line.text.length(),
                                selectionSpan(selection, line.information.fileOffset, line.text.length()))};

    for (const fview::style::StyleRun& run : runs)
    {
      const float runLeft{geom.textLeft + static_cast<float>(run.start) * geom.charWidth};
      const float runRight{runLeft + static_cast<float>(run.length) * geom.charWidth};
      const float drawRight{std::min(runRight, geom.viewportWidth)};
      const DisplayStyle::BrushPair brushes{style.brushesFor(run.states)};

      if (runLeft < drawRight)
      {
        const D2D1_RECT_F runRect{D2D1::RectF(runLeft, yPos, drawRight, yPos + geom.lineHeight)};
        renderTarget.FillRectangle(runRect, brushes.background);
      }

      const D2D1_RECT_F textRect{D2D1::RectF(runLeft, yPos, geom.viewportWidth, yPos + geom.lineHeight)};
      renderTarget.DrawText(
        line.text.data() + run.start,
        static_cast<UINT32>(run.length),
        style.getTextFormat(run.style.bold, run.style.italic),
        textRect,
        brushes.foreground,
        D2D1_DRAW_TEXT_OPTIONS_CLIP);
    }

    renderTarget.PopAxisAlignedClip();

    yPos += geom.lineHeight;
  }

  // Fill the area below the last rendered line with the dead-zone brush
  // (background shifted towards grey) so the empty area is visually distinct.
  if (yPos < geom.yMax)
  {
    const D2D1_RECT_F eofRect{D2D1::RectF(0.0F, yPos, geom.viewportWidth, geom.yMax)};
    renderTarget.FillRectangle(eofRect, style.brushesFor(DisplayStyle::Area::DeadZone).background);
  }

  return lastLine;
}

// Tell the view we are starting a new file
VirtualScrollView::MoreDataRequest VirtualScrollView::restart(const std::wstring& /*path*/,
                                                              uint64_t fileSize, uint64_t offset)
{
  auto more{_model.restart(fileSize, offset)};

  ShowScrollBar(_hwndRender, SB_VERT, TRUE);

  return more;
}

// Update scrollbar position (offset-based)
void VirtualScrollView::updateVerticalScrollbar()
{
  const auto& info{_model.getRenderInfo()};

  SPDLOG_TRACE("RenderInfo: {}", info.toString());

  if (!_hwndRender)
  {
    return;
  }

  auto scaledMax{info.totalSize};
  int scaleFactor{1};
  // Scale down large files to fit in 32-bit scrollbar range
  while (SCROLL_RANGE_MASK < scaledMax)
  {
    scaledMax = (scaledMax + 1) / 2;
    scaleFactor *= 2;
  }

  // If scroll not needed, disable the scrollbar but do not hide it.
  // This provides a more consistent UI experience and avoids repainintg and,
  // possibly, reformatting because the width changed.

  SCROLLINFO si{};
  si.cbSize = sizeof(SCROLLINFO);
  si.fMask = SIF_RANGE | SIF_PAGE | SIF_POS | SIF_DISABLENOSCROLL;
  si.nMin = 0;
  si.nPos = static_cast<int>(info.topOffset / scaleFactor);
  si.nMax = static_cast<int>(scaledMax);
  si.nPage = static_cast<UINT>((info.nextOffset-info.topOffset) / scaleFactor);
  si.nPage = 0 < si.nPage ? si.nPage : 1;

  // If we have only one line or less, disable scrolling
  if (info.topOffset == 0 &&
     info.totalSize == info.nextOffset &&
      info.linesRendered <= 1)
  {
    si.nPos = 0;
    si.nMax = 0;
    si.nPage = 0;
  }

  SPDLOG_TRACE("updateVerticalScrollbar: nMax={} nPage={} nPos={}", si.nMax, si.nPage, si.nPos);
  SetScrollInfo(_hwndRender, SB_VERT, &si, true);
}

// Update horizontal scrollbar position (character-based)
void VirtualScrollView::updateHorizontalScrollbar()
{
  if (!_hwndRender)
  {
    return;
  }

  const auto& info{_model.getRenderInfo()};

  SCROLLINFO si{};
  si.cbSize = sizeof(SCROLLINFO);
  si.fMask = SIF_RANGE | SIF_PAGE | SIF_POS;
  si.nMin = 0;

  // Maximum scroll position matches keyboard behavior: maxSeenLineLength - 1
  // Windows scrollbar: scrollable range = nMax - nPage + 1
  // So nMax = maxScroll + nPage - 1 = (maxSeenLineLength - 1) + visibleColumns - 1
  //         = maxSeenLineLength + visibleColumns - 2
  const size_t maxScroll{0 < info.maxSeenLineLength ? info.maxSeenLineLength - 1 : 0};
  si.nMax = static_cast<int>(maxScroll + info.visibleColumns - 1);
  si.nPage = static_cast<UINT>(info.visibleColumns);
  si.nPos = static_cast<int>(info.horizontalOffset);

  SetScrollInfo(_hwndRender, SB_HORZ, &si, true);
}
