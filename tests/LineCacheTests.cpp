#include <gtest/gtest.h>
#include "../guiwin32/rendering/LineCache.h"
#include "../guiwin32/rendering/FormattedDataWide.h"

using namespace fview;

// Helper function to create a FormattedBlockWide for testing
FormattedBlockWidePtr createTestBlock(uint64_t startOffset, const std::vector<std::wstring>& lines)
{
  auto block = std::make_shared<FormattedBlockWide>();

  uint64_t currentOffset = startOffset;
  for (const auto& lineText : lines)
  {
    LineDescriptorWide desc{};
    desc.fileOffset = currentOffset;
    desc.fileBytes = lineText.length() + 1; // +1 for newline
    desc.bufferOffset = block->textBuffer.size();
    desc.lineLength = lineText.length();
    desc.isIncomplete = false;
    desc.isEndOfFile = false;

    block->textBuffer.append(lineText);
    block->textBuffer.push_back(L'\0');
    block->lines.push_back(desc);

    currentOffset += desc.fileBytes;
  }

  // Mark last line as potentially EOF
  if (!block->lines.empty())
  {
    block->lines.back().isEndOfFile = true;
  }

  return block;
}

// ============================================================================
// LineCache Basic Operations Tests
// ============================================================================

TEST(LineCacheTests, EmptyCache_FindReturnsEnd)
{
  LineCache cache;

  auto iter = cache.find(0);
  auto end = cache.end();

  EXPECT_EQ(iter, end);
  EXPECT_FALSE(iter.valid());
}

TEST(LineCacheTests, AddSingleBlock_FindReturnsCorrectLine)
{
  LineCache cache;

  auto block = createTestBlock(0, {L"Line1", L"Line2", L"Line3"});
  cache.addBlock(block);

  // Find first line
  auto iter = cache.find(0);
  ASSERT_TRUE(iter.valid());

  auto line = *iter;
  EXPECT_EQ(line.text, L"Line1");
  EXPECT_EQ(line.information.fileOffset, 0);
}

TEST(LineCacheTests, AddSingleBlock_BeginReturnsFirstLine)
{
  LineCache cache;

  auto block = createTestBlock(0, {L"Line1", L"Line2", L"Line3"});
  cache.addBlock(block);

  auto iter = cache.begin();
  ASSERT_TRUE(iter.valid());

  auto line = *iter;
  EXPECT_EQ(line.text, L"Line1");
}

TEST(LineCacheTests, Clear_RemovesAllBlocks)
{
  LineCache cache;

  auto block1 = createTestBlock(0, {L"Line1", L"Line2"});
  auto block2 = createTestBlock(20, {L"Line3", L"Line4"});

  cache.addBlock(block1);
  cache.addBlock(block2);

  cache.clear();

  auto iter = cache.find(0);
  EXPECT_FALSE(iter.valid());
}

// ============================================================================
// LineCache Iterator Tests
// ============================================================================

TEST(LineCacheIteratorTests, Increment_SingleBlock_IteratesThroughAllLines)
{
  LineCache cache;

  auto block = createTestBlock(0, {L"Line1", L"Line2", L"Line3"});
  cache.addBlock(block);

  auto iter = cache.begin();

  // First line
  ASSERT_TRUE(iter.valid());
  EXPECT_EQ((*iter).text, L"Line1");

  // Second line
  ++iter;
  ASSERT_TRUE(iter.valid());
  EXPECT_EQ((*iter).text, L"Line2");

  // Third line
  ++iter;
  ASSERT_TRUE(iter.valid());
  EXPECT_EQ((*iter).text, L"Line3");

  // Past end
  ++iter;
  EXPECT_FALSE(iter.valid());
}

TEST(LineCacheIteratorTests, Decrement_SingleBlock_IteratesBackward)
{
  LineCache cache;

  auto block = createTestBlock(0, {L"Line1", L"Line2", L"Line3"});
  cache.addBlock(block);

  // Start at end() and go backward
  auto iter = cache.end();
  --iter;

  // Should be at last line
  ASSERT_TRUE(iter.valid());
  EXPECT_EQ((*iter).text, L"Line3");

  --iter;
  ASSERT_TRUE(iter.valid());
  EXPECT_EQ((*iter).text, L"Line2");

  --iter;
  ASSERT_TRUE(iter.valid());
  EXPECT_EQ((*iter).text, L"Line1");

  // Decrement past begin should invalidate
  --iter;
  EXPECT_FALSE(iter.valid());
}

TEST(LineCacheIteratorTests, Increment_MultipleBlocks_CrossesBlockBoundary)
{
  LineCache cache;

  auto block1 = createTestBlock(0, {L"Line1", L"Line2"});   // Offsets 0-11
  auto block2 = createTestBlock(12, {L"Line3", L"Line4"});  // Offsets 12-23

  cache.addBlock(block1);
  cache.addBlock(block2);

  auto iter = cache.begin();

  EXPECT_EQ((*iter).text, L"Line1");
  ++iter;
  EXPECT_EQ((*iter).text, L"Line2");
  ++iter;
  EXPECT_EQ((*iter).text, L"Line3");  // Crossed to second block
  ++iter;
  EXPECT_EQ((*iter).text, L"Line4");
}

TEST(LineCacheIteratorTests, Decrement_MultipleBlocks_CrossesBlockBoundary)
{
  LineCache cache;

  auto block1 = createTestBlock(0, {L"Line1", L"Line2"});
  auto block2 = createTestBlock(12, {L"Line3", L"Line4"});

  cache.addBlock(block1);
  cache.addBlock(block2);

  auto iter = cache.end();
  --iter;

  EXPECT_EQ((*iter).text, L"Line4");
  --iter;
  EXPECT_EQ((*iter).text, L"Line3");
  --iter;
  EXPECT_EQ((*iter).text, L"Line2");  // Crossed to first block
  --iter;
  EXPECT_EQ((*iter).text, L"Line1");
}

TEST(LineCacheIteratorTests, PostIncrement_ReturnsOldValue)
{
  LineCache cache;

  auto block = createTestBlock(0, {L"Line1", L"Line2"});
  cache.addBlock(block);

  auto iter = cache.begin();
  auto old = iter++;

  EXPECT_EQ((*old).text, L"Line1");  // Old value
  EXPECT_EQ((*iter).text, L"Line2");   // New value
}

TEST(LineCacheIteratorTests, PostDecrement_ReturnsOldValue)
{
  LineCache cache;

  auto block = createTestBlock(0, {L"Line1", L"Line2"});
  cache.addBlock(block);

  auto iter = cache.find(7);  // Second line
  EXPECT_EQ((*iter).text, L"Line2");  // Last line

  auto old = iter--;

  EXPECT_EQ((*old).text, L"Line2");  // Old value
  EXPECT_EQ((*iter).text, L"Line1");   // New value
}

// ============================================================================
// LineCache Consecutive Block Tests
// ============================================================================

TEST(LineCacheConsecutiveTests, AdjacentBlocks_AtEnd_AppendCorrectly)
{
  LineCache cache;

  auto block1 = createTestBlock(0, {L"Line1", L"Line2"});   // Ends at offset 12
  auto block2 = createTestBlock(12, {L"Line3", L"Line4"});  // Starts at offset 12

  cache.addBlock(block1);
  cache.addBlock(block2);

  // Verify all lines are accessible
  auto iter = cache.begin();
  EXPECT_EQ((*iter).text, L"Line1");
  ++iter;
  EXPECT_EQ((*iter).text, L"Line2");
  ++iter;
  EXPECT_EQ((*iter).text, L"Line3");
  ++iter;
  EXPECT_EQ((*iter).text, L"Line4");
}

TEST(LineCacheConsecutiveTests, AdjacentBlocks_AtFront_PrependCorrectly)
{
  LineCache cache;

  auto block2 = createTestBlock(12, {L"Line3", L"Line4"});
  auto block1 = createTestBlock(0, {L"Line1", L"Line2"});

  cache.addBlock(block2);
  cache.addBlock(block1);  // Add at front

  // Verify all lines in correct order
  auto iter = cache.begin();
  EXPECT_EQ((*iter).text, L"Line1");
  ++iter;
  EXPECT_EQ((*iter).text, L"Line2");
  ++iter;
  EXPECT_EQ((*iter).text, L"Line3");
  ++iter;
  EXPECT_EQ((*iter).text, L"Line4");
}

TEST(LineCacheConsecutiveTests, NonAdjacentBlock_ClearsCacheAndAddsNew)
{
  LineCache cache;

  auto block1 = createTestBlock(0, {L"Line1", L"Line2"});
  auto block2 = createTestBlock(100, {L"Line3", L"Line4"});  // Non-adjacent (gap)

  cache.addBlock(block1);
  cache.addBlock(block2);

  // Old block should be cleared
  auto iter = cache.find(0);
  EXPECT_FALSE(iter.valid());  // Block1 cleared

  // New block should be present
  auto it2 = cache.find(100);
  ASSERT_TRUE(it2.valid());
  EXPECT_EQ((*it2).text, L"Line3");
}

TEST(LineCacheConsecutiveTests, OverlapAtEnd_TrimsAndStitches)
{
  LineCache cache;

  // Create block with incomplete last line
  auto block1 = std::make_shared<FormattedBlockWide>();
  LineDescriptorWide desc1{};
  desc1.fileOffset = 0;
  desc1.fileBytes = 7;
  desc1.bufferOffset = 0;
  desc1.lineLength = 6;
  desc1.isIncomplete = true;  // Line cut at chunk boundary
  block1->textBuffer = L"Line1\0";
  block1->lines.push_back(desc1);

  cache.addBlock(block1);

  // Add overlapping block that completes the line
  auto block2 = createTestBlock(5, {L"1Complete", L"Line2"});
  cache.addBlock(block2);

  // First incomplete line should be removed, new complete line should be present
  auto iter = cache.find(5);
  ASSERT_TRUE(iter.valid());
  EXPECT_EQ((*iter).text, L"1Complete");
}

// ============================================================================
// LineCache::find() Tests
// ============================================================================

TEST(LineCacheFindTests, FindExactOffset_ReturnsCorrectLine)
{
  LineCache cache;

  auto block = createTestBlock(0, {L"Line1", L"Line2", L"Line3"});
  cache.addBlock(block);

  auto iter = cache.find(6);  // Second line starts at offset 6
  ASSERT_TRUE(iter.valid());
  EXPECT_EQ((*iter).text, L"Line2");
  EXPECT_EQ((*iter).information.fileOffset, 6);
}

TEST(LineCacheFindTests, FindOffsetWithinLine_ReturnsContainingLine)
{
  LineCache cache;

  auto block = createTestBlock(0, {L"Line1", L"Line2", L"Line3"});
  cache.addBlock(block);

  auto iter = cache.find(2);  // Within first line
  ASSERT_TRUE(iter.valid());
  EXPECT_EQ((*iter).text, L"Line1");
}

TEST(LineCacheFindTests, FindOffsetNotInCache_ReturnsEnd)
{
  LineCache cache;

  auto block = createTestBlock(0, {L"Line1", L"Line2"});
  cache.addBlock(block);

  auto iter = cache.find(1000);  // Beyond cached data
  EXPECT_FALSE(iter.valid());
}

TEST(LineCacheFindTests, FindOffsetBeforeCache_ReturnsEnd)
{
  LineCache cache;

  auto block = createTestBlock(100, {L"Line1", L"Line2"});
  cache.addBlock(block);

  auto iter = cache.find(50);  // Before cached data
  EXPECT_FALSE(iter.valid());
}

// ============================================================================
// ByteRange Tests
// ============================================================================

TEST(ByteRangeTests, GetRange_EmptyBlock_ReturnsZeros)
{
  auto block = std::make_shared<FormattedBlockWide>();

  auto range = block->range();
  EXPECT_EQ(range.start, 0);
  EXPECT_EQ(range.next, 0);
  EXPECT_TRUE(range.empty());
  EXPECT_TRUE(range.valid());
}

TEST(ByteRangeTests, GetRange_WithLines_ReturnsCorrectRange)
{
  auto block = createTestBlock(100, {L"Line1", L"Line2", L"Line3"});

  auto range = block->range();
  EXPECT_EQ(range.start, 100);
  EXPECT_EQ(range.next, 100 + 6 + 6 + 6);  // 3 lines, each 5 chars + newline
  EXPECT_FALSE(range.empty());
  EXPECT_TRUE(range.valid());
}

TEST(ByteRangeTests, IsValid_ValidRange_ReturnsTrue)
{
  ByteRange range{100, 200};
  EXPECT_FALSE(range.empty());
  EXPECT_TRUE(range.valid());
}

TEST(ByteRangeTests, IsValid_InvalidRange_ReturnsTrue)
{
  ByteRange range{200, 100};  // End before start
  EXPECT_FALSE(range.empty());
  EXPECT_FALSE(range.valid());

  ByteRange range2{100, 100};  // Equal
  EXPECT_TRUE(range2.empty());
  EXPECT_TRUE(range2.valid());
}

// ============================================================================
// Edge Case Tests
// ============================================================================

TEST(LineCacheEdgeCaseTests, BlockInsideCache_IsIgnored)
{
  LineCache cache;

  // Create a large block covering range (0, 100)
  // Using 10 lines of ~10 bytes each
  auto largeBlock = createTestBlock(0, {
    L"Line0001", L"Line0002", L"Line0003", L"Line0004", L"Line0005",
    L"Line0006", L"Line0007", L"Line0008", L"Line0009", L"Line0010"
  });
  cache.addBlock(largeBlock);

  auto cacheRangeBefore = cache.cacheRange();

  // Create a smaller block entirely inside the cache range
  // This simulates a stale request arriving after cache was already populated
  auto smallBlock = createTestBlock(20, {L"Stale1", L"Stale2"});
  auto smallRange = smallBlock->range();

  // Verify the small block is inside the cache
  EXPECT_LE(cacheRangeBefore.start, smallRange.start);
  EXPECT_LE(smallRange.next, cacheRangeBefore.next);

  // Add the small block - it should be ignored
  cache.addBlock(smallBlock);

  // Cache should be unchanged
  auto cacheRangeAfter = cache.cacheRange();
  EXPECT_EQ(cacheRangeBefore.start, cacheRangeAfter.start);
  EXPECT_EQ(cacheRangeBefore.next, cacheRangeAfter.next);

  // Original content should still be there
  auto iter = cache.find(0);
  EXPECT_TRUE(iter.valid());
  EXPECT_EQ((*iter).text, L"Line0001");
}

TEST(LineCacheEdgeCaseTests, BlockInsideCache_ExactMatch_IsIgnored)
{
  LineCache cache;

  // Create a block
  auto block1 = createTestBlock(0, {L"Line1", L"Line2", L"Line3"});
  cache.addBlock(block1);

  auto cacheRangeBefore = cache.cacheRange();

  // Create identical block (same range)
  auto block2 = createTestBlock(0, {L"Line1", L"Line2", L"Line3"});
  auto block2Range = block2->range();

  // Ranges should be exactly equal
  EXPECT_EQ(cacheRangeBefore.start, block2Range.start);
  EXPECT_EQ(cacheRangeBefore.next, block2Range.next);

  // Add the duplicate block - it should be ignored
  cache.addBlock(block2);

  // Cache should be unchanged
  auto cacheRangeAfter = cache.cacheRange();
  EXPECT_EQ(cacheRangeBefore.start, cacheRangeAfter.start);
  EXPECT_EQ(cacheRangeBefore.next, cacheRangeAfter.next);
}

TEST(LineCacheEdgeCaseTests, BlockInsideCache_TouchingStart_IsIgnored)
{
  LineCache cache;

  // Create cache with range (0, 50)
  auto largeBlock = createTestBlock(0, {
    L"Line0001", L"Line0002", L"Line0003", L"Line0004", L"Line0005"
  });
  cache.addBlock(largeBlock);

  auto cacheRangeBefore = cache.cacheRange();

  // Create block starting at 0 but ending before cache end
  auto smallBlock = createTestBlock(0, {L"A", L"B"});
  auto smallRange = smallBlock->range();

  // Block starts at cache start, ends inside
  EXPECT_EQ(cacheRangeBefore.start, smallRange.start);
  EXPECT_LT(smallRange.next, cacheRangeBefore.next);

  // Add the block - it should be ignored (inside cache)
  cache.addBlock(smallBlock);

  // Cache should be unchanged
  auto cacheRangeAfter = cache.cacheRange();
  EXPECT_EQ(cacheRangeBefore.start, cacheRangeAfter.start);
  EXPECT_EQ(cacheRangeBefore.next, cacheRangeAfter.next);
}

TEST(LineCacheEdgeCaseTests, BlockInsideCache_TouchingEnd_IsIgnored)
{
  LineCache cache;

  // Create cache with range (0, 30) - 5 lines of 6 bytes each
  auto largeBlock = createTestBlock(0, {L"Line1", L"Line2", L"Line3", L"Line4", L"Line5"});
  cache.addBlock(largeBlock);

  auto cacheRangeBefore = cache.cacheRange();
  // Each line is 5 chars + 1 newline = 6 bytes, total = 30

  // Create block starting inside cache but ending at cache end
  // Start at offset 18 (after Line3), includes Line4 and Line5
  auto smallBlock = createTestBlock(18, {L"Line4", L"Line5"});
  auto smallRange = smallBlock->range();

  // Block starts inside cache, ends at cache end
  EXPECT_GT(smallRange.start, cacheRangeBefore.start);
  EXPECT_EQ(smallRange.next, cacheRangeBefore.next);

  // Add the block - it should be ignored (inside cache)
  cache.addBlock(smallBlock);

  // Cache should be unchanged
  auto cacheRangeAfter = cache.cacheRange();
  EXPECT_EQ(cacheRangeBefore.start, cacheRangeAfter.start);
  EXPECT_EQ(cacheRangeBefore.next, cacheRangeAfter.next);
}

TEST(LineCacheEdgeCaseTests, BlockExtendsBeforeCache_NotIgnored)
{
  LineCache cache;

  // Create cache starting at offset 20
  auto block1 = createTestBlock(20, {L"Line1", L"Line2", L"Line3"});
  cache.addBlock(block1);

  auto cacheRangeBefore = cache.cacheRange();
  EXPECT_EQ(cacheRangeBefore.start, 20u);

  // Create block that starts before cache (extends front)
  // This should NOT be ignored - it's overlapsAtFront
  auto block2 = createTestBlock(10, {L"NewA", L"NewB", L"NewC"});
  auto block2Range = block2->range();

  // Block starts before cache
  EXPECT_LT(block2Range.start, cacheRangeBefore.start);

  // Add the block - it should extend the cache
  cache.addBlock(block2);

  // Cache should be extended
  auto cacheRangeAfter = cache.cacheRange();
  EXPECT_LT(cacheRangeAfter.start, cacheRangeBefore.start);
}

TEST(LineCacheEdgeCaseTests, BlockExtendsBeyondCache_NotIgnored)
{
  LineCache cache;

  // Create cache with range (0, 18) - 3 lines of 6 bytes each
  auto block1 = createTestBlock(0, {L"Line1", L"Line2", L"Line3"});
  cache.addBlock(block1);

  auto cacheRangeBefore = cache.cacheRange();

  // Create block that ends beyond cache (overlapsAtEnd)
  // Starts at 12 (Line3), extends beyond
  auto block2 = createTestBlock(12, {L"Line3", L"Line4", L"Line5"});
  auto block2Range = block2->range();

  // Block ends beyond cache
  EXPECT_GT(block2Range.next, cacheRangeBefore.next);

  // Add the block - it should extend the cache
  cache.addBlock(block2);

  // Cache should be extended
  auto cacheRangeAfter = cache.cacheRange();
  EXPECT_GT(cacheRangeAfter.next, cacheRangeBefore.next);
}

TEST(LineCacheEdgeCaseTests, AddEmptyBlock_DoesNothing)
{
  LineCache cache;

  auto block = std::make_shared<FormattedBlockWide>();  // Empty
  cache.addBlock(block);

  auto iter = cache.begin();
  EXPECT_FALSE(iter.valid());
}

TEST(LineCacheEdgeCaseTests, AddNullBlock_DoesNothing)
{
  LineCache cache;

  cache.addBlock(nullptr);

  auto iter = cache.begin();
  EXPECT_FALSE(iter.valid());
}

TEST(LineCacheEdgeCaseTests, IteratorComparison_SamePosition_Equal)
{
  LineCache cache;

  auto block = createTestBlock(0, {L"Line1", L"Line2"});
  cache.addBlock(block);

  auto it1 = cache.find(0);
  auto it2 = cache.find(0);

  EXPECT_EQ(it1, it2);
}

TEST(LineCacheEdgeCaseTests, IteratorComparison_DifferentPosition_NotEqual)
{
  LineCache cache;

  auto block = createTestBlock(0, {L"Line1", L"Line2"});
  cache.addBlock(block);

  auto it1 = cache.find(0);
  auto it2 = cache.find(7);

  EXPECT_NE(it1, it2);
}

TEST(LineCacheEdgeCaseTests, DecrementFromBegin_Invalidates)
{
  LineCache cache;

  auto block = createTestBlock(0, {L"Line1"});
  cache.addBlock(block);

  auto iter = cache.begin();
  ASSERT_TRUE(iter.valid());

  --iter;
  EXPECT_FALSE(iter.valid());
}

TEST(LineCacheEdgeCaseTests, IncrementPastEnd_StaysAtEnd)
{
  LineCache cache;

  auto block = createTestBlock(0, {L"Line1"});
  cache.addBlock(block);

  auto iter = cache.begin();
  ++iter;  // Now at end
  EXPECT_FALSE(iter.valid());

  ++iter;  // Increment end
  EXPECT_FALSE(iter.valid());
}

// ============================================================================
// hasLines() Tests - Forward Direction
// ============================================================================

TEST(LineCacheHasLinesTests, EmptyCache_ReturnsFalse)
{
  LineCache cache;

  EXPECT_FALSE(cache.hasLines(0, 5, false));
  EXPECT_FALSE(cache.hasLines(0, 5, true));
}

TEST(LineCacheHasLinesTests, Forward_PositionInCache_EnoughLines_ReturnsTrue)
{
  LineCache cache;

  auto block = createTestBlock(0, {L"Line1", L"Line2", L"Line3", L"Line4", L"Line5"});
  cache.addBlock(block);

  // Position at start, need 3 lines
  EXPECT_TRUE(cache.hasLines(0, 3, false));
}

TEST(LineCacheHasLinesTests, Forward_PositionInCache_NotEnoughLines_ReturnsFalse)
{
  LineCache cache;

  auto block = createTestBlock(0, {L"Line1", L"Line2"});
  // Mark last line as NOT EOF
  block->lines.back().isEndOfFile = false;
  cache.addBlock(block);

  // Position at start, need 5 lines but only have 2
  EXPECT_FALSE(cache.hasLines(0, 5, false));
}

TEST(LineCacheHasLinesTests, Forward_PositionAtEOF_ReturnsTrue)
{
  LineCache cache;

  auto block = createTestBlock(0, {L"Line1", L"Line2", L"Line3"});
  cache.addBlock(block);  // Last line marked as EOF

  // Position in cache and we have EOF - should return true
  EXPECT_TRUE(cache.hasLines(0, 100, false));
}

TEST(LineCacheHasLinesTests, Forward_PositionNotInCache_ReturnsFalse)
{
  LineCache cache;

  auto block = createTestBlock(100, {L"Line1", L"Line2"});
  cache.addBlock(block);

  // Position before cache
  EXPECT_FALSE(cache.hasLines(50, 3, false));
}

TEST(LineCacheHasLinesTests, Forward_PositionMiddleOfCache_CountsCorrectly)
{
  LineCache cache;

  auto block = createTestBlock(0, {L"Line1", L"Line2", L"Line3", L"Line4"});
  block->lines.back().isEndOfFile = false;
  cache.addBlock(block);

  // Position at line 2, need 2 lines (should have Line2, Line3, Line4 = 3 lines remaining)
  EXPECT_TRUE(cache.hasLines(6, 2, false));  // offset 6 is second line

  // Position at line 4 (last), need 2 lines
  EXPECT_FALSE(cache.hasLines(18, 2, false));  // Only 1 line remaining
}

// ============================================================================
// hasLines() Tests - Backward Direction
// ============================================================================

TEST(LineCacheHasLinesTests, Backward_PositionAtStartOfFile_ReturnsTrue)
{
  LineCache cache;

  auto block = createTestBlock(0, {L"Line1", L"Line2", L"Line3"});
  cache.addBlock(block);

  // Position at Line3 (offset 12) and cache starts at 0 - should succeed
  // Line offsets: Line1(0-6), Line2(6-12), Line3(12-18)
  EXPECT_TRUE(cache.hasLines(12, 100, true));  // At last line offset
}

TEST(LineCacheHasLinesTests, Backward_PositionInCache_EnoughLines_ReturnsTrue)
{
  LineCache cache;

  auto block = createTestBlock(0, {L"Line1", L"Line2", L"Line3", L"Line4", L"Line5"});
  cache.addBlock(block);

  // Position at line 5, need 3 lines backward (Line5, Line4, Line3)
  EXPECT_TRUE(cache.hasLines(24, 3, true));  // Offset 24 is at/after line 5
}

TEST(LineCacheHasLinesTests, Backward_PositionInCache_NotEnoughLines_ReturnsFalse)
{
  LineCache cache;

  // Create block NOT starting at 0
  auto block = createTestBlock(100, {L"Line1", L"Line2"});
  cache.addBlock(block);

  // Position in cache, need 5 lines backward but only have 2
  EXPECT_FALSE(cache.hasLines(110, 5, true));
}

TEST(LineCacheHasLinesTests, Backward_PositionNotInCache_ReturnsFalse)
{
  LineCache cache;

  auto block = createTestBlock(0, {L"Line1", L"Line2"});
  cache.addBlock(block);

  // Position after cache
  EXPECT_FALSE(cache.hasLines(1000, 3, true));
}

TEST(LineCacheHasLinesTests, Backward_MultipleBlocks_CountsAcrossBlocks)
{
  LineCache cache;

  // block1: Line1(0-6), Line2(6-12) = 2 lines
  // block2: Line3(12-18), Line4(18-24) = 2 lines
  auto block1 = createTestBlock(0, {L"Line1", L"Line2"});
  auto block2 = createTestBlock(12, {L"Line3", L"Line4"});

  cache.addBlock(block1);
  cache.addBlock(block2);

  // Position at Line4 (offset 18), need 4 lines backward (crosses both blocks)
  EXPECT_TRUE(cache.hasLines(18, 4, true));

  // Need 5 lines backward - only have 4
  cache.clear();
  // block3: A(10-12), B(12-14) = 2 lines
  // block4: C(14-16), D(16-18) = 2 lines
  auto block3 = createTestBlock(10, {L"A", L"B"});
  auto block4 = createTestBlock(14, {L"C", L"D"});
  cache.addBlock(block3);
  cache.addBlock(block4);

  // Position at D (offset 16), need 5 lines backward but only have 4
  EXPECT_FALSE(cache.hasLines(16, 5, true));
}

// Test backward from nextOffset (just after last line) - valid scrolling scenario
TEST(LineCacheHasLinesTests, Backward_PositionAtNextOffset_ShouldSucceed)
{
  LineCache cache;

  // Block with 3 lines: Line1(0-6), Line2(6-12), Line3(12-18)
  // nextOffset of last line is 18
  auto block = createTestBlock(0, {L"Line1", L"Line2", L"Line3"});
  cache.addBlock(block);

  // Position at nextOffset (18) - just after last line
  // This is a valid position for backward scrolling (e.g., scroll up from end of cache)
  // Cache starts at 0, so we have all lines backward
  EXPECT_TRUE(cache.hasLines(18, 3, true));  // Should find all 3 lines backward
  EXPECT_TRUE(cache.hasLines(18, 2, true));  // Should find 2 lines backward
  EXPECT_TRUE(cache.hasLines(18, 1, true));  // Should find 1 line backward
}

// Test backward from nextOffset when cache doesn't start at file beginning
TEST(LineCacheHasLinesTests, Backward_PositionAtNextOffset_NotAtFileStart_CountsCorrectly)
{
  LineCache cache;

  // Block starting at offset 100: Line1(100-106), Line2(106-112), Line3(112-118)
  // nextOffset of last line is 118
  auto block = createTestBlock(100, {L"Line1", L"Line2", L"Line3"});
  cache.addBlock(block);

  // Position at nextOffset (118) - just after last line
  // Cache does NOT start at 0, so we only have 3 lines backward
  EXPECT_TRUE(cache.hasLines(118, 3, true));   // Exactly 3 lines available
  EXPECT_FALSE(cache.hasLines(118, 4, true));  // Need 4 but only have 3
}

// Eviction is tested for both character types in LineCacheTypedTests.cpp.
