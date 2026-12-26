// LineCacheTypedTests.cpp
// Typed tests running the LineCacheT stitching algorithm against BOTH
// instantiations (UTF-8 char and UTF-16 wchar_t) — proof that the seven
// block-relationship cases are encoding-agnostic, not just an assertion.
// The wide-only behavioral suite lives in LineCacheTests.cpp; this file
// covers the shared algorithm surface per character type and is part of
// the platform-agnostic test set (no GUI dependency).

#include <gtest/gtest.h>
#include <memory>
#include <string>
#include <vector>
#include "LineCache.h"

using namespace fview;

namespace
{
template <typename CharT>
std::basic_string<CharT> widen(std::string_view text)
{
  return std::basic_string<CharT>{text.begin(), text.end()};
}

// Build a block of consecutive lines starting at startOffset; each line
// consumes text.length()+1 file bytes (as if terminated by a newline).
template <typename CharT>
std::shared_ptr<FormattedBlockT<CharT>> makeBlock(uint64_t startOffset,
                                                  const std::vector<std::string>& lines,
                                                  bool lastIsEof = false)
{
  auto block{std::make_shared<FormattedBlockT<CharT>>()};

  uint64_t currentOffset{startOffset};
  for (const auto& lineText : lines)
  {
    const auto text{widen<CharT>(lineText)};

    LineDescriptor desc{};
    desc.fileOffset = currentOffset;
    desc.fileBytes = lineText.length() + 1;  // +1 for newline
    desc.bufferOffset = block->textBuffer.size();
    desc.lineLength = text.length();

    block->textBuffer.append(text);
    block->textBuffer.push_back(CharT{'\0'});
    block->lines.push_back(desc);

    currentOffset += desc.fileBytes;
  }

  if (lastIsEof && !block->lines.empty())
  {
    block->lines.back().isEndOfFile = true;
  }

  return block;
}
}

namespace
{

template <typename CharT>
class LineCacheTypedTests : public ::testing::Test
{
};

}  // namespace

using CacheCharTypes = ::testing::Types<char, wchar_t>;
TYPED_TEST_SUITE(LineCacheTypedTests, CacheCharTypes);

TYPED_TEST(LineCacheTypedTests, AdjacentAtEnd_Appends)
{
  LineCacheT<TypeParam> cache;
  cache.addBlock(makeBlock<TypeParam>(0, {"Line1", "Line2"}));    // (0,12)
  cache.addBlock(makeBlock<TypeParam>(12, {"Line3", "Line4"}));   // (12,24)

  EXPECT_EQ(cache.getBlockCount(), 2U);
  EXPECT_EQ(cache.getTotalLines(), 4U);
  EXPECT_EQ(cache.cacheRange().start, 0U);
  EXPECT_EQ(cache.cacheRange().next, 24U);

  auto iter{cache.begin()};
  EXPECT_EQ((*iter).text, widen<TypeParam>("Line1"));
  ++iter; ++iter;
  EXPECT_EQ((*iter).text, widen<TypeParam>("Line3"));  // Crossed the block boundary
}

TYPED_TEST(LineCacheTypedTests, AdjacentAtFront_Prepends)
{
  LineCacheT<TypeParam> cache;
  cache.addBlock(makeBlock<TypeParam>(12, {"Line3", "Line4"}));
  cache.addBlock(makeBlock<TypeParam>(0, {"Line1", "Line2"}));    // ends exactly at 12

  EXPECT_EQ(cache.getBlockCount(), 2U);
  EXPECT_EQ(cache.cacheRange().start, 0U);
  EXPECT_EQ(cache.cacheRange().next, 24U);
  EXPECT_EQ((*cache.begin()).text, widen<TypeParam>("Line1"));
}

TYPED_TEST(LineCacheTypedTests, BlockInsideCache_Ignored)
{
  LineCacheT<TypeParam> cache;
  cache.addBlock(makeBlock<TypeParam>(0, {"Line1", "Line2", "Line3", "Line4"}));  // (0,24)

  cache.addBlock(makeBlock<TypeParam>(6, {"Stale"}));  // entirely inside

  EXPECT_EQ(cache.getBlockCount(), 1U);
  EXPECT_EQ(cache.getTotalLines(), 4U);
  auto iter{cache.find(6)};
  ASSERT_TRUE(iter.valid());
  EXPECT_EQ((*iter).text, widen<TypeParam>("Line2"));  // original content survived
}

TYPED_TEST(LineCacheTypedTests, OverlapAtEnd_TrimsOldTailAndStitches)
{
  LineCacheT<TypeParam> cache;

  // Cache with an incomplete last line: "Line1"(0,6) + partial "Par"(6,10)
  auto first{makeBlock<TypeParam>(0, {"Line1", "Par"})};
  first->lines.back().isIncomplete = true;
  cache.addBlock(first);

  // Re-read starting at the incomplete line delivers the full line and one more
  cache.addBlock(makeBlock<TypeParam>(6, {"Partial", "Line3"}));  // (6,20)

  EXPECT_EQ(cache.cacheRange().start, 0U);
  EXPECT_EQ(cache.cacheRange().next, 20U);

  auto iter{cache.find(6)};
  ASSERT_TRUE(iter.valid());
  EXPECT_EQ((*iter).text, widen<TypeParam>("Partial"));  // stitched, not the fragment
}

TYPED_TEST(LineCacheTypedTests, OverlapAtFront_TrimsAndStitches)
{
  LineCacheT<TypeParam> cache;
  cache.addBlock(makeBlock<TypeParam>(12, {"Line3", "Line4"}));   // (12,24)

  // Backward read overlapping cache start: covers (0,18) — its last line
  // duplicates cached "Line3"
  cache.addBlock(makeBlock<TypeParam>(0, {"Line1", "Line2", "Line3"}));

  EXPECT_EQ(cache.cacheRange().start, 0U);
  EXPECT_EQ(cache.cacheRange().next, 24U);

  // Every offset resolves to exactly one line; byte coverage is contiguous
  size_t count{0};
  uint64_t nextExpected{0};
  for (auto iter{cache.begin()}; iter.valid(); ++iter, ++count)
  {
    EXPECT_EQ((*iter).information.fileOffset, nextExpected);
    nextExpected = (*iter).information.nextOffset();
  }
  EXPECT_EQ(count, 4U);
  EXPECT_EQ(nextExpected, 24U);
}

TYPED_TEST(LineCacheTypedTests, NonAdjacent_ClearsCacheAndAddsNew)
{
  LineCacheT<TypeParam> cache;
  cache.addBlock(makeBlock<TypeParam>(0, {"Line1", "Line2"}));
  cache.addBlock(makeBlock<TypeParam>(100, {"Line3", "Line4"}));  // far jump

  EXPECT_FALSE(cache.find(0).valid());
  auto iter{cache.find(100)};
  ASSERT_TRUE(iter.valid());
  EXPECT_EQ((*iter).text, widen<TypeParam>("Line3"));
}

TYPED_TEST(LineCacheTypedTests, HasLines_ForwardAndBackward)
{
  LineCacheT<TypeParam> cache;
  cache.addBlock(makeBlock<TypeParam>(0, {"Line1", "Line2", "Line3", "Line4", "Line5"}));

  EXPECT_TRUE(cache.hasLines(0, 3, false));
  EXPECT_TRUE(cache.hasLines(24, 3, true));
  EXPECT_FALSE(cache.hasLines(1000, 1, false));
}

namespace
{
/// Lines in the cache follow each other with no gap or overlap; returns the line count.
template <typename CharT>
size_t expectContiguous(const LineCacheT<CharT>& cache)
{
  size_t count{0};
  uint64_t nextExpected{cache.cacheRange().start};
  for (auto iter{cache.begin()}; iter.valid(); ++iter, ++count)
  {
    EXPECT_EQ((*iter).information.fileOffset, nextExpected);
    nextExpected = (*iter).information.nextOffset();
  }
  return count;
}
}  // namespace

// The Release Page Up defect: one backward read formatted as several blocks, delivered in
// file order. Fed to addBlock() one at a time, the first block does not touch the cache,
// reads as a jump, and clears it. Every line here is 6 bytes ("LineN" + newline).
TYPED_TEST(LineCacheTypedTests, AddBlocks_BackwardReadInFileOrder_PrependsWithoutClearing)
{
  LineCacheT<TypeParam> cache;
  cache.addBlock(makeBlock<TypeParam>(24, {"Line5", "Line6"}));   // (24,36)

  const std::vector<std::shared_ptr<FormattedBlockT<TypeParam>>> read{
    makeBlock<TypeParam>(0, {"Line1", "Line2"}),     // (0,12): does not touch the cache
    makeBlock<TypeParam>(12, {"Line3", "Line4"})};   // (12,24): does
  cache.addBlocks(read);

  EXPECT_EQ(cache.cacheRange().start, 0U);
  EXPECT_EQ(cache.cacheRange().next, 36U) << "the cached lines must survive";
  EXPECT_EQ(expectContiguous(cache), 6U);
  EXPECT_EQ((*cache.begin()).text, widen<TypeParam>("Line1"));
}

// A backward read that continues across chunks: chunks arrive nearest-first, each
// chunk's blocks in file order -- neither the given order nor its reverse works.
TYPED_TEST(LineCacheTypedTests, AddBlocks_BackwardReadAcrossChunks_PrependsWithoutClearing)
{
  LineCacheT<TypeParam> cache;
  cache.addBlock(makeBlock<TypeParam>(48, {"Line9", "LineA"}));   // (48,60)

  const std::vector<std::shared_ptr<FormattedBlockT<TypeParam>>> read{
    makeBlock<TypeParam>(24, {"Line5", "Line6"}),    // nearer chunk, first block
    makeBlock<TypeParam>(36, {"Line7", "Line8"}),    // nearer chunk, second block
    makeBlock<TypeParam>(0, {"Line1", "Line2"}),     // farther chunk, first block
    makeBlock<TypeParam>(12, {"Line3", "Line4"})};   // farther chunk, second block
  cache.addBlocks(read);

  EXPECT_EQ(cache.cacheRange().start, 0U);
  EXPECT_EQ(cache.cacheRange().next, 60U);
  EXPECT_EQ(expectContiguous(cache), 10U);
}

// A backward read whose nearest block overlaps the cache front still stitches.
TYPED_TEST(LineCacheTypedTests, AddBlocks_BackwardReadOverlappingTheFront_Stitches)
{
  LineCacheT<TypeParam> cache;
  cache.addBlock(makeBlock<TypeParam>(12, {"Line3", "Line4"}));   // (12,24)

  const std::vector<std::shared_ptr<FormattedBlockT<TypeParam>>> read{
    makeBlock<TypeParam>(0, {"Line1"}),              // (0,6)
    makeBlock<TypeParam>(6, {"Line2", "Line3"})};    // (6,18): duplicates cached Line3
  cache.addBlocks(read);

  EXPECT_EQ(cache.cacheRange().start, 0U);
  EXPECT_EQ(cache.cacheRange().next, 24U);
  EXPECT_EQ(expectContiguous(cache), 4U);
}

TYPED_TEST(LineCacheTypedTests, AddBlocks_ForwardRead_AppendsInOrder)
{
  LineCacheT<TypeParam> cache;
  cache.addBlock(makeBlock<TypeParam>(0, {"Line1", "Line2"}));    // (0,12)

  const std::vector<std::shared_ptr<FormattedBlockT<TypeParam>>> read{
    makeBlock<TypeParam>(12, {"Line3", "Line4"}),
    makeBlock<TypeParam>(24, {"Line5", "Line6"})};
  cache.addBlocks(read);

  EXPECT_EQ(cache.cacheRange().start, 0U);
  EXPECT_EQ(cache.cacheRange().next, 36U);
  EXPECT_EQ(expectContiguous(cache), 6U);
}

TYPED_TEST(LineCacheTypedTests, AddBlocks_Jump_StillReplacesTheCache)
{
  LineCacheT<TypeParam> cache;
  cache.addBlock(makeBlock<TypeParam>(0, {"Line1", "Line2"}));

  const std::vector<std::shared_ptr<FormattedBlockT<TypeParam>>> read{
    makeBlock<TypeParam>(100, {"Line3", "Line4"}),
    makeBlock<TypeParam>(112, {"Line5", "Line6"})};
  cache.addBlocks(read);

  EXPECT_FALSE(cache.find(0).valid());
  EXPECT_EQ(cache.cacheRange().start, 100U);
  EXPECT_EQ(cache.cacheRange().next, 124U);
  EXPECT_EQ(expectContiguous(cache), 4U);
}

TYPED_TEST(LineCacheTypedTests, AddBlocks_EmptyCache_AddsEverything)
{
  LineCacheT<TypeParam> cache;
  const std::vector<std::shared_ptr<FormattedBlockT<TypeParam>>> read{
    makeBlock<TypeParam>(0, {"Line1", "Line2"}),
    makeBlock<TypeParam>(12, {"Line3", "Line4"})};
  cache.addBlocks(read);

  EXPECT_EQ(cache.cacheRange().start, 0U);
  EXPECT_EQ(cache.cacheRange().next, 24U);
  EXPECT_EQ(expectContiguous(cache), 4U);
}

// The display's info log: one line per data arrival saying what the cache did as a whole.
TYPED_TEST(LineCacheTypedTests, ChangeSummary_ReportsWhereBlocksWentAndTheResultingRange)
{
  LineCacheT<TypeParam> cache;
  EXPECT_EQ(cache.takeChangeSummary(), "") << "nothing happened yet";

  cache.addBlock(makeBlock<TypeParam>(24, {"Line5", "Line6"}));   // (24,36), new range
  EXPECT_EQ(cache.takeChangeSummary(),
            "added 1 as a new range (2 lines); now [24, 36) in 1 blocks, 2 lines");

  const std::vector<std::shared_ptr<FormattedBlockT<TypeParam>>> backward{
    makeBlock<TypeParam>(0, {"Line1", "Line2"}),
    makeBlock<TypeParam>(12, {"Line3", "Line4"})};
  cache.addBlocks(backward);
  cache.addBlock(makeBlock<TypeParam>(36, {"Line7"}));            // (36,42), at end
  cache.addBlock(makeBlock<TypeParam>(6, {"Stale"}));             // inside the cache
  EXPECT_EQ(cache.takeChangeSummary(),
            "added 2 at front and 1 at end (5 lines), ignored 1 stale; "
            "now [0, 42) in 4 blocks, 7 lines");

  EXPECT_EQ(cache.takeChangeSummary(), "") << "taking the summary starts the count again";
}

TYPED_TEST(LineCacheTypedTests, ChangeSummary_ReportsEviction)
{
  LineCacheT<TypeParam> cache;
  cache.setMaxBytes(12);  // one block
  cache.openBatch();
  cache.addBlock(makeBlock<TypeParam>(0, {"Line1", "Line2"}));
  cache.closeBatch();
  static_cast<void>(cache.takeChangeSummary());

  cache.openBatch();
  cache.addBlock(makeBlock<TypeParam>(12, {"Line3", "Line4"}));
  cache.closeBatch();
  EXPECT_EQ(cache.takeChangeSummary(),
            "added 1 at end (2 lines), evicted 1 blocks (2 lines); now [12, 24) in 1 blocks, 2 lines");
}

TYPED_TEST(LineCacheTypedTests, Eviction_ForwardScrollEvictsFront)
{
  LineCacheT<TypeParam> cache;
  cache.setMaxBytes(24);  // two blocks

  cache.openBatch();
  cache.addBlock(makeBlock<TypeParam>(0, {"Line1", "Line2"}));
  cache.addBlock(makeBlock<TypeParam>(12, {"Line3", "Line4"}));
  cache.closeBatch();

  cache.openBatch();
  cache.addBlock(makeBlock<TypeParam>(24, {"Line5", "Line6"}));
  cache.closeBatch();

  EXPECT_EQ(cache.getBlockCount(), 2U);
  EXPECT_EQ(cache.getTotalLines(), 4U);
  EXPECT_FALSE(cache.find(0).valid());   // oldest block evicted
  EXPECT_TRUE(cache.find(24).valid());   // newest (batch-protected) survives
}

// ---------------------------------------------------------------------------
// Eviction by byte budget. makeBlock() lines are "LineN" + newline, 6 bytes, so a two-line
// block spans 12 bytes and block i of these covers [12 i, 12 i + 12).
// ---------------------------------------------------------------------------

namespace
{
template <typename CharT>
std::shared_ptr<FormattedBlockT<CharT>> twoLines(int index)
{
  return makeBlock<CharT>(static_cast<uint64_t>(index) * 12, {"Line1", "Line2"});
}
}  // namespace

TYPED_TEST(LineCacheTypedTests, Eviction_NoBudget_NothingEvicted)
{
  LineCacheT<TypeParam> cache;  // setMaxBytes(0), the default
  cache.openBatch();
  for (int i{0}; i < 10; ++i)
  {
    cache.addBlock(twoLines<TypeParam>(i));
  }
  cache.closeBatch();
  EXPECT_EQ(cache.getBlockCount(), 10U);
}

TYPED_TEST(LineCacheTypedTests, Eviction_AtBudget_NothingEvicted)
{
  LineCacheT<TypeParam> cache;
  cache.setMaxBytes(36);  // exactly three blocks
  cache.openBatch();
  cache.addBlock(twoLines<TypeParam>(0));
  cache.addBlock(twoLines<TypeParam>(1));
  cache.addBlock(twoLines<TypeParam>(2));
  cache.closeBatch();
  EXPECT_EQ(cache.getBlockCount(), 3U);
}

TYPED_TEST(LineCacheTypedTests, Eviction_BackwardScrollEvictsBack)
{
  LineCacheT<TypeParam> cache;
  cache.setMaxBytes(36);
  cache.openBatch();
  cache.addBlock(twoLines<TypeParam>(1));
  cache.addBlock(twoLines<TypeParam>(2));
  cache.addBlock(twoLines<TypeParam>(3));
  cache.closeBatch();

  cache.openBatch();
  cache.addBlock(twoLines<TypeParam>(0));
  cache.closeBatch(ByteRange{.start = 0, .next = 12});

  EXPECT_EQ(cache.getBlockCount(), 3U);
  EXPECT_TRUE(cache.find(0).valid());
  EXPECT_FALSE(cache.find(36).valid()) << "the end farthest from the read and the screen goes";
}

// Nothing added since openBatch() is evicted, however far over budget that leaves the cache.
TYPED_TEST(LineCacheTypedTests, Eviction_TheBatchIsKeptWholeOverBudget)
{
  LineCacheT<TypeParam> cache;
  cache.setMaxBytes(12);
  cache.openBatch();
  for (int i{0}; i < 4; ++i)
  {
    cache.addBlock(twoLines<TypeParam>(i));
  }
  cache.closeBatch();
  EXPECT_EQ(cache.getBlockCount(), 4U);
}

// The screen is kept too, and so is everything between it and the read.
TYPED_TEST(LineCacheTypedTests, Eviction_TheScreenAndTheSpanToTheReadAreKept)
{
  LineCacheT<TypeParam> cache;
  cache.setMaxBytes(12);
  cache.openBatch();
  for (int i{1}; i < 6; ++i)
  {
    cache.addBlock(twoLines<TypeParam>(i));
  }
  cache.closeBatch();
  ASSERT_EQ(cache.getBlockCount(), 5U);  // [12, 72), all one batch

  // A read before the cache; the screen is on block 3, [36, 48).
  cache.openBatch();
  cache.addBlock(twoLines<TypeParam>(0));
  cache.closeBatch(ByteRange{.start = 36, .next = 48});

  EXPECT_TRUE(cache.find(0).valid());
  EXPECT_TRUE(cache.find(12).valid()) << "between the read and the screen";
  EXPECT_TRUE(cache.find(24).valid()) << "between the read and the screen";
  EXPECT_TRUE(cache.find(36).valid()) << "on screen";
  EXPECT_FALSE(cache.find(48).valid());
  EXPECT_FALSE(cache.find(60).valid());
}

TYPED_TEST(LineCacheTypedTests, Eviction_ANewRangeIsKept)
{
  LineCacheT<TypeParam> cache;
  cache.setMaxBytes(12);
  cache.openBatch();
  cache.addBlock(twoLines<TypeParam>(0));
  cache.addBlock(twoLines<TypeParam>(1));
  cache.closeBatch();

  cache.openBatch();
  cache.addBlock(twoLines<TypeParam>(10));  // a jump: the cache starts over
  cache.closeBatch();
  EXPECT_EQ(cache.getBlockCount(), 1U);
  EXPECT_TRUE(cache.find(120).valid());
}

TYPED_TEST(LineCacheTypedTests, Eviction_SequentialForwardBatches_KeepTheBudget)
{
  LineCacheT<TypeParam> cache;
  cache.setMaxBytes(36);
  for (int i{0}; i < 5; ++i)
  {
    cache.openBatch();
    cache.addBlock(twoLines<TypeParam>(i));
    cache.closeBatch(ByteRange{.start = static_cast<uint64_t>(i) * 12,
                               .next = static_cast<uint64_t>(i) * 12 + 12});
  }
  EXPECT_EQ(cache.getBlockCount(), 3U);
  EXPECT_EQ(cache.cacheRange().start, 24U);
  EXPECT_EQ(cache.cacheRange().next, 60U);
}

// ---------------------------------------------------------------------------
// Eviction at Release scale. A Release chunk is 4 MB, and PlainTextFormatter splits it into
// blocks of about 14,000 lines. Against the 2,000-line limit both GUIs used to set, the
// limit could never be met, and these are the two ways eviction then removed the block the
// user was looking at. The budget here is one line, so only protection keeps anything.
// ---------------------------------------------------------------------------

namespace
{
constexpr size_t RELEASE_BLOCK_LINES{14000};
constexpr uint64_t LINE_BYTES{10};  // "L" + 8 digits + newline

/// A block of @p count fixed-width lines starting at @p startOffset.
template <typename CharT>
std::shared_ptr<FormattedBlockT<CharT>> bigBlock(uint64_t startOffset, size_t count)
{
  std::vector<std::string> lines{};
  lines.reserve(count);
  for (size_t i{0}; i < count; ++i)
  {
    const std::string text{std::to_string(startOffset / LINE_BYTES + i)};
    lines.push_back("L" + std::string(8 - text.size(), '0') + text);
  }
  return makeBlock<CharT>(startOffset, lines);
}
}  // namespace

// Page Up across a chunk boundary: the screen's top half is in the block just read, its
// bottom half in the block below it. Evicting "everything but the new read" took the bottom
// half, and the view re-read the whole chunk forward: the Release Page Up blink.
TYPED_TEST(LineCacheTypedTests, Eviction_PageUpAcrossABlockBoundary_KeepsTheScreen)
{
  constexpr uint64_t BOUNDARY{RELEASE_BLOCK_LINES * LINE_BYTES};
  LineCacheT<TypeParam> cache;
  cache.setMaxBytes(LINE_BYTES);

  cache.openBatch();
  cache.addBlock(bigBlock<TypeParam>(BOUNDARY, RELEASE_BLOCK_LINES));
  cache.closeBatch();

  // Page Up: the walk back stops at the top of the cache, so the screen starts at BOUNDARY
  // when the read ending there arrives.
  cache.openBatch();
  cache.addBlocks(std::vector{bigBlock<TypeParam>(0, RELEASE_BLOCK_LINES)});
  cache.closeBatch(ByteRange{.start = BOUNDARY, .next = BOUNDARY + 36 * LINE_BYTES});

  const uint64_t screenTop{BOUNDARY - 18 * LINE_BYTES};  // 18 lines above, 18 below
  EXPECT_TRUE(cache.hasLines(screenTop, 36, false)) << "the bottom half of the screen was evicted";
}

// A read that overlaps the cache's front -- a jump backward to a bookmark or Find result
// near the cache -- after forward scrolling. Eviction took its direction from the last
// *adjacent* add, which was forward, so it evicted from the front: the block just read,
// holding the target. The view then read forward from the target and started over.
TYPED_TEST(LineCacheTypedTests, Eviction_ReadOverlappingTheFrontAfterForwardScrolling_KeepsTheRead)
{
  constexpr uint64_t BLOCK_BYTES{RELEASE_BLOCK_LINES * LINE_BYTES};
  LineCacheT<TypeParam> cache;
  cache.setMaxBytes(LINE_BYTES);

  // Scrolling forward through two blocks.
  cache.openBatch();
  cache.addBlock(bigBlock<TypeParam>(BLOCK_BYTES, RELEASE_BLOCK_LINES));
  cache.addBlock(bigBlock<TypeParam>(2 * BLOCK_BYTES, RELEASE_BLOCK_LINES));
  cache.closeBatch();

  // The jump's read starts before the cache and runs a little into it.
  cache.openBatch();
  cache.addBlocks(std::vector{bigBlock<TypeParam>(0, RELEASE_BLOCK_LINES + 5)});
  cache.closeBatch();  // the jump is deferred until its data is here: no screen to keep

  const uint64_t target{BLOCK_BYTES / 2};
  EXPECT_TRUE(cache.hasLines(target, 36, false)) << "the read just made was evicted";
}

// ── Error lines: the count, next/previous, and a cached top ─────────────────────────────

namespace
{
// A failed read: one error line standing for exactly [start, next).
template <typename CharT>
std::shared_ptr<FormattedBlockT<CharT>> makeErrorBlock(uint64_t start, uint64_t next)
{
  return FormattedBlockT<CharT>::errorBlock(widen<CharT>("Read error"), ByteRange{.start = start,
                                                                                  .next = next});
}

// What the count must be: one per block holding an error line, by brute force.
template <typename CharT>
size_t countErrorLines(const LineCacheT<CharT>& cache)
{
  size_t count{0};
  for (auto iter{cache.begin()}; iter.valid(); ++iter)
  {
    if ((*iter).information.isErrorMessage)
    {
      ++count;
    }
  }
  return count;
}
}

TYPED_TEST(LineCacheTypedTests, ErrorCount_StaysExactThroughEveryCase)
{
  LineCacheT<TypeParam> cache;
  const auto check{[&cache](size_t expected)
                   {
                     EXPECT_EQ(cache.getErrorLineCount(), countErrorLines(cache));
                     EXPECT_EQ(cache.getErrorLineCount(), expected);
                     EXPECT_EQ(cache.hasErrorLines(), 0 < expected);
                   }};
  check(0);

  cache.addBlock(makeErrorBlock<TypeParam>(0, 100));                        // case 1: empty
  check(1);
  cache.addBlock(makeBlock<TypeParam>(100, {"aaaa", "bbbb"}));              // adjacent at end (100,110)
  check(1);
  cache.addBlock(makeErrorBlock<TypeParam>(110, 200));                      // adjacent at end
  check(2);
  cache.addBlock(makeErrorBlock<TypeParam>(110, 200));                      // inside: stale
  check(2);

  // Overlap at end: a block starting at the last error line and running past it replaces it.
  cache.addBlock(makeBlock<TypeParam>(110, {std::string(99, 'c')}));       // (110,210)
  check(1);

  // Overlap at front: a block reaching into the first error line removes it.
  {
    LineCacheT<TypeParam> front;
    front.addBlock(makeErrorBlock<TypeParam>(200, 300));
    front.addBlock(makeBlock<TypeParam>(300, {"ffff"}));
    EXPECT_EQ(front.getErrorLineCount(), 1U);
    front.addBlock(makeBlock<TypeParam>(195, {"gggggggggggggggggggggggg"}));  // (195,220) overlaps 200
    EXPECT_EQ(front.getErrorLineCount(), countErrorLines(front));
    EXPECT_EQ(front.getErrorLineCount(), 0U);
  }

  // Non-adjacent: a jump starts the count over.
  cache.addBlock(makeErrorBlock<TypeParam>(5000, 6000));
  check(1);
  cache.addBlock(makeBlock<TypeParam>(6000, {"hhhh"}));
  check(1);

  cache.clear();
  check(0);
}

TYPED_TEST(LineCacheTypedTests, ErrorCount_EvictionTakesErrorsWithTheirBlocks)
{
  LineCacheT<TypeParam> cache;
  cache.setMaxBytes(300);
  cache.addBlock(makeErrorBlock<TypeParam>(0, 100));
  cache.addBlock(makeErrorBlock<TypeParam>(100, 200));
  cache.addBlock(makeBlock<TypeParam>(200, {"aaaa"}));     // (200,205)
  EXPECT_EQ(cache.getErrorLineCount(), 2U);

  cache.openBatch();
  cache.addBlock(makeErrorBlock<TypeParam>(205, 400));     // span 400 > 300: the front goes
  cache.closeBatch(ByteRange{.start = 205, .next = 400});

  EXPECT_EQ(cache.getErrorLineCount(), countErrorLines(cache));
  EXPECT_LT(cache.getErrorLineCount(), 3U);
  EXPECT_EQ(cache.cacheRange().next, 400U);
}

TYPED_TEST(LineCacheTypedTests, NextErrorLine_WalksAndWraps)
{
  LineCacheT<TypeParam> cache;
  EXPECT_FALSE(cache.nextErrorLine(0, true).has_value());

  cache.addBlock(makeBlock<TypeParam>(0, {"aaaa", "bbbb"}));    // (0,10)
  cache.addBlock(makeErrorBlock<TypeParam>(10, 50));
  cache.addBlock(makeBlock<TypeParam>(50, {"cccc"}));           // (50,55)
  cache.addBlock(makeErrorBlock<TypeParam>(55, 90));
  cache.addBlock(makeBlock<TypeParam>(90, {"dddd"}));           // (90,95)

  // Forward from a text line, from an error line itself, and past the last one.
  auto stop{cache.nextErrorLine(0, true)};
  ASSERT_TRUE(stop.has_value());
  EXPECT_EQ(stop->offset, 10U);
  EXPECT_FALSE(stop->wrapped);

  stop = cache.nextErrorLine(10, true);
  ASSERT_TRUE(stop.has_value());
  EXPECT_EQ(stop->offset, 55U);
  EXPECT_FALSE(stop->wrapped);

  stop = cache.nextErrorLine(55, true);
  ASSERT_TRUE(stop.has_value());
  EXPECT_EQ(stop->offset, 10U);
  EXPECT_TRUE(stop->wrapped);

  // Backward.
  stop = cache.nextErrorLine(90, false);
  ASSERT_TRUE(stop.has_value());
  EXPECT_EQ(stop->offset, 55U);
  EXPECT_FALSE(stop->wrapped);

  stop = cache.nextErrorLine(55, false);
  ASSERT_TRUE(stop.has_value());
  EXPECT_EQ(stop->offset, 10U);
  EXPECT_FALSE(stop->wrapped);

  stop = cache.nextErrorLine(10, false);
  ASSERT_TRUE(stop.has_value());
  EXPECT_EQ(stop->offset, 55U);
  EXPECT_TRUE(stop->wrapped);
}

TYPED_TEST(LineCacheTypedTests, NextErrorLine_OneErrorWrapsToItself)
{
  LineCacheT<TypeParam> cache;
  cache.addBlock(makeBlock<TypeParam>(0, {"aaaa"}));
  cache.addBlock(makeErrorBlock<TypeParam>(5, 50));

  auto stop{cache.nextErrorLine(5, true)};
  ASSERT_TRUE(stop.has_value());
  EXPECT_EQ(stop->offset, 5U);
  EXPECT_TRUE(stop->wrapped);

  stop = cache.nextErrorLine(0, false);
  ASSERT_TRUE(stop.has_value());
  EXPECT_EQ(stop->offset, 5U);
  EXPECT_TRUE(stop->wrapped);
}

TYPED_TEST(LineCacheTypedTests, NextErrorLine_NoneCached)
{
  LineCacheT<TypeParam> cache;
  cache.addBlock(makeBlock<TypeParam>(0, {"aaaa", "bbbb"}));
  EXPECT_FALSE(cache.nextErrorLine(0, true).has_value());
  EXPECT_FALSE(cache.nextErrorLine(5, false).has_value());
}

TYPED_TEST(LineCacheTypedTests, CachedTopFor_AlwaysAFullyCachedScreen)
{
  // Ten lines (0,50), not the end of the file.
  std::vector<std::string> lines{};
  for (int index{0}; index < 10; ++index)
  {
    lines.emplace_back("line");
  }
  LineCacheT<TypeParam> cache;
  cache.addBlock(makeBlock<TypeParam>(0, lines));

  // The screen below the target is cached: the target itself.
  EXPECT_EQ(cachedTopFor(cache, 10, 4), 10U);
  EXPECT_TRUE(cache.hasLines(10, 4, false));

  // Near the end: walked back so the last cached line is at the bottom.
  for (uint64_t target{0}; target < 50; target += 5)
  {
    const uint64_t top{cachedTopFor(cache, target, 4)};
    EXPECT_LE(top, target);
    EXPECT_TRUE(cache.hasLines(top, 4, false)) << "target " << target << " top " << top;
  }
  EXPECT_EQ(cachedTopFor(cache, 45, 4), 30U);

  // A cache shorter than a screen: its start.
  EXPECT_EQ(cachedTopFor(cache, 45, 20), 0U);
}
