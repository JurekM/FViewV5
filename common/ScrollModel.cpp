#include "ScrollModel.h"
#include "Settings.h"
#include <algorithm>
#include <cmath>
#include <sstream>
#include <spdlog/spdlog.h>

namespace fview
{

// LayoutConfig conversion methods
LayoutConfig LayoutConfig::fromSettings(const DisplayLayout& settings)
{
  LayoutConfig config;
  config.showGutter = settings.showGutter;
  config.topMargin = static_cast<float>(settings.topMargin);
  return config;
}

DisplayLayout LayoutConfig::toSettings() const
{
  DisplayLayout settings;
  settings.showGutter = showGutter;
  settings.topMargin = static_cast<int>(topMargin);
  return settings;
}

std::string RenderInfo::toString() const
{
  std::ostringstream oss;
  oss << "totalSize=" << totalSize
      << " topOffset=" << topOffset
      << " topNextOffset=" << topNextOffset
      << " bottomOffset=" << bottomOffset
      << " nextOffset=" << nextOffset
      << " linesVisible=" << linesVisible
      << " linesRendered=" << linesRendered
      << " horizontalOffset=" << horizontalOffset
      << " maxSeenLineLength=" << maxSeenLineLength
      << " visibleColumns=" << visibleColumns
      << " offsetGutterWidth=" << offsetGutterWidth
      << " topMargin=" << topMargin;
  return oss.str();
}

std::string name(VScrollAction action)
{
  switch (action)
  {
  case VScrollAction::None:
    return "ScrollNone";
  case VScrollAction::LineUp:
    return "ScrollLineUp";
  case VScrollAction::LineDown:
    return "ScrollLineDown";
  case VScrollAction::PageUp:
    return "ScrollPageUp";
  case VScrollAction::PageDown:
    return "ScrollPageDown";
  case VScrollAction::Top:
    return "ScrollToTop";
  case VScrollAction::Bottom:
    return "ScrollToBottom";
  case VScrollAction::ThumbPosition:
    return "ScrollThumbPosition";
  case VScrollAction::Position:
    return "ScrollToPosition";
  default:
    return "Unknown";
  }
}

std::string name(HScrollAction action)
{
  switch (action)
  {
  case HScrollAction::None:
    return "None";
  case HScrollAction::Left:
    return "Left";
  case HScrollAction::Right:
    return "Right";
  case HScrollAction::PageLeft:
    return "PageLeft";
  case HScrollAction::PageRight:
    return "PageRight";
  case HScrollAction::Home:
    return "Home";
  case HScrollAction::End:
    return "End";
  case HScrollAction::ThumbPosition:
    return "ThumbPosition";
  case HScrollAction::ThumbTrack:
    return "ThumbTrack";
  default:
    return "Unknown";
  }
}

size_t visibleLineBudget(float viewportHeight, float lineHeight, float topMargin,
                         float bandHeight)
{
  // A non-positive line height would divide by zero below, and no sane budget can be
  // derived from it — report one line so the caller still renders something.
  if (lineHeight <= 0.0F)
  {
    return 1;
  }

  // The walk starts at topMargin + bandHeight and runs while yPos < viewportHeight, so
  // what remains below the margin is what it has to fill. Floor at one line: a viewport
  // too short for even one line still draws one, and a budget of zero would make
  // "linesRendered < linesVisible" permanently false instead of permanently true.
  const float usableHeight{
    std::max(viewportHeight - topMargin - bandHeight, lineHeight)};

  return static_cast<size_t>(std::ceil(usableHeight / lineHeight));
}

// Set layout configuration
template <typename CharT>
void ScrollModelT<CharT>::setLayout(const LayoutConfig& layout)
{
  _layout = layout;

  // Update render info to reflect new layout values. offsetGutterWidth is not among them:
  // each renderer computes it from the font on every paint.
  _renderInfo.topMargin = _layout.topMargin;
}

template <typename CharT>
MoreDataRequest ScrollModelT<CharT>::createDataRequest(const LineInformation& lastLine) const
{
  const RenderInfo& renderInfo{_renderInfo};

  MoreDataRequest request{};
  if (renderInfo.linesRendered == 0)
  {
    // Nothing rendered: the top line is not in the cache at all.  Request from
    // topOffset so the cache is populated at the position the view actually needs,
    // not from a stale nextOffset left over from a previous render.
    request.position = renderInfo.topOffset;
  }
  else
  {
    request.position = (lastLine.isIncomplete || lastLine.isLastLine) ? renderInfo.bottomOffset : renderInfo.nextOffset;
  }
  // Need more lines if we didn't fill the viewport or last line is incomplete.
  // Attention: This code depends on linesVisible being exact.
  //            If this is overestimated we will enter an endless WM_PAINT loop here.
  bool needMore{renderInfo.linesRendered < renderInfo.linesVisible || lastLine.isIncomplete};
  // If we reached end of file, no more data is needed
  needMore = needMore && !lastLine.isEndOfFile;
  // How many lines do we need to fill the viewport:
  request.lines = needMore ? renderInfo.linesVisible : 0;
  // This may be used as an advisory number of lines to prefetch.
  request.screenLines = renderInfo.linesVisible;
  // Do we need to force a repaint?
  request.incompleteRender = needMore;

  SPDLOG_TRACE("last-line: fileOffset={} fileBytes={} isLastLine={} isIncomplete={} isEndOfFile={} isErrorMessage={}",
               lastLine.fileOffset, lastLine.fileBytes, lastLine.isLastLine, lastLine.isIncomplete, lastLine.isEndOfFile, lastLine.isErrorMessage);
  SPDLOG_TRACE("render-info: totalSize={} topOffset={} bottomOffset={} nextOffset={} linesVisible={} linesRendered={}",
               renderInfo.totalSize, renderInfo.topOffset, renderInfo.bottomOffset, renderInfo.nextOffset,
               renderInfo.linesVisible, renderInfo.linesRendered);

  return request;
}

// Handle vertical scroll (offset-based)
template <typename CharT>
MoreDataRequest ScrollModelT<CharT>::verticalScroll(VScrollAction action, int count, uint64_t offset)
{
  SPDLOG_TRACE("verticalScroll action={} count={} offset={}", name(action), count, offset);

  MoreDataRequest more{};

  // We only use count with line scrolls and thumb position. For line scrolls,
  // negative count means scrolling in the opposite direction.
  if (action == VScrollAction::LineDown && count < 0)
  {
    action = VScrollAction::LineUp;
    count = -count;
  }
  if (action == VScrollAction::LineUp && count < 0)
  {
    action = VScrollAction::LineDown;
    count = -count;
  }

  // Jump to position beyond the file should look like go to end of file
  if (action == VScrollAction::Position && _renderInfo.totalSize <= offset)
  {
    action = VScrollAction::Bottom;
  }

  // A jump is one user action, and rare, so it gets a line in the normal log, which
  // otherwise shows the reads it causes with nothing to say why. Position jumps are logged
  // by their callers instead (Go To, bookmark navigation, a scroll-bar thumb released),
  // which know the reason; here only the ones that arrive as their own action.
  if (action == VScrollAction::Top)
  {
    SPDLOG_INFO("Jump: to the start of the file");
  }
  else if (action == VScrollAction::Bottom)
  {
    SPDLOG_INFO("Jump: to the end of the file");
  }

  // A page is one line less than was drawn, in both directions. The last row drawn is
  // almost always cut off by the window's bottom edge, so PageDown makes that partial
  // row the first, and PageUp leaves the line above the old view on the last full row
  // instead of the partial one. No attempt is made to detect an exact fit: that costs
  // one repeated line per page, which is harmless and rare, where detecting it would
  // need the renderers to report a clipped row — another number beside linesVisible
  // and linesRendered for the two of them to disagree about.
  //
  // PageUp counts the lines actually rendered, not the estimate, so the user doesn't
  // jump past content they were looking at. That protection doesn't apply when the
  // current window already runs into end-of-file: there linesRendered reflects "how
  // much fit before hitting EOF" (possibly just a handful of lines with blank space
  // below), not "how much the user was looking at" — scrolling up from there should
  // move a full page, same as anywhere else in the file. Either way at least one
  // line, or a one-row window would never move.
  if (action == VScrollAction::PageUp)
  {
    action = VScrollAction::LineUp;
    const size_t page{_endOfFileInWindow ? _renderInfo.linesVisible : _renderInfo.linesRendered};
    count = static_cast<int>(std::max<size_t>(page, 2) - 1);
  }

  // Any repositioning action supersedes an in-progress backward walk. Without
  // this, the next continuePendingScroll() (run when the walk's async fetch
  // lands) resumes the stale walk from the position the user just jumped to
  // and drags the view away from it. LineUp re-arms the walk inside
  // walkBackward() when still starved; the thumb pseudo-actions don't move
  // the view and are excluded.
  if (action != VScrollAction::ThumbPosition && action != VScrollAction::ThumbTrack &&
      action != VScrollAction::None)
  {
    _pendingLineUpCount = 0;
  }

  // No vertical action touches horizontalOffset, and that is a decision rather than
  // an omission. Ctrl+Home and Home are separate functions: Home
  // returns to column 0, Ctrl+Home goes to the top of the file *keeping the column*,
  // and the two compose. It was raised as a possible bug — jump onto short lines and
  // the viewport can look empty — and deliberately ruled the other way, because the
  // column is the user's and a vertical move is not a reason to discard it. Only
  // restart() clears it, on opening a different file. Do not "fix" this.
  switch (action)
  {
  case VScrollAction::Top:
    _renderInfo.topOffset = 0;
    more.position = 0;
    more.lines = _renderInfo.linesVisible;
    break;

  case VScrollAction::Bottom:
    _renderInfo.topOffset = _renderInfo.totalSize - (0 < _renderInfo.totalSize ? 1U : 0U);
    more.position = _renderInfo.totalSize;
    more.lines = 1;
    more.direction = ReadDirection::Backward;
    break;

  case VScrollAction::Position:
    // We already handled case when offset is beyond the file
    _renderInfo.topOffset = offset;
    more.position = offset;
    more.lines = _renderInfo.linesVisible;
    more.direction = ReadDirection::BackThenForward;
    break;

  case VScrollAction::LineDown:
  {
    auto iter{_lineCache.find(_renderInfo.topOffset)};
    auto end{_lineCache.end()};
    while (iter != end && count--)
    {
      ++iter;
    }

    if (iter == end)
    {
      _renderInfo.topOffset = _renderInfo.nextOffset;
      // We use bottomOffset not nextOffset in case the bottom
      // line was not complete.
      more.position = _renderInfo.bottomOffset;
      more.lines = _renderInfo.linesVisible;
    }
    else
    {
      _renderInfo.topOffset = (*iter).information.fileOffset;
      more.position = _renderInfo.topOffset;
      more.lines = _renderInfo.linesVisible;
    }
  }
  break;

  case VScrollAction::LineUp:
    more = walkBackward(count);
    break;

  case VScrollAction::PageDown:
  {
    // The partial last row becomes the first (see PageUp above). Not when only one
    // row was drawn — the view would not move — nor when the view already reaches the
    // end of the file, where there is no partial row to keep.
    const bool keepLastRow{1 < _renderInfo.linesRendered && !_endOfFileInWindow};
    _renderInfo.topOffset = keepLastRow ? _renderInfo.bottomOffset : _renderInfo.nextOffset;
    more.position = _renderInfo.topOffset;
    more.lines = _renderInfo.linesVisible;
  }
  break;

    // For thumb operations the platform layer must query its scrollbar for details. Named
    // rather than left to default, which is for actions added later.
  case VScrollAction::ThumbPosition:  // NOLINT(bugprone-branch-clone)
  case VScrollAction::ThumbTrack:
    break;

  default:
    break;
  };

  _renderInfo.syncTrailingOffsets();

  SPDLOG_DEBUG("verticalScroll action={} count={} offset={} need-offset={} need-lines={}",
               name(action), count, offset, more.position, more.lines);

  return more;
}

template <typename CharT>
MoreDataRequest ScrollModelT<CharT>::walkBackward(int count)
{
  MoreDataRequest more{};
  auto iter{_lineCache.find(_renderInfo.topOffset)};
  auto begin{_lineCache.begin()};
  auto end{_lineCache.end()};
  while (iter != end && iter != begin && count--)
  {
    --iter;
    _renderInfo.topOffset = (*iter).information.fileOffset;
  }

  if (!iter.valid() || (iter == begin && 0 != (*iter).information.fileOffset))
  {
    // Cache ran out before satisfying the full walk-back. Remember how much we
    // still owe so continuePendingScroll() can finish the walk once the fetch
    // requested below lands - simply re-rendering with what's cached right now
    // would leave topOffset stuck short of where it should be.
    _pendingLineUpCount = count;
    more.position = _renderInfo.topOffset;
    more.lines = _renderInfo.linesVisible;
    more.direction = ReadDirection::Backward;
  }
  else
  {
    // Either fully walked the requested count, or hit the true start of the file
    // (nothing more to fetch either way) - no walk left pending.
    _pendingLineUpCount = 0;
    more.position = _renderInfo.topOffset;
  }

  return more;
}

template <typename CharT>
MoreDataRequest ScrollModelT<CharT>::continuePendingScroll()
{
  if (_pendingLineUpCount <= 0)
  {
    return {};
  }

  const int count{_pendingLineUpCount};
  auto more{walkBackward(count)};
  _renderInfo.syncTrailingOffsets();
  return more;
}

template <typename CharT>
void ScrollModelT<CharT>::setFileSize(uint64_t fileSize)
{
  SPDLOG_DEBUG("setFileSize: oldSize={} newSize={} RENDERINFO: {}", _renderInfo.totalSize, fileSize, _renderInfo.toString());
  _renderInfo.totalSize = fileSize;
}

// Tell the model we are starting a new file
template <typename CharT>
MoreDataRequest ScrollModelT<CharT>::restart(uint64_t fileSize, uint64_t offset)
{
  SPDLOG_TRACE("RENDERINFO: {}", _renderInfo.toString());

  // Reset render details, keep screen information.
  _renderInfo.totalSize = fileSize;
  _renderInfo.topOffset = offset;
  _renderInfo.bottomOffset = offset;
  _renderInfo.nextOffset = offset;
  _renderInfo.linesRendered = 0;
  _pendingLineUpCount = 0;

  // Reset horizontal scroll for new file
  _renderInfo.horizontalOffset = 0;
  _renderInfo.maxSeenLineLength = 0;

  MoreDataRequest more{};
  more.position = offset;
  // We may already know the size of the window, if not use an arbitrary number;
  more.screenLines = {0 < _renderInfo.linesVisible ? _renderInfo.linesVisible : 100};
  // Request double the visible lines for smooth scrolling
  more.lines = {more.screenLines * 2};

  return more;
}

// Handle horizontal scroll (character-based)
template <typename CharT>
void ScrollModelT<CharT>::horizontalScroll(HScrollAction action, int count)
{
  SPDLOG_DEBUG("horizontalScroll action={} count={} maxSeenLen={} visibleCols={}",
               name(action), count, _renderInfo.maxSeenLineLength, _renderInfo.visibleColumns);

  // Handle negative count for Left/Right actions
  if (action == HScrollAction::Right && count < 0)
  {
    action = HScrollAction::Left;
    count = -count;
  }
  if (action == HScrollAction::Left && count < 0)
  {
    action = HScrollAction::Right;
    count = -count;
  }

  // Maximum scroll = longest line - 1 (so last character remains visible at left edge)
  const size_t maxScroll{0 < _renderInfo.maxSeenLineLength ? _renderInfo.maxSeenLineLength - 1
                                                           : 0};

  switch (action)
  {
  case HScrollAction::Left:
    if (static_cast<size_t>(count) <= _renderInfo.horizontalOffset)
    {
      _renderInfo.horizontalOffset -= static_cast<size_t>(count);
    }
    else
    {
      _renderInfo.horizontalOffset = 0;
    }
    break;

  case HScrollAction::Right:
    // Allow scrolling right - will be limited by render if content ends
    _renderInfo.horizontalOffset += static_cast<size_t>(count);
    break;

  case HScrollAction::PageLeft:
    if (_renderInfo.visibleColumns <= _renderInfo.horizontalOffset)
    {
      _renderInfo.horizontalOffset -= _renderInfo.visibleColumns;
    }
    else
    {
      _renderInfo.horizontalOffset = 0;
    }
    break;

  case HScrollAction::PageRight:
    _renderInfo.horizontalOffset += _renderInfo.visibleColumns;
    break;

  case HScrollAction::Home:
    _renderInfo.horizontalOffset = 0;
    break;

  case HScrollAction::End:
    // Jump to end of longest visible line
    _renderInfo.horizontalOffset = maxScroll;
    break;

  case HScrollAction::ThumbPosition:
  case HScrollAction::ThumbTrack:
    // Thumb position is passed as count (in characters)
    _renderInfo.horizontalOffset = static_cast<size_t>(std::max(0, count));
    break;

  default:
    break;
  }

  // Clamp horizontal offset to maximum scroll position
  if (maxScroll < _renderInfo.horizontalOffset)
  {
    _renderInfo.horizontalOffset = maxScroll;
  }

  SPDLOG_DEBUG("horizontalScroll result: offset={} max={} visible={}",
               _renderInfo.horizontalOffset, maxScroll, _renderInfo.visibleColumns);
}

// Map viewport coordinates to content-space SelectionPoint
template <typename CharT>
SelectionPoint ScrollModelT<CharT>::hitTest(float mouseX, float mouseY,
                                            float lineHeight, float charWidth,
                                            BelowText belowText) const
{
  constexpr SelectionPoint INVALID{.lineOffset = MAX_FILE_OFFSET, .charIndex = 0};

  if (lineHeight <= 0.0F || charWidth <= 0.0F || mouseY < _renderInfo.topMargin)
  {
    return INVALID;
  }

  auto lineIndex{static_cast<size_t>((mouseY - _renderInfo.topMargin) / lineHeight)};

  auto iter{_lineCache.find(_renderInfo.topOffset)};
  auto end{_lineCache.end()};

  uint64_t prevOffset{MAX_FILE_OFFSET};
  size_t prevLength{0};
  size_t idx{0};

  for (; iter != end; ++iter)
  {
    const auto& line{*iter};

    // Skip same-offset duplicates (incomplete-line dedup) without advancing idx
    if (line.information.fileOffset == prevOffset)
    {
      continue;
    }
    prevOffset = line.information.fileOffset;
    prevLength = line.text.length();

    if (idx == lineIndex)
    {
      const float horizontalPixelOffset{static_cast<float>(_renderInfo.horizontalOffset) *
                                        charWidth};
      const float textLeft{_renderInfo.offsetGutterWidth + TEXT_MARGIN_DIP -
                           horizontalPixelOffset};
      const float relX{mouseX - textLeft};
      size_t charIndex{0};
      if (0.0F < relX)
      {
        charIndex = static_cast<size_t>(relX / charWidth);
      }
      charIndex = std::min(charIndex, line.text.length());
      return {line.information.fileOffset, charIndex};
    }

    ++idx;
  }

  // Mouse below all rendered lines
  if (belowText == BelowText::LastLineEnd && prevOffset != MAX_FILE_OFFSET)
  {
    return {.lineOffset = prevOffset, .charIndex = prevLength};
  }
  return INVALID;
}

// The only two instantiations that will ever be needed: UTF-16 for the Windows
// GUI today, UTF-8 for a future non-Windows GUI. Explicit instantiation keeps
// the implementation in this .cpp.
template class ScrollModelT<char>;
template class ScrollModelT<wchar_t>;

}  // namespace fview
