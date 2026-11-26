#include "LineCache.h"
#include <algorithm>
#include <cstdlib>
#include <iterator>
#include <string>
#include <utility>
#include <vector>
#include <spdlog/spdlog.h>

namespace
{
using fview::LineDescriptor;

bool inRange(uint64_t value, const LineDescriptor& line)
{
  return line.fileOffset <= value && value < line.nextOffset();
}

int compare(const void* left, const void* right)
{
  const auto& arg1 = *(static_cast<const LineDescriptor*>(left));
  const auto& arg2 = *(static_cast<const LineDescriptor*>(right));

  if (const bool iskey1{arg1.bufferOffset == LineDescriptor::NOT_FOUND}; iskey1)
  {
    // "arg1" is the artifical key - check if it falls within arg2's range
    const bool match = inRange(arg1.fileOffset, arg2);
    return match ? 0 : arg1.fileOffset < arg2.fileOffset ? -1
      : 1;
  }

  if (const bool iskey2{arg2.bufferOffset == LineDescriptor::NOT_FOUND}; iskey2)
  {
    // "arg2" is the artifical key - check if it falls within arg1's range
    const bool match = inRange(arg2.fileOffset, arg1);
    return match ? 0 : arg1.fileOffset < arg2.fileOffset ? -1
      : 1;
  }

  return arg1.fileOffset < arg2.fileOffset ? -1 : arg2.fileOffset < arg1.fileOffset ? 1
    : 0;
}
}

namespace fview
{

// LineIterator constructor
template <typename CharT>
LineCacheT<CharT>::LineIterator::LineIterator(const BlockMap& cache)
  : _blocks{cache}
  , _biter{_blocks.end()}
  , _currentLine{0}
{}

// LineIterator constructor
template <typename CharT>
LineCacheT<CharT>::LineIterator::LineIterator(const BlockMap& cache, uint64_t offset, bool begin)
  : _blocks{cache}
  , _biter{_blocks.end()}
  , _currentLine{0}
{
  if (begin)
  {
    _biter = _blocks.begin();
    _currentLine = 0;
  }
  else
  {
    // Find block that might contain this offset
    _biter = _blocks.upper_bound(offset);
    _biter = _biter == _blocks.begin() ? _blocks.end() : --_biter;
    if (_biter != _blocks.end())
    {
      LineDescriptor key{};
      key.fileOffset = offset;
      key.bufferOffset = LineDescriptor::NOT_FOUND;
      key.fileBytes = LineDescriptor::NOT_FOUND;
      key.lineLength = LineDescriptor::NOT_FOUND;

      auto& block{_biter->second};
      auto& lines{block->lines};
      auto found{std::bsearch(&key,
                              lines.data(), lines.size(), sizeof(LineDescriptor),
                              compare)};
      if (found)
      {
        const LineDescriptor* lineDesc = static_cast<const LineDescriptor*>(found);
        _currentLine = static_cast<size_t>(lineDesc - lines.data());
      }
      else
      {
        _biter = _blocks.end();
        _currentLine = 0;
      }
    }
  }
}

// Dereference operator - returns current line
template <typename CharT>
typename LineCacheT<CharT>::Line LineCacheT<CharT>::LineIterator::operator*() const
{
  return _biter == _blocks.end() ? Line{} : _biter->second->getLine(_currentLine);
}

// Pre-increment operator
template <typename CharT>
typename LineCacheT<CharT>::LineIterator& LineCacheT<CharT>::LineIterator::operator++()
{
  if (_biter != _blocks.end())
  {
    ++_currentLine;
    // If we reached end of current block, move to next block
    if (_biter->second->lines.size() <= _currentLine)
    {
      ++_biter;
      _currentLine = 0;
    }
  }
  return *this;
}

// Post-increment operator
template <typename CharT>
typename LineCacheT<CharT>::LineIterator LineCacheT<CharT>::LineIterator::operator++(int)
{
  LineIterator temp = *this;
  ++(*this);
  return temp;
}

// Pre-decrement operator
template <typename CharT>
typename LineCacheT<CharT>::LineIterator& LineCacheT<CharT>::LineIterator::operator--()
{
  if (_biter != _blocks.end() && 0 < _currentLine)
  {
    // If not at first line of current block, just decrement within block
    --_currentLine;
  }

  else if (_biter == _blocks.begin() || _blocks.empty())
  {
    // Already at first block or cache is empty - cannot go backward
    // Set to end() to signal invalid state (undefined behavior in STL)
    _biter = _blocks.end();
    _currentLine = 0;
  }

  else
  {
    // Move to previous block (handles both end() and first line cases)
    --_biter;

    // Position at last line of previous block
    if (_biter->second && !_biter->second->lines.empty())
    {
      _currentLine = _biter->second->lines.size() - 1;
    }
    else
    {
      _currentLine = 0;
    }
  }

  return *this;
}

// Post-decrement operator
template <typename CharT>
typename LineCacheT<CharT>::LineIterator LineCacheT<CharT>::LineIterator::operator--(int)
{
  LineIterator temp = *this;
  --(*this);
  return temp;
}

// Equality comparison
template <typename CharT>
bool LineCacheT<CharT>::LineIterator::operator==(const LineIterator& other) const
{
  return &_blocks == &other._blocks && _biter == other._biter && _currentLine == other._currentLine;
}

// Find line containing specified file offset
template <typename CharT>
typename LineCacheT<CharT>::LineIterator LineCacheT<CharT>::find(uint64_t fileOffset) const
{
  return LineIterator{_blockCache, fileOffset, false};
}

template <typename CharT>
typename LineCacheT<CharT>::LineIterator LineCacheT<CharT>::begin() const
{
  return LineIterator{_blockCache, 0ULL, true};
}

template <typename CharT>
bool LineCacheT<CharT>::hasLines(uint64_t position, size_t lines, bool backward)
{
  // No data, always fail
  if (_blockCache.empty())
  {
    return false;
  }

  const auto& firstLine{_blockCache.begin()->second->lines.front()};
  const auto lastInfo{(--_blockCache.end())->second->lastLine().information};

  // Forward: if the position is in the cache or beyond and we have EOF - success.
  if (!backward && firstLine.fileOffset <= position && lastInfo.isEndOfFile)
  {
    return true;
  }

  // Backward: if the position is in the cache (including nextOffset) and we have start of file - success.
  if (backward && position <= lastInfo.nextOffset() && firstLine.fileOffset == 0)
  {
    return true;
  }

  // Look for the offset in the cache
  auto iter{find(position)};
  auto blockIter{iter._biter};
  size_t lineIndex = iter._currentLine;

  // Handle position at nextOffset boundary for backward requests
  if (backward && blockIter == _blockCache.end() && position == lastInfo.nextOffset())
  {
    // Position is at the end of cache - start counting from last block
    blockIter = --_blockCache.end();
    lineIndex = blockIter->second->lines.size();  // All lines in block are available backward
  }

  // Position not in the cache, failed.
  if (blockIter == _blockCache.end())
  {
    return false;
  }

  // Count lines in first block (from lineIndex to end)
  const auto& firstBlock = blockIter->second;
  size_t count{backward ? lineIndex : firstBlock->lines.size() - lineIndex};

  if (backward)
  {
    // Count lines in preceding blocks
    while (count < lines && blockIter != _blockCache.begin())
    {
      --blockIter;
      const auto& block{blockIter->second};
      count += block->lines.size();
    }
  }
  else
  {
    // Count lines in subsequent blocks
    while (count < lines && ++blockIter != _blockCache.end())
    {
      const auto& block{blockIter->second};
      count += block->lines.size();
    }
  }

  return lines <= count;
}

// Add formatted block to cache with consecutive block management
template <typename CharT>
void LineCacheT<CharT>::addBlock(BlockPtr block)
{
  if (!block || block->lines.empty())
  {
    return;
  }

  // Get new block's offset range
  ByteRange newBlockRange = block->range();

  // CASE 1: Empty cache - just add
  if (_blockCache.empty())
  {
    ++_changes.newRange;
    _changes.addedLines += block->lines.size();
    _blockCache[newBlockRange.start] = block;
    _totalLines = block->lines.size();
    _errorBlocks = isErrorBlock(block) ? 1 : 0;
    addToBatch(newBlockRange);
    return;
  }

  // Get cache's current range
  ByteRange cache{cacheRange()};

  // CASE 2: Block is entirely inside cache - ignore it (stale request)
  if (cache.start <= newBlockRange.start && newBlockRange.next <= cache.next)
  {
    ++_changes.stale;
    SPDLOG_DEBUG("Block inside cache - ignoring: cache=({},{}) block=({},{})",
                cache.start, cache.next, newBlockRange.start, newBlockRange.next);
    return;
  }

  // Block will be added to the cache.
  _changes.addedLines += block->lines.size();

  if (isAdjacent(cache, newBlockRange))
  {
    // CASE 3: adjacent
    ++(cache.next == newBlockRange.start ? _changes.atEnd : _changes.atFront);
    handleAdjacentBlock(block);
  }
  else if (overlapsAtEnd(cache, newBlockRange))
  {
    // CASE 4: overlap at end (forward scroll with incomplete line)
    ++_changes.atEnd;
    handleOverlapAtEnd(block, newBlockRange);
  }
  else if (overlapsAtFront(cache, newBlockRange))
  {
    // CASE 5: overlap at front (backward scroll)
    ++_changes.atFront;
    handleOverlapAtFront(block, newBlockRange);
  }
  else
  {
    // CASE 6: non-adjacent (gap exists) - clear cache and add new block
    ++_changes.newRange;
    handleNonAdjacentBlock(block);
  }

  // Whatever of it the handler kept (an overlap at the front drops its incomplete last
  // line) is this batch's, and closeBatch() keeps it.
  if (!block->lines.empty())
  {
    addToBatch(block->range());
  }
}

template <typename CharT>
void LineCacheT<CharT>::addToBatch(const ByteRange& range)
{
  if (_batchRange)
  {
    _batchRange->start = std::min(_batchRange->start, range.start);
    _batchRange->next = std::max(_batchRange->next, range.next);
  }
  else
  {
    _batchRange = range;
  }
}

template <typename CharT>
std::string LineCacheT<CharT>::takeChangeSummary()
{
  const Changes changes{std::exchange(_changes, Changes{})};
  const size_t added{changes.atFront + changes.atEnd + changes.newRange};
  if (added == 0 && changes.stale == 0 && changes.evictedBlocks == 0)
  {
    return {};
  }

  // "added 4 at front (57456 lines), evicted 5 blocks (71820 lines);
  //  now [6211351, 10405639) in 4 blocks, 57456 lines"
  auto join = [](std::string& text, const std::string& part, const char* separator)
  {
    text += text.empty() ? part : separator + part;
  };
  std::string where{};
  if (0 < changes.atFront)
  {
    join(where, std::to_string(changes.atFront) + " at front", " and ");
  }
  if (0 < changes.atEnd)
  {
    join(where, std::to_string(changes.atEnd) + " at end", " and ");
  }
  if (0 < changes.newRange)
  {
    join(where, std::to_string(changes.newRange) + " as a new range", " and ");
  }

  std::string summary{};
  if (0 < added)
  {
    join(summary, "added " + where + " (" + std::to_string(changes.addedLines) + " lines)", ", ");
  }
  if (0 < changes.stale)
  {
    join(summary, "ignored " + std::to_string(changes.stale) + " stale", ", ");
  }
  if (0 < changes.evictedBlocks)
  {
    join(summary, "evicted " + std::to_string(changes.evictedBlocks) + " blocks ("
                    + std::to_string(changes.evictedLines) + " lines)", ", ");
  }

  const ByteRange range{cacheRange()};
  return summary + "; now [" + std::to_string(range.start) + ", " + std::to_string(range.next)
         + ") in " + std::to_string(_blockCache.size()) + " blocks, "
         + std::to_string(_totalLines) + " lines";
}

template <typename CharT>
void LineCacheT<CharT>::addBlocks(std::span<const BlockPtr> blocks)
{
  std::vector<BlockPtr> ordered{};
  ordered.reserve(blocks.size());
  ByteRange read{.start = UINT64_MAX, .next = 0};
  for (const auto& block : blocks)
  {
    if (block && !block->lines.empty())
    {
      const ByteRange range{block->range()};
      read.start = std::min(read.start, range.start);
      read.next = std::max(read.next, range.next);
      ordered.push_back(block);
    }
  }
  if (ordered.empty())
  {
    return;
  }

  if (growsAtFront(read))
  {
    // Nearest the cache first. Stable, so two blocks starting at the same offset — a
    // re-read overlap — keep the order they came in.
    std::stable_sort(ordered.begin(), ordered.end(),
                     [](const BlockPtr& left, const BlockPtr& right)
                     {
                       return right->range().start < left->range().start;
                     });
  }

  for (auto& block : ordered)
  {
    addBlock(std::move(block));
  }
}

template <typename CharT>
bool LineCacheT<CharT>::growsAtFront(const ByteRange& read) const
{
  if (_blockCache.empty())
  {
    return false;
  }
  const ByteRange cache{cacheRange()};
  return read.start < cache.start && cache.start <= read.next && read.next <= cache.next;
}

// Get offset range for entire cache
template <typename CharT>
ByteRange LineCacheT<CharT>::cacheRange() const
{
  if (_blockCache.empty())
  {
    return {.start = 0, .next = 0};
  }

  auto firstBlock = _blockCache.begin();
  auto lastBlock = --_blockCache.end();

  const ByteRange firstRange = firstBlock->second->range();
  const ByteRange lastRange = lastBlock->second->range();

  return {.start = firstRange.start, .next = lastRange.next};
}

// Check if two offsets are adjacent (exactly equal for consecutive blocks)
template <typename CharT>
bool LineCacheT<CharT>::isAdjacent(const ByteRange& cache, const ByteRange& block)
{
  return cache.next == block.start || cache.start == block.next;
}

// Check if new block overlaps with cache at the end
template <typename CharT>
bool LineCacheT<CharT>::overlapsAtEnd(const ByteRange& cache, const ByteRange& block)
{
  // Overlap at end: new block starts before cache ends, and new block ends at or after cache ends
  return (block.start < cache.next) && (cache.next <= block.next);
}

// Check if new block overlaps with cache at the front
template <typename CharT>
bool LineCacheT<CharT>::overlapsAtFront(const ByteRange& cache, const ByteRange& block)
{
  // Overlap at front: new block starts before cache starts, and new block ends after cache starts
  return (block.start < cache.start) && (cache.start < block.next);
}

// Handle case: new block is non-adjacent (clear cache)
template <typename CharT>
void LineCacheT<CharT>::handleNonAdjacentBlock(BlockPtr block)
{
  // User jumped to different file location - old data is irrelevant
  _blockCache.clear();
  _blockCache[block->lines.front().fileOffset] = block;
  _totalLines = block->lines.size();
  _errorBlocks = isErrorBlock(block) ? 1 : 0;

  {
    auto crange{cacheRange()};
    const auto& brange{block->range()};
    SPDLOG_DEBUG("after  cache=({},{}) block=({},{})", crange.start, crange.next, brange.start, brange.next);
  }
}

// Handle case: new block overlaps at end (forward scroll with incomplete line)
template <typename CharT>
void LineCacheT<CharT>::handleOverlapAtEnd(BlockPtr block, ByteRange newBlockRange)
{
  {
    auto crange{cacheRange()};
    const auto& brange{newBlockRange};
    SPDLOG_DEBUG("before cache=({},{}) block=({},{})", crange.start, crange.next, brange.start, brange.next);
  }

  // Find blocks that overlap with new block
  auto iter = _blockCache.upper_bound(newBlockRange.start);
  if (iter != _blockCache.begin())
  {
    --iter; // Go to block that might contain overlap

    // Remove overlapping lines from end of this block
    auto& existingBlock = iter->second;
    while (!existingBlock->lines.empty())
    {
      if (newBlockRange.start < existingBlock->lines.back().nextOffset())
      {
        // This line overlaps - remove it
        existingBlock->lines.pop_back();
      }
      else
      {
        break; // No more overlapping lines
      }
    }

    // If block is now empty, remove it
    if (existingBlock->lines.empty())
    {
      _blockCache.erase(iter);
    }
  }

  // Delete all blocks after the overlap point
  auto deleteFrom = _blockCache.upper_bound(newBlockRange.start);
  _blockCache.erase(deleteFrom, _blockCache.end());

  // Add new block
  _blockCache[newBlockRange.start] = block;
  _totalLines = recomputeTotalLines();
  _errorBlocks = recomputeErrorBlocks();

  {
    auto crange{cacheRange()};
    const auto& brange{newBlockRange};
    SPDLOG_DEBUG("after  cache=({},{}) block=({},{})", crange.start, crange.next, brange.start, brange.next);
  }
}

// Handle case: new block overlaps at front (backward scroll)
template <typename CharT>
void LineCacheT<CharT>::handleOverlapAtFront(BlockPtr block, ByteRange newBlockRange)
{
  {
    auto crange{cacheRange()};
    const auto& brange{newBlockRange};
    SPDLOG_DEBUG("before cache=({},{}) block=({},{})", crange.start, crange.next, brange.start, brange.next);
  }

  // Remove incomplete line from new block if present
  if (!block->lines.empty() && block->lines.back().isIncomplete)
  {
    block->lines.pop_back();

    // Recalculate end offset
    if (!block->lines.empty())
    {
      newBlockRange.next = block->lines.back().nextOffset();
    }
    else
    {
      // Block is now empty - don't add it
      return;
    }
  }

  // Remove overlapping lines from front of existing blocks
  auto iter = _blockCache.begin();
  while (iter != _blockCache.end())
  {
    auto& existingBlock = iter->second;
    bool modified = false;

    // Remove lines that overlap with new block
    while (!existingBlock->lines.empty())
    {
      const auto& firstLine = existingBlock->lines.front();

      if (firstLine.fileOffset < newBlockRange.next)
      {
        existingBlock->lines.erase(existingBlock->lines.begin());
        modified = true;
      }
      else
      {
        break; // No more overlapping lines
      }
    }

    // If block is now empty, remove it
    if (existingBlock->lines.empty())
    {
      iter = _blockCache.erase(iter);
    }
    else if (modified)
    {
      // Block was modified - need to re-key it with new first line offset
      const uint64_t oldKey = iter->first;
      const uint64_t newKey = existingBlock->lines.front().fileOffset;

      if (oldKey != newKey)
      {
        auto temp = existingBlock;
        iter = _blockCache.erase(iter);
        _blockCache[newKey] = temp;
        // Don't increment - we already advanced by erase
      }
      else
      {
        ++iter;
      }
    }
    else
    {
      ++iter;
    }
  }

  // Add new block (if it still has lines)
  if (!block->lines.empty())
  {
    _blockCache[block->lines.front().fileOffset] = block;
  }
  _totalLines = recomputeTotalLines();
  _errorBlocks = recomputeErrorBlocks();

  {
    auto crange{cacheRange()};
    const auto& brange{newBlockRange};
    SPDLOG_DEBUG("after  cache=({},{}) block=({},{})", crange.start, crange.next, brange.start, brange.next);
  }
}

// Handle case: new block is adjacent or cache is empty (simple add)
template <typename CharT>
void LineCacheT<CharT>::handleAdjacentBlock(BlockPtr block)
{
  const auto crange{cacheRange()};
  const auto brange{block->range()};
  SPDLOG_TRACE("adjacent block: cache=({},{}) block=({},{}) lines={} at {} totalLines={}",
               crange.start, crange.next, brange.start, brange.next, block->lines.size(),
               crange.next == brange.start ? "end" : "front", _totalLines);

  _blockCache[block->lines.front().fileOffset] = block;
  _totalLines += block->lines.size();
  _errorBlocks += isErrorBlock(block) ? 1 : 0;
}

template <typename CharT>
void LineCacheT<CharT>::closeBatch(ByteRange visible)
{
  if (_maxBytes == 0 || _blockCache.size() < 2)
  {
    return;
  }

  // What must stay: the screen, the read just made, and everything between them -- a Page
  // Up's new screen straddles the two. Either may be missing; with neither, nothing is
  // protected and eviction simply trims the front.
  std::optional<ByteRange> keep{_batchRange};
  if (visible.start < visible.next)
  {
    if (keep)
    {
      keep->start = std::min(keep->start, visible.start);
      keep->next = std::max(keep->next, visible.next);
    }
    else
    {
      keep = visible;
    }
  }
  const auto touchesKeep{[&keep](const ByteRange& range)
                         { return keep && range.start < keep->next && keep->start < range.next; }};

  while (1 < _blockCache.size())
  {
    const ByteRange cache{cacheRange()};
    if (cache.next - cache.start <= _maxBytes)
    {
      break;
    }

    const auto front{_blockCache.begin()};
    const auto back{std::prev(_blockCache.end())};
    const bool frontFree{!touchesKeep(front->second->range())};
    const bool backFree{!touchesKeep(back->second->range())};
    if (!frontFree && !backFree)
    {
      SPDLOG_DEBUG("LineCache eviction stops: both ends hold kept bytes, cache [{}, {}) over budget {}",
                   cache.start, cache.next, _maxBytes);
      break;
    }

    // The farther end from what is kept goes first; with nothing kept, the front.
    bool evictFront{frontFree};
    if (frontFree && backFree && keep)
    {
      const uint64_t frontGap{keep->start - cache.start};
      const uint64_t backGap{cache.next - keep->next};
      evictFront = backGap <= frontGap;
    }

    const auto victim{evictFront ? front : back};
    const size_t victimLines{victim->second->lines.size()};
    SPDLOG_DEBUG("LineCache evicts {} block [{}, {}), {} lines", evictFront ? "front" : "back",
                 victim->second->range().start, victim->second->range().next, victimLines);
    _totalLines -= victimLines;
    _errorBlocks -= isErrorBlock(victim->second) ? 1 : 0;
    ++_changes.evictedBlocks;
    _changes.evictedLines += victimLines;
    _blockCache.erase(victim);
  }
}

template <typename CharT>
size_t LineCacheT<CharT>::recomputeTotalLines() const
{
  size_t total{0};
  for (const auto& [key, block] : _blockCache)
  {
    total += block->lines.size();
  }
  return total;
}

template <typename CharT>
bool LineCacheT<CharT>::isErrorBlock(const BlockPtr& block)
{
  return block && !block->lines.empty() && block->lines.front().isErrorMessage;
}

template <typename CharT>
size_t LineCacheT<CharT>::recomputeErrorBlocks() const
{
  size_t count{0};
  for (const auto& [key, block] : _blockCache)
  {
    count += isErrorBlock(block) ? 1 : 0;
  }
  return count;
}

template <typename CharT>
std::optional<ErrorStop> LineCacheT<CharT>::nextErrorLine(uint64_t fromOffset, bool forward) const
{
  if (_errorBlocks == 0)
  {
    return std::nullopt;
  }

  // Blocks are keyed by their first line, and an error block is one line, so the key is
  // the error line's offset. Search past the anchor first, then wrap over the rest.
  const auto isError{[](const auto& entry) { return isErrorBlock(entry.second); }};
  if (forward)
  {
    const auto from{_blockCache.upper_bound(fromOffset)};
    if (const auto found{std::find_if(from, _blockCache.end(), isError)}; found != _blockCache.end())
    {
      return ErrorStop{found->first, false};
    }
    if (const auto found{std::find_if(_blockCache.begin(), from, isError)}; found != from)
    {
      return ErrorStop{found->first, true};
    }
  }
  else
  {
    using Reverse = std::reverse_iterator<typename BlockMap::const_iterator>;
    const Reverse from{_blockCache.lower_bound(fromOffset)};
    if (const auto found{std::find_if(from, _blockCache.rend(), isError)}; found != _blockCache.rend())
    {
      return ErrorStop{found->first, false};
    }
    if (const auto found{std::find_if(_blockCache.rbegin(), from, isError)}; found != from)
    {
      return ErrorStop{found->first, true};
    }
  }
  return std::nullopt;
}

// Clear all cached blocks
template <typename CharT>
void LineCacheT<CharT>::clear()
{
  _blockCache.clear();
  _totalLines = 0;
  _errorBlocks = 0;
  _changes = Changes{};
}

// The only two instantiations that will ever be needed: UTF-16 for the Windows
// GUI today, UTF-8 for the CLI-style consumers and a future non-Windows GUI.
// Explicit instantiation keeps the implementation in this .cpp (no header-only
// rewrite forced by templating).
template class LineCacheT<char>;
template class LineCacheT<wchar_t>;

}  // namespace fview
