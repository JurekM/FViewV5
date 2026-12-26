// SelectionTextTests.cpp
// Portable tests for fview::getSelectionText and SelectionStateT
// (common/SelectionState.h). Uses the Windows GUI's UTF-16 shims, which are windows.h-free.

#include <gtest/gtest.h>
#include "../guiwin32/rendering/SelectionState.h"
#include "../guiwin32/rendering/LineCache.h"

using namespace fview;

// ============================================================================
// Helper — reuses the same pattern as LineCacheTests.cpp
// Each line occupies (text.length() + 1) file bytes (+1 for newline).
// ============================================================================

namespace
{
FormattedBlockWidePtr makeBlock(uint64_t startOffset, const std::vector<std::wstring>& lines)
{
  auto block{std::make_shared<FormattedBlockWide>()};
  uint64_t offset{startOffset};

  for (const auto& lineText : lines)
  {
    LineDescriptorWide desc{};
    desc.fileOffset   = offset;
    desc.fileBytes    = lineText.length() + 1;
    desc.bufferOffset = block->textBuffer.size();
    desc.lineLength   = lineText.length();
    block->textBuffer.append(lineText);
    block->textBuffer.push_back(L'\0');
    block->lines.push_back(desc);
    offset += desc.fileBytes;
  }

  if (!block->lines.empty())
  {
    block->lines.back().isEndOfFile = true;
  }

  return block;
}

SelectionState makeSelection(uint64_t anchorOffset, size_t anchorChar,
                                    uint64_t activeOffset, size_t activeChar)
{
  SelectionState sel{};
  sel.anchor       = {.lineOffset = anchorOffset, .charIndex = anchorChar};
  sel.active       = {.lineOffset = activeOffset, .charIndex = activeChar};
  sel.hasSelection = true;
  return sel;
}
}  // namespace

// ============================================================================
// Empty / degenerate input
// ============================================================================

TEST(GetSelectionTextTests, EmptySelection_ReturnsEmptyString)
{
  LineCache cache;
  cache.addBlock(makeBlock(0, {L"Hello", L"World"}));

  const SelectionState sel{}; // hasSelection = false
  EXPECT_EQ(getSelectionText(cache, sel), L"");
}

TEST(GetSelectionTextTests, AnchorEqualsActive_ReturnsEmptyString)
{
  LineCache cache;
  cache.addBlock(makeBlock(0, {L"Hello"}));

  // hasSelection = true but anchor == active → isEmpty() is true
  SelectionState sel{};
  sel.anchor = sel.active = {.lineOffset = 0, .charIndex = 2};
  sel.hasSelection = true;
  EXPECT_EQ(getSelectionText(cache, sel), L"");
}

TEST(GetSelectionTextTests, SelectionStartNotInCache_ReturnsEmptyString)
{
  LineCache cache;
  cache.addBlock(makeBlock(100, {L"Hello"}));  // cache starts at 100

  // Selection starts at offset 0 which is not in cache
  auto sel{makeSelection(0, 0, 0, 3)};
  EXPECT_EQ(getSelectionText(cache, sel), L"");
}

// ============================================================================
// Single-line selections
// ============================================================================

TEST(GetSelectionTextTests, SingleLine_FullLine)
{
  LineCache cache;
  cache.addBlock(makeBlock(0, {L"Hello"}));

  auto sel{makeSelection(0, 0, 0, 5)};
  EXPECT_EQ(getSelectionText(cache, sel), L"Hello");
}

TEST(GetSelectionTextTests, SingleLine_PartialMiddle)
{
  LineCache cache;
  cache.addBlock(makeBlock(0, {L"Hello"}));

  // Select "ell" (chars 1..3)
  auto sel{makeSelection(0, 1, 0, 4)};
  EXPECT_EQ(getSelectionText(cache, sel), L"ell");
}

TEST(GetSelectionTextTests, SingleLine_SingleCharacter)
{
  LineCache cache;
  cache.addBlock(makeBlock(0, {L"Hello"}));

  // Select "e" (char 1)
  auto sel{makeSelection(0, 1, 0, 2)};
  EXPECT_EQ(getSelectionText(cache, sel), L"e");
}

TEST(GetSelectionTextTests, SingleLine_ReversedEndpoints_ProducesSameResult)
{
  // anchor is after active — ordered() should normalise
  LineCache cache;
  cache.addBlock(makeBlock(0, {L"Hello"}));

  auto sel{makeSelection(0, 4, 0, 1)};  // reversed: active < anchor
  EXPECT_EQ(getSelectionText(cache, sel), L"ell");
}

TEST(GetSelectionTextTests, SingleLine_CharIndexClampedToLineLength)
{
  LineCache cache;
  cache.addBlock(makeBlock(0, {L"Hi"}));  // length 2

  // charEnd = 100 → clamped to 2
  auto sel{makeSelection(0, 0, 0, 100)};
  EXPECT_EQ(getSelectionText(cache, sel), L"Hi");
}

// ============================================================================
// Multi-line selections
// ============================================================================

TEST(GetSelectionTextTests, TwoLines_FullBothLines)
{
  LineCache cache;
  // "Hello" at 0 (6 bytes), "World" at 6 (6 bytes)
  cache.addBlock(makeBlock(0, {L"Hello", L"World"}));

  auto sel{makeSelection(0, 0, 6, 5)};
  EXPECT_EQ(getSelectionText(cache, sel), L"Hello\r\nWorld");
}

TEST(GetSelectionTextTests, TwoLines_PartialFirstFullLast)
{
  LineCache cache;
  cache.addBlock(makeBlock(0, {L"Hello", L"World"}));

  // "ello\r\nWorld"
  auto sel{makeSelection(0, 1, 6, 5)};
  EXPECT_EQ(getSelectionText(cache, sel), L"ello\r\nWorld");
}

TEST(GetSelectionTextTests, TwoLines_FullFirstPartialLast)
{
  LineCache cache;
  cache.addBlock(makeBlock(0, {L"Hello", L"World"}));

  // "Hello\r\nWor"
  auto sel{makeSelection(0, 0, 6, 3)};
  EXPECT_EQ(getSelectionText(cache, sel), L"Hello\r\nWor");
}

TEST(GetSelectionTextTests, ThreeLines_PartialFirstFullMiddlePartialLast)
{
  LineCache cache;
  // "Hello"(0), "World"(6), "Test"(12)
  cache.addBlock(makeBlock(0, {L"Hello", L"World", L"Test"}));

  // "llo\r\nWorld\r\nTes"
  auto sel{makeSelection(0, 2, 12, 3)};
  EXPECT_EQ(getSelectionText(cache, sel), L"llo\r\nWorld\r\nTes");
}

TEST(GetSelectionTextTests, ThreeLines_AllFull)
{
  LineCache cache;
  cache.addBlock(makeBlock(0, {L"Hello", L"World", L"Test"}));

  auto sel{makeSelection(0, 0, 12, 4)};
  EXPECT_EQ(getSelectionText(cache, sel), L"Hello\r\nWorld\r\nTest");
}

// ============================================================================
// Selection spanning multiple cache blocks
// ============================================================================

TEST(GetSelectionTextTests, MultiBlock_SelectionSpansBlockBoundary)
{
  LineCache cache;
  // block1: "Line1"(0, 6B), "Line2"(6, 6B) — ends at 12
  // block2: "Line3"(12, 6B), "Line4"(18, 6B)
  cache.addBlock(makeBlock(0,  {L"Line1", L"Line2"}));
  cache.addBlock(makeBlock(12, {L"Line3", L"Line4"}));

  auto sel{makeSelection(6, 0, 18, 5)};  // Line2 full + Line3 full + Line4 full
  EXPECT_EQ(getSelectionText(cache, sel), L"Line2\r\nLine3\r\nLine4");
}

TEST(GetSelectionTextTests, MultiBlock_PartialFirstAndLastAcrossBlocks)
{
  LineCache cache;
  cache.addBlock(makeBlock(0,  {L"ABCDE", L"FGHIJ"}));
  cache.addBlock(makeBlock(12, {L"KLMNO", L"PQRST"}));

  // "CDE\r\nFGHIJ\r\nKLM"
  auto sel{makeSelection(0, 2, 12, 3)};
  EXPECT_EQ(getSelectionText(cache, sel), L"CDE\r\nFGHIJ\r\nKLM");
}

// ============================================================================
// Edge: selection end offset beyond cached data — stops at last cached line
// ============================================================================

TEST(GetSelectionTextTests, SelectionEndBeyondCache_IncludesAvailableLines)
{
  LineCache cache;
  cache.addBlock(makeBlock(0, {L"Only"}));  // Only line, offset 0, 5 bytes

  // Selection end at a very large offset — loop just terminates at end of cache
  auto sel{makeSelection(0, 0, 9999, 3)};
  EXPECT_EQ(getSelectionText(cache, sel), L"Only");
}

// ============================================================================
// SelectionState — field and clear() behaviour
// ============================================================================

TEST(SelectionStateTests, DefaultConstruction_TextIsEmpty)
{
  const SelectionState selection;
  EXPECT_TRUE(selection.text.empty());
  EXPECT_FALSE(selection.hasSelection);
}

TEST(SelectionStateTests, Clear_AlsoClearsCommittedText)
{
  SelectionState selection;
  selection.anchor       = {.lineOffset = 0, .charIndex = 0};
  selection.active       = {.lineOffset = 0, .charIndex = 5};
  selection.hasSelection = true;
  selection.text         = L"hello";

  selection.clear();

  EXPECT_FALSE(selection.hasSelection);
  EXPECT_TRUE(selection.text.empty());
  EXPECT_EQ(selection.anchor, SelectionPoint{});
  EXPECT_EQ(selection.active, SelectionPoint{});
}

TEST(SelectionStateTests, Clear_OnAlreadyEmptyState_IsIdempotent)
{
  SelectionState selection;
  selection.clear();  // Must not crash or corrupt state
  EXPECT_FALSE(selection.hasSelection);
  EXPECT_TRUE(selection.text.empty());
}

// ============================================================================
// SelectionState::columnsOn() — what both renderers draw selection from
// ============================================================================

namespace
{
SelectionState spanning(SelectionPoint anchor, SelectionPoint active)
{
  SelectionState selection;
  selection.anchor       = anchor;
  selection.active       = active;
  selection.hasSelection = true;
  return selection;
}
}  // namespace

TEST(SelectionStateTests, ColumnsOn_OneLine_IsTheRangeBetweenTheEnds)
{
  const SelectionState selection{spanning({.lineOffset = 10, .charIndex = 2}, {.lineOffset = 10, .charIndex = 7})};
  EXPECT_EQ(selection.columnsOn(10, 20), std::make_pair(size_t{2}, size_t{7}));
}

TEST(SelectionStateTests, ColumnsOn_EitherOrder_IsTheSame)
{
  const SelectionState selection{spanning({.lineOffset = 10, .charIndex = 7}, {.lineOffset = 10, .charIndex = 2})};
  EXPECT_EQ(selection.columnsOn(10, 20), std::make_pair(size_t{2}, size_t{7}));
}

TEST(SelectionStateTests, ColumnsOn_SeveralLines_FirstFromStartLastToEndMiddleWhole)
{
  const SelectionState selection{spanning({.lineOffset = 10, .charIndex = 4}, {.lineOffset = 50, .charIndex = 3})};
  EXPECT_EQ(selection.columnsOn(10, 20), std::make_pair(size_t{4}, size_t{20}));
  EXPECT_EQ(selection.columnsOn(30, 12), std::make_pair(size_t{0}, size_t{12}));
  EXPECT_EQ(selection.columnsOn(50, 20), std::make_pair(size_t{0}, size_t{3}));
}

TEST(SelectionStateTests, ColumnsOn_OutsideTheSelection_IsEmpty)
{
  const SelectionState selection{spanning({.lineOffset = 10, .charIndex = 4}, {.lineOffset = 50, .charIndex = 3})};
  EXPECT_EQ(selection.columnsOn(5, 20).first, selection.columnsOn(5, 20).second);
  EXPECT_EQ(selection.columnsOn(60, 20).first, selection.columnsOn(60, 20).second);
  EXPECT_EQ(SelectionState{}.columnsOn(10, 20).first, SelectionState{}.columnsOn(10, 20).second);
}

TEST(SelectionStateTests, ColumnsOn_IsClampedToTheLine)
{
  // A wrap reflow can shorten a line under a selection made before it.
  const SelectionState selection{spanning({.lineOffset = 10, .charIndex = 15}, {.lineOffset = 10, .charIndex = 30})};
  EXPECT_EQ(selection.columnsOn(10, 8).first, selection.columnsOn(10, 8).second);
  const SelectionState other{spanning({.lineOffset = 10, .charIndex = 2}, {.lineOffset = 10, .charIndex = 30})};
  EXPECT_EQ(other.columnsOn(10, 8), std::make_pair(size_t{2}, size_t{8}));
}
