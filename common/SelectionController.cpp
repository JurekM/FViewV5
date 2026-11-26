// SelectionController.cpp
// Body of the templated selection state machine — moved verbatim from
// guiwin32/rendering/SelectionController.cpp; the only encoding-specific line is
// the word-boundary classifier selection in doubleClick().

#include "SelectionController.h"
#include "Utilities.h"
#include <cstdlib>
#include <type_traits>

namespace fview
{

template <typename CharT>
typename SelectionControllerT<CharT>::Effects SelectionControllerT<CharT>::buttonDown(
  const SelectionPoint& point, bool shift, int mouseX, int mouseY,
  const ClickEnvironment& env, const LineCacheT<CharT>& cache)
{
  Effects effects{};

  // Triple-click: a button-down arriving within double-click time+distance
  // of the most recent double-click selects the whole line.
  if (!shift)
  {
    const bool withinTime{(env.tickNow - _lastDblClkTime) <= env.doubleClickMs};
    const bool withinDist{std::abs(mouseX - _lastDblClkX) <= env.cxDoubleClick &&
                          std::abs(mouseY - _lastDblClkY) <= env.cyDoubleClick};
    if (withinTime && withinDist)
    {
      _lastDblClkTime = 0;  // consume so a 4th click does not re-fire
      if (auto iter{cache.find(point.lineOffset)}; iter != cache.end())
      {
        const auto& line{*iter};
        _selection.anchor       = {point.lineOffset, 0};
        _selection.active       = {point.lineOffset, line.text.size()};
        _selection.hasSelection = true;
        _selection.text         = getSelectionText(cache, _selection);
        effects.repaint = true;
      }
      return effects;
    }
  }

  // Only text.clear(), not _selection.clear(): hasSelection must
  // stay true so the Shift+click branch below can extend it.
  _selection.text.clear();

  if (shift && _selection.hasSelection)
  {
    _selection.active = point;
  }
  else if (shift && _clickAnchor)
  {
    // Click at A, then Shift+click at B: the plain click left no selection, but its
    // point is where this one starts
    _selection.anchor       = *_clickAnchor;
    _selection.active       = point;
    _selection.hasSelection = true;
  }
  else
  {
    _selection.anchor      = point;
    _selection.active      = point;
    _selection.hasSelection = true;
  }

  _isDragging = true;
  effects.capture = true;
  effects.repaint = true;
  return effects;
}

template <typename CharT>
typename SelectionControllerT<CharT>::Effects SelectionControllerT<CharT>::mouseMove(
  const SelectionPoint& point)
{
  Effects effects{};

  if (!_isDragging)
  {
    return effects;
  }

  if (point.lineOffset == MAX_FILE_OFFSET)
  {
    return effects;
  }

  _selection.active = point;
  effects.repaint = true;
  return effects;
}

template <typename CharT>
typename SelectionControllerT<CharT>::Effects SelectionControllerT<CharT>::buttonUp(
  const LineCacheT<CharT>& cache)
{
  Effects effects{};

  if (_isDragging)
  {
    _isDragging = false;
    effects.release = true;
    if (_selection.isEmpty())
    {
      // A gesture that selected nothing is a plain click, however far the pointer
      // travelled: clear the selection, keep the point for a later Shift+click, and
      // report the clicked line as "you are here". The caller decides what else a
      // repositioning click means (e.g. dismissing a pending search wrap).
      effects.clickedLine = _selection.anchor.lineOffset;
      _clickAnchor = _selection.anchor;
      _selection.clear();
      effects.repaint = true;
    }
    else
    {
      _selection.text = getSelectionText(cache, _selection);
    }
  }

  return effects;
}

template <typename CharT>
typename SelectionControllerT<CharT>::Effects SelectionControllerT<CharT>::doubleClick(
  const SelectionPoint& point, int mouseX, int mouseY, unsigned long tickNow, const LineCacheT<CharT>& cache)
{
  Effects effects{};

  _lastDblClkTime = tickNow;
  _lastDblClkX    = mouseX;
  _lastDblClkY    = mouseY;

  if (point.lineOffset == MAX_FILE_OFFSET)
  {
    return effects;
  }

  if (auto iter{cache.find(point.lineOffset)}; iter != cache.end())
  {
    constexpr auto CHAR_INFO{[]
                            {
                              if constexpr (std::is_same_v<CharT, wchar_t>)
                              {
                                return &utf16WordChar;
                              }
                              else
                              {
                                return &utf8WordChar;
                              }
                            }()};
    if (auto [wordStart, wordEnd]{wordAt((*iter).text, point.charIndex, CHAR_INFO)}; wordStart != wordEnd)
    {
      _selection.anchor = {point.lineOffset, wordStart};
      _selection.active = {point.lineOffset, wordEnd};
      _selection.hasSelection = true;
      _selection.text = getSelectionText(cache, _selection);
      effects.repaint = true;
    }
  }

  return effects;
}

template <typename CharT>
typename SelectionControllerT<CharT>::Effects SelectionControllerT<CharT>::selectAll(
  const LineCacheT<CharT>& cache)
{
  Effects effects{};

  auto firstLine{cache.firstLine()};
  auto lastLine{cache.lastLine()};
  if (!firstLine.empty() && !lastLine.empty())
  {
    _selection.anchor      = {firstLine.information.fileOffset, 0};
    _selection.active      = {lastLine.information.fileOffset, lastLine.text.length()};
    _selection.hasSelection = true;
    _selection.text        = getSelectionText(cache, _selection);
    effects.repaint = true;
  }

  return effects;
}

template <typename CharT>
bool SelectionControllerT<CharT>::clearIfAny()
{
  _clickAnchor.reset();
  if (_selection.hasSelection)
  {
    _selection.clear();
    return true;
  }
  return false;
}

template <typename CharT>
std::pair<uint64_t, uint64_t> SelectionControllerT<CharT>::byteRange(
  const LineCacheT<CharT>& cache) const
{
  if (_selection.isEmpty())
  {
    return {0, 0};
  }

  const auto [start, end]{_selection.ordered()};
  const uint64_t startOffset{start.lineOffset};

  // A line is exported when the selection covers at least one of its characters -- the
  // rule copy follows. A selection ending at column 0 covers none of the line it ends on:
  // dragging three whole lines lands the end point there, and that line was exported whole.
  uint64_t endOffset{end.lineOffset};
  if (end.charIndex != 0 || end.lineOffset == startOffset)
  {
    // The end line is in: find it in the cache for its fileBytes, an accurate end offset.
    const auto endIter{cache.find(end.lineOffset)};
    if (endIter.valid())
    {
      const FormattedLineT<CharT> endLine{*endIter};
      endOffset = endLine.information.fileOffset + endLine.information.fileBytes;
    }
  }

  if (endOffset <= startOffset)
  {
    return {0, 0};
  }

  return {startOffset, endOffset - startOffset};
}

// Explicit instantiations: UTF-8 (Linux GUI, tests) and UTF-16 (Windows GUI)
template class SelectionControllerT<char>;
template class SelectionControllerT<wchar_t>;

}  // namespace fview
