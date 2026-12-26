// LineCache.h
// Block-based line cache for efficient file display

/// @file LineCache.h
/// @brief Consecutive block cache with intelligent stitching for seamless scrolling.
///
/// @section cache_stitching Cache Stitching
///
/// The LineCache maintains a contiguous range of formatted text blocks covering
/// consecutive file offsets. When new blocks arrive, they are "stitched" to the
/// existing cache based on their relationship to the current cache range.
///
/// @subsection block_relationships Block Relationship Cases
///
/// The cache handles five distinct cases when a new block arrives:
///
/// 1. **Empty Cache**: Block is added directly (trivial case).
///
/// 2. **Block Inside Cache**: Block range is entirely within cache range.
///    This happens when a stale request completes after the cache was already
///    extended. The block is ignored since we already have this data.
///
/// 3. **Adjacent at End**: Block starts exactly where cache ends.
///    This is the normal forward scrolling case. Block is appended.
///
/// 4. **Adjacent at Front**: Block ends exactly where cache starts.
///    This is the normal backward scrolling case. Block is prepended.
///
/// 5. **Overlap at End**: Block starts before cache ends but extends beyond.
///    This occurs when the last line was incomplete (cut at chunk boundary).
///    The overlapping portion is trimmed from both cache and new block,
///    then the remainder is stitched together.
///
/// 6. **Overlap at Front**: Block starts before cache and overlaps cache start.
///    Similar to overlap at end but for backward scrolling.
///
/// 7. **Non-Adjacent**: Block has no relationship to cache (gap or far jump).
///    Cache is cleared and block becomes the new cache content.
///
/// @subsection incomplete_lines Incomplete Line Handling
///
/// When reading files in chunks, a line may be split across chunk boundaries.
/// The formatter marks such lines as "incomplete". When the next chunk arrives
/// with the continuation, the cache:
/// - Removes the incomplete line from the end of the existing cache
/// - Removes any partial line from the start of the new block
/// - Stitches the blocks together at the corrected boundary
///
/// This ensures the displayed text never shows truncated lines.
///
/// @subsection backward_reads Backward Reading
///
/// Backward reads request data ending at a specific offset rather than starting
/// at it. The first line of such data may be truncated (it started in earlier
/// data we don't have). The Manager never continues reading after a backward
/// request because we cannot determine where the previous valid line begins.
/// If more lines are needed, the GUI self-heals by requesting additional data.
///
/// @subsection encoding Character Encoding
///
/// The cache is templated on the block character type: LineCacheT<wchar_t>
/// caches the Windows GUI's UTF-16 blocks, LineCacheT<char> the backend's
/// native UTF-8 blocks (for CLI-style consumers and future non-Windows GUIs).
/// All stitching logic operates on LineDescriptor byte ranges, which are
/// encoding-independent — only the text payload differs. Both instantiations
/// are explicit (bottom of LineCache.cpp), keeping this header light.
///
/// @subsection thread_safety Thread Safety
///
/// All LineCache operations occur on the GUI thread during Windows message
/// handling. The Windows message queue provides sequential processing,
/// eliminating the need for internal locking.

#pragma once

#include <cstdint>
#include <map>
#include <memory>
#include <span>
#include <optional>
#include <string>

#include "FormattedData.h"

namespace fview
{

/// @brief Where Next/Previous Error lands: an error line's offset, and whether the walk wrapped.
struct ErrorStop
{
  uint64_t offset{0};
  bool wrapped{false};
};

// Line cache - stores FormattedBlocks from backend, as one contiguous range of the file.
// Eviction keeps what is on screen and what was just read, and trims the far end to a byte
// budget (setMaxBytes(), closeBatch()).
// Stateless API - client manages iteration state
template <typename CharT>
class LineCacheT
{
public:
  using BlockPtr = std::shared_ptr<FormattedBlockT<CharT>>;
  using Line = FormattedLineT<CharT>;
  using BlockMap = std::map<uint64_t, BlockPtr>;

  /// @brief Iterator for iterating through cached lines
  /// @details
  /// It is expected that this cache is only accessed from one thread.
  /// The assumption is valid as of this writing since only the GUI thread
  /// accesses the LineCache.
  class LineIterator
  {
  public:
    // Standard iterator typedefs
    using iterator_category = std::bidirectional_iterator_tag;
    using value_type = Line;
    using difference_type = std::ptrdiff_t;
    using pointer = const Line*;
    using reference = const Line&;

    // Default constructor (creates end iterator)
    LineIterator() = delete;

    /// Constructor with no position - end().
    /// @param cache The block cache to iterate over.
    LineIterator(const BlockMap& cache);

    /// Constructor with position - find() result.
    /// @param cache The block cache to iterate over.
    /// @param offset The file offset to start at.
    /// @param begin Use 'true' top create begin() iterator.
    LineIterator(const BlockMap& cache, uint64_t offset, bool begin = false);

    // Dereference operators
    [[nodiscard]] Line operator*() const;
    [[nodiscard]] Line operator->() const
    {
      return **this;
    }

    // Pre-increment
    LineIterator& operator++();

    // Post-increment
    LineIterator operator++(int);

    // Pre-decrement
    LineIterator& operator--();

    // Post-decrement
    LineIterator operator--(int);

    // Equality comparison
    bool operator==(const LineIterator& other) const;

    // Check if iterator is valid (not end)
    [[nodiscard]] bool valid() const
    {
      return _biter != _blocks.end();
    }

    [[nodiscard]] explicit operator bool() const
    {
      return valid();
    }

  private:
    friend class LineCacheT;

    const BlockMap& _blocks;
    BlockMap::const_iterator _biter;
    size_t _currentLine{0};
  };

  LineCacheT() = default;
  ~LineCacheT() = default;

  // Find line containing specified file offset
  // Returns iterator to line, or end() if not found in cache
  [[nodiscard]] LineIterator find(uint64_t fileOffset) const;

  // Get begin iterator (for range-based loops and comparisons)
  [[nodiscard]] LineIterator begin() const;

  // Get end iterator (for range-based loops and comparisons)
  [[nodiscard]] LineIterator end() const
  {
    return LineIterator(_blockCache);
  }

  [[nodiscard]] Line firstLine() const
  {
    auto iter{begin()};
    return iter.valid() ? *iter : Line{};
  }

  [[nodiscard]] Line lastLine() const
  {
    auto iter{_blockCache.end()};
    iter = _blockCache.empty() ? _blockCache.end() : --iter;
    return iter == _blockCache.end() ? Line{} : iter->second->lastLine();
  }

  /// @brief Count how many lines exist starting at the given offset
  /// @param position File position to start at
  /// @param lines How many lines are needed
  /// @param backward Lines before the above position are needed
  /// @return The number of lines following offset, up to maxLines
  [[nodiscard]] bool hasLines(uint64_t position, size_t lines, bool backward);

  // Add formatted block to cache (from StreamingFileSession)
  void addBlock(const BlockPtr& block);

  /// @brief Add everything one read returned, in an order that keeps every block
  /// touching the cache as it arrives.
  /// @details addBlock() judges each block against the cache alone, so a block that does
  /// not touch it reads as a jump and clears the cache. A backward read meets the cache
  /// only with its last block: a Release chunk is formatted as several blocks, delivered
  /// in file order, and the first of them landed clear of the cache and wiped it — every
  /// Page Up across a chunk boundary, unseen because the view then re-read what it had
  /// just thrown away. Debug never showed it: a 4 KB chunk is always one block. The split
  /// is PlainTextFormatter's, at _formattedTextBlockSize (1 MB of formatted text); the
  /// hex and strings formatters return one block per chunk, so only the text view hit it.
  ///
  /// When the read grows the cache at its front, the blocks are added nearest-first,
  /// sorted by start offset rather than reversed, because a backward read continuing
  /// across chunks delivers the chunks nearest-first but each chunk's blocks in file
  /// order. Anything else — forward reads, jumps, an empty cache — keeps its order, which
  /// already works. The decision is made from the blocks' ranges, never from the read's
  /// direction: a Go To returns backward context and forward data together.
  /// @param blocks One read's blocks: one DataProviderT result, or one Manager::getNext().
  void addBlocks(std::span<const BlockPtr> blocks);

  // Clear all cached blocks
  void clear();

  // Get offset range for entire cache
  [[nodiscard]] ByteRange cacheRange() const;

  /// @brief How many bytes of the file the cache may span before closeBatch() trims it.
  /// @details File bytes, not lines: a line count meant ~70 screens in a 4 KB Debug chunk
  /// and a seventh of one block in a 4 MB Release chunk, where it evicted what was on
  /// screen. Both GUIs set a whole number of chunks. 0 = unlimited (the default).
  void setMaxBytes(uint64_t maxBytes)
  {
    _maxBytes = maxBytes;
  }

  /// @brief Signal the start of a new navigation batch.
  /// Call before issuing a data request for a new user action (scroll, goto,
  /// open). Eviction via closeBatch() will never remove a block that holds any of
  /// the bytes added since then, protecting data just fetched for this action.
  void openBatch()
  {
    _batchRange.reset();
  }

  /// @brief Finalize the current batch and trim the cache to its byte budget.
  /// @param visible The file range on screen, [topOffset, nextOffset); empty when nothing
  ///        is drawn yet.
  /// @details Whole blocks are evicted from whichever end lies farther from what is
  /// protected, until the cache spans no more than setMaxBytes(). Protected is the span from
  /// @p visible through everything added since openBatch(): a block touching it is never
  /// evicted, however far over budget that leaves the cache. Judged by position, never by
  /// counting blocks or by the direction of the last add -- both of which once evicted the
  /// block just read, or the bottom half of the screen.
  /// Safe to call repeatedly; a no-op when eviction is disabled (setMaxBytes(0)).
  void closeBatch(ByteRange visible = {});

  /// @brief What the cache did since the last call, in one line, and start counting again.
  /// @details For the display's info log: one line per data arrival saying where the new
  /// blocks went (front, end, or a new range on a jump), how many arrived stale, what was
  /// evicted, and the resulting range. The per-block and per-eviction detail behind it is
  /// at debug and trace. Kept out of closeBatch(), which a preview cache calls too: only
  /// the document's cache belongs in the log, so its owner asks.
  /// @returns an empty string when nothing was added, ignored or evicted.
  [[nodiscard]] std::string takeChangeSummary();

  /// @brief Total lines currently held across all blocks (diagnostics / testing)
  [[nodiscard]] size_t getTotalLines() const
  {
    return _totalLines;
  }

  /// @brief How many error lines the cache holds.
  /// @details A failed read is always a block of exactly one error line
  /// (Formatter::readErrorBlocks()), so this is a count of blocks, kept wherever the line
  /// total is kept and never a scan of lines. An error is navigable only while cached:
  /// eviction removes it with its block, and nothing remembers it beyond that.
  [[nodiscard]] size_t getErrorLineCount() const
  {
    return _errorBlocks;
  }

  /// @brief Whether Next/Previous Error has anywhere to go. Read when a menu opens.
  [[nodiscard]] bool hasErrorLines() const
  {
    return 0 < _errorBlocks;
  }

  /// @brief The cached error line after (or before) @p fromOffset, wrapping within the cache.
  /// @param fromOffset The anchor: the current line, or the top line. An error line at the
  /// anchor itself is not a stop unless it is the only one, reached by wrapping.
  /// @param forward Next (true) or Previous (false).
  /// @returns nothing when no error line is cached. Walks blocks, not lines.
  [[nodiscard]] std::optional<ErrorStop> nextErrorLine(uint64_t fromOffset, bool forward) const;

  /// @brief Number of blocks currently in cache (diagnostics / testing)
  [[nodiscard]] size_t getBlockCount() const
  {
    return _blockCache.size();
  }

private:
  // Whether a read covering @p read grows the cache at its front: it starts before the
  // cache, reaches it (touching or overlapping), and does not run past its end.
  [[nodiscard]] bool growsAtFront(const ByteRange& read) const;

  // Check if two ranges are adjacent (either end-to-start or start-to-end)
  static bool isAdjacent(const ByteRange& cache, const ByteRange& block);

  // Check if new block overlaps with cache at the end
  static bool overlapsAtEnd(const ByteRange& cache, const ByteRange& block);

  // Check if new block overlaps with cache at the front
  static bool overlapsAtFront(const ByteRange& cache, const ByteRange& block);

  // Handle case: new block is non-adjacent (clear cache)
  void handleNonAdjacentBlock(const BlockPtr& block);

  // Handle case: new block overlaps at end (forward scroll with incomplete line)
  void handleOverlapAtEnd(BlockPtr block, ByteRange newBlockRange);

  // Handle case: new block overlaps at front (backward scroll)
  void handleOverlapAtFront(const BlockPtr& block, ByteRange newBlockRange);

  // Handle case: new block is adjacent or cache is empty (simple add)
  void handleAdjacentBlock(const BlockPtr& block);

  // Extend the current batch's range with a block just added.
  void addToBatch(const ByteRange& range);

  // Recompute _totalLines by summing all block line counts. Used after overlap
  // operations where lines are removed individually from existing blocks.
  [[nodiscard]] size_t recomputeTotalLines() const;

  // Whether a block is a failed read's error line, and how many the cache holds.
  [[nodiscard]] static bool isErrorBlock(const BlockPtr& block);
  [[nodiscard]] size_t recomputeErrorBlocks() const;

  // Block cache: block start offset → BlockPtr
  BlockMap _blockCache{};

  uint64_t _maxBytes{0};        // 0 = unlimited; set via setMaxBytes()
  size_t _totalLines{0};        // running total of lines across all cached blocks
  size_t _errorBlocks{0};       // blocks holding an error line, kept beside _totalLines
  std::optional<ByteRange> _batchRange{};  // what was added since openBatch(); closeBatch() keeps it

  // Counted for takeChangeSummary(), reset by it.
  struct Changes
  {
    size_t atFront{0};        // blocks added before the cache
    size_t atEnd{0};          // blocks added after it
    size_t newRange{0};       // blocks that started a new range: empty cache or a jump
    size_t addedLines{0};
    size_t stale{0};          // blocks ignored, already inside the cache
    size_t evictedBlocks{0};
    size_t evictedLines{0};
  };
  Changes _changes{};
};

/// @brief A top offset at or above @p target whose screen is wholly in the cache.
/// @details @p target itself when the @p linesVisible lines from it are cached; otherwise
/// the top that puts the last cached line at the bottom, or the cache's start when the cache
/// is shorter than a screen. Scrolling to a fully cached screen is served from the cache on
/// both platforms, so this is what lets Next/Previous Error move without causing a read --
/// a partly cached screen would ask for the failed range again.
/// @pre @p target is a line start inside the cache.
template <typename CharT>
[[nodiscard]] uint64_t cachedTopFor(LineCacheT<CharT>& cache, uint64_t target, size_t linesVisible)
{
  if (linesVisible == 0 || cache.hasLines(target, linesVisible, false))
  {
    return target;
  }
  auto iter{cache.end()};
  for (size_t walked{0}; walked < linesVisible && iter != cache.begin(); ++walked)
  {
    --iter;
  }
  return iter.valid() ? (*iter).information.fileOffset : target;
}

}  // namespace fview
