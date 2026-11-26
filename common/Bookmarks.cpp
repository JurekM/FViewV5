#include "Bookmarks.h"

namespace fview
{

void Bookmarks::toggle(uint64_t lineStart, uint64_t lineEnd)
{
  // We erase all bookmarks in this range. If none erased, set one at `lineStart`.
  // This effectively toggles the `isBookmarked()` state of this line.
  bool found{false};

  // Erase any bookmarks in the range [lineStart, lineEnd), including lineStart if found.
  for (auto iter{_bookmarks.lower_bound(lineStart)}; iter != _bookmarks.end() && *iter < lineEnd;)
  {
    iter = _bookmarks.erase(iter);
    found = true;
  }

  // The bookmark was not there, we are adding it.
  if (!found)
  {
    _bookmarks.insert(lineStart);
  }

  // The bookmark list is always modified by this method.
  onModified();
}

void Bookmarks::clear()
{
  _bookmarks.clear();
  onModified();
}

bool Bookmarks::set(uint64_t offset)
{
  return _bookmarks.insert(offset).second;
}

size_t Bookmarks::addLines(std::span<const std::pair<uint64_t, uint64_t>> lines)
{
  size_t added{0};
  for (const auto& [lineStart, lineEnd] : lines)
  {
    if (!isBookmarked(lineStart, lineEnd) && _bookmarks.insert(lineStart).second)
    {
      ++added;
    }
  }
  if (0 < added)
  {
    onModified();
  }
  return added;
}

std::pair<uint64_t, bool> Bookmarks::first() const
{
  return _bookmarks.empty() ? std::pair{uint64_t{0}, false} : std::pair{*_bookmarks.begin(), true};
}

std::pair<uint64_t, bool> Bookmarks::last() const
{
  return _bookmarks.empty() ? std::pair{uint64_t{0}, false} : std::pair{*_bookmarks.rbegin(), true};
}

bool Bookmarks::isBookmarked(uint64_t lineStart, uint64_t lineEnd) const
{
  auto iter{_bookmarks.lower_bound(lineStart)};
  return iter != _bookmarks.end() && *iter < lineEnd;
}

std::pair<uint64_t, bool> Bookmarks::next(uint64_t fromOffset) const
{
  if (_bookmarks.empty())
  {
    return {UINT64_MAX, false};
  }

  auto iter{_bookmarks.upper_bound(fromOffset)};
  return iter != _bookmarks.end() ? std::pair{*iter, false} : std::pair{*_bookmarks.begin(), true};
}

std::pair<uint64_t, bool> Bookmarks::prev(uint64_t fromOffset) const
{
  if (_bookmarks.empty())
  {
    return {UINT64_MAX, false};
  }

  auto iter{_bookmarks.lower_bound(fromOffset)};
  const bool wrap{iter == _bookmarks.begin()};
  iter = (wrap ? --_bookmarks.end() : --iter);
  return {*iter, wrap};
}

} // namespace fview
