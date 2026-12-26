// SelectionState.h
// Encoding-templated text-selection state + selection-text builder (5b-0
// pattern). The Windows GUI aliases SelectionStateT<wchar_t> under its
// original name (guiwin32/rendering/SelectionState.h shim); a UTF-8 GUI uses
// SelectionStateT<char>.

#pragma once

#include <algorithm>
#include <array>
#include <string>
#include <string_view>
#include <utility>

#include "LineCache.h"
#include "ScrollModel.h"  // fview::SelectionPoint

namespace fview
{

/// @brief Character selection range owned by the content view.
/// @details anchor is fixed when the mouse button goes down; active follows
///          the mouse. Either may be the document-earlier endpoint.
///          All rendering and clipboard code uses ordered() to get (start, end).
///          text holds the committed selection text, populated at mouse-up and
///          double-click. It is cleared at the start of each new drag and
///          whenever clear() is called.
template <typename CharT>
struct SelectionStateT
{
  SelectionPoint anchor{};
  SelectionPoint active{};
  bool           hasSelection{false};
  std::basic_string<CharT> text{};

  [[nodiscard]] bool isEmpty() const
  {
    return !hasSelection || anchor == active;
  }

  /// @brief Returns (start, end) in document order (start <= end).
  [[nodiscard]] std::pair<SelectionPoint, SelectionPoint> ordered() const
  {
    return anchor <= active ? std::make_pair(anchor, active)
                            : std::make_pair(active, anchor);
  }

  /// @brief The columns of the line at @p lineOffset that the selection covers, as
  ///        [first, second); first == second when it covers none.
  /// @details The first line is covered from the selection's start column, the last up to
  ///          its end column, any line between them whole. Both renderers draw selection from
  ///          this through composeRuns(), not in a separate overlay pass.
  [[nodiscard]] std::pair<size_t, size_t> columnsOn(uint64_t lineOffset, size_t lineLength) const
  {
    if (isEmpty())
    {
      return {0, 0};
    }
    const auto [start, end]{ordered()};
    if (lineOffset < start.lineOffset || end.lineOffset < lineOffset)
    {
      return {0, 0};
    }
    // Not std::min: windows.h defines a min() macro, and this header is included after it.
    const auto toLine{[lineLength](size_t column) { return column < lineLength ? column : lineLength; }};
    const size_t first{toLine(lineOffset == start.lineOffset ? start.charIndex : 0)};
    const size_t last{toLine(lineOffset == end.lineOffset ? end.charIndex : lineLength)};
    return first < last ? std::make_pair(first, last) : std::make_pair(size_t{0}, size_t{0});
  }

  void clear()
  {
    hasSelection = false;
    anchor = {};
    active = {};
    text.clear();
  }
};

/// @brief Build a plain-text string from a selection range in the line cache.
/// @param cache     The line cache to read lines from.
/// @param selection The selection range (anchor and active endpoints, either order).
/// @param lineBreak Joiner for multi-line selections.
/// @return Selected text; empty if the selection is empty or its start offset
///         is not present in the cache.
template <typename CharT>
[[nodiscard]] std::basic_string<CharT> getSelectionText(
  const LineCacheT<CharT>& cache, const SelectionStateT<CharT>& selection,
  std::basic_string_view<CharT> lineBreak)
{
  if (selection.isEmpty())
  {
    return {};
  }

  auto [selStart, selEnd]{selection.ordered()};

  std::basic_string<CharT> text;
  auto iter{cache.find(selStart.lineOffset)};
  const auto end{cache.end()};

  for (; iter != end; ++iter)
  {
    const auto& line{*iter};
    const uint64_t lineOffset{line.information.fileOffset};

    if (selEnd.lineOffset < lineOffset)
    {
      break;
    }

    size_t charStart{lineOffset == selStart.lineOffset ? selStart.charIndex : 0};
    size_t charEnd{lineOffset == selEnd.lineOffset ? selEnd.charIndex : line.text.length()};
    charStart = charStart < line.text.length() ? charStart : line.text.length();
    charEnd   = charEnd   < line.text.length() ? charEnd   : line.text.length();

    if (!text.empty())
    {
      text += lineBreak;
    }

    if (charStart < charEnd)
    {
      text.append(line.text.substr(charStart, charEnd - charStart));
    }
  }

  return text;
}

/// @brief Overload with the historical default joiner: CRLF (Windows-identical
/// clipboard text). A Unix GUI passes "\n" to the three-argument overload.
template <typename CharT>
[[nodiscard]] std::basic_string<CharT> getSelectionText(
  const LineCacheT<CharT>& cache, const SelectionStateT<CharT>& selection)
{
  static constexpr std::array<CharT, 2> CRLF{CharT{'\r'}, CharT{'\n'}};
  return getSelectionText(cache, selection,
                          std::basic_string_view<CharT>{CRLF.data(), CRLF.size()});
}

}  // namespace fview
