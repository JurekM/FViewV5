// ScrollModelTests.cpp
// Tests for the portable scroll state machine (common/ScrollModel.h),
// fview::ScrollModelT. They need no HWND or Direct2D and run on every platform. The UTF-16
// instantiation is exercised here because it is the one the Windows GUI uses;
// LineCacheTypedTests.cpp separately proves the cache layer under both
// character types.

#include <gtest/gtest.h>
#include "ScrollModel.h"

using namespace fview;

namespace
{
// Each line is fixed-width: "Lxx" (3 chars) + newline = 4 bytes, so line i starts at
// byte offset i*4. Matches the helper pattern in LineCacheTests.cpp.
std::shared_ptr<FormattedBlockT<wchar_t>> makeBlock(int firstLineIndex, int lineCount)
{
  auto block{std::make_shared<FormattedBlockT<wchar_t>>()};

  for (int i{0}; i < lineCount; ++i)
  {
    const int lineIndex{firstLineIndex + i};
    const std::wstring text{L"L" + std::to_wstring(lineIndex / 10) +
                            std::to_wstring(lineIndex % 10)};

    LineDescriptor desc{};
    desc.fileOffset = static_cast<uint64_t>(lineIndex) * 4;
    desc.fileBytes = 4;
    desc.bufferOffset = block->textBuffer.size();
    desc.lineLength = text.size();

    block->textBuffer.append(text);
    block->textBuffer.push_back(L'\0');
    block->lines.push_back(desc);
  }

  return block;
}
}

// A PageUp/LineUp walk that runs out of cache before satisfying the requested count
// must ask for more data going backward, and must remember how much of the walk is
// still unsatisfied so it can be completed once that data arrives.
TEST(ScrollModelTests, LineUp_CacheExhausted_RequestsBackwardAndRemembersRemainder)
{
  LineCacheT<wchar_t> cache;
  cache.addBlock(makeBlock(7, 3));  // lines 7,8,9 -> offsets 28,32,36

  ScrollModelT<wchar_t> model{cache};
  model.restart(1000, 36);  // topOffset starts at line 9

  auto more{model.verticalScroll(VScrollAction::LineUp, 4, 0)};

  // Cache only has lines 7-9: walking up 4 from line 9 only reaches line 7 (2 steps),
  // 2 lines short of the full request.
  EXPECT_EQ(model.getRenderInfo().topOffset, 28U);
  EXPECT_EQ(more.direction, fview::ReadDirection::Backward);
  EXPECT_EQ(more.position, 28U);
}

// Once the requested backward data arrives (simulated here by adding the block
// directly, as ContentWindow::onDataReady() would), continuePendingScroll() must
// finish the walk using the now-larger cache and land on the correct line.
TEST(ScrollModelTests, ContinuePendingScroll_CompletesWalkAfterFetchArrives)
{
  LineCacheT<wchar_t> cache;
  cache.addBlock(makeBlock(7, 3));  // lines 7,8,9 -> offsets 28,32,36

  ScrollModelT<wchar_t> model{cache};
  model.restart(1000, 36);
  model.verticalScroll(VScrollAction::LineUp, 4, 0);
  ASSERT_EQ(model.getRenderInfo().topOffset, 28U);  // short by 2, per the test above

  // Simulate the async backward fetch landing: lines 0-6 -> offsets 0..24,
  // adjacent to (ending exactly at) the existing cache.
  cache.addBlock(makeBlock(0, 7));

  auto more{model.continuePendingScroll()};

  // 2 more steps back from line 7 (offset 28) lands on line 5 (offset 20).
  EXPECT_EQ(model.getRenderInfo().topOffset, 20U);
  EXPECT_EQ(more.lines, 0U);
  EXPECT_EQ(more.bytes, 0U);
}

// If the requested walk-back distance exceeds the number of lines that exist before
// the current position (even after the fetch), the walk must stop cleanly at the
// start of the file rather than requesting forever.
TEST(ScrollModelTests, ContinuePendingScroll_StopsAtStartOfFile_WhenRequestExceedsAvailableLines)
{
  LineCacheT<wchar_t> cache;
  cache.addBlock(makeBlock(7, 3));  // lines 7,8,9 -> offsets 28,32,36

  ScrollModelT<wchar_t> model{cache};
  model.restart(1000, 28);  // topOffset starts at line 7 (already the cache's front)

  auto initial{model.verticalScroll(VScrollAction::LineUp, 10, 0)};
  EXPECT_EQ(initial.direction, fview::ReadDirection::Backward);
  EXPECT_EQ(model.getRenderInfo().topOffset, 28U);  // no room to step back yet

  // The file only has 7 more lines (0-6) before line 7 - fewer than the 10 requested.
  cache.addBlock(makeBlock(0, 7));

  auto more{model.continuePendingScroll()};

  EXPECT_EQ(model.getRenderInfo().topOffset, 0U)
    << "Must walk all the way back to the true start of the file";
  EXPECT_EQ(more.lines, 0U) << "Must stop cleanly, not request more once file start is reached";
  EXPECT_EQ(more.bytes, 0U);
}

// A repositioning action (thumb jump, Bottom, PageDown) issued while a
// backward walk is still starved must cancel that walk. Without this, the next
// DataReady resumes the stale walk from the position the user just jumped to
// and drags the view away from it (seen as "scrollbar clicks go wrong" when
// the worker is slow enough for the walk to still be pending). The jump target
// must be a cached offset — a walk from an uncached offset cannot move and
// would hide the bug.
TEST(ScrollModelTests, PositionActionCancelsPendingWalk)
{
  LineCacheT<wchar_t> cache;
  cache.addBlock(makeBlock(7, 3));  // lines 7,8,9 -> offsets 28,32,36

  ScrollModelT<wchar_t> model{cache};
  model.restart(1000, 36);

  // Arm a pending walk: 4 up with only 2 available leaves 2 owed.
  auto starved{model.verticalScroll(VScrollAction::LineUp, 4, 0)};
  ASSERT_EQ(starved.direction, fview::ReadDirection::Backward);
  ASSERT_EQ(model.getRenderInfo().topOffset, 28U);

  // User jumps to a cached line before the backward fetch lands.
  model.verticalScroll(VScrollAction::Position, 0, 32);
  ASSERT_EQ(model.getRenderInfo().topOffset, 32U);

  auto more{model.continuePendingScroll()};

  EXPECT_EQ(model.getRenderInfo().topOffset, 32U)
    << "A stale walk must not move the view away from the jump target";
  EXPECT_EQ(more.lines, 0U) << "A cancelled walk must not request more data";
  EXPECT_EQ(more.bytes, 0U);
}

// Same cancellation contract for Bottom and PageDown. (Top is covered by the
// fix too, but ends at offset 0 where a backward walk cannot move — there is
// no observable difference to assert.)
TEST(ScrollModelTests, BottomAndPageDownCancelPendingWalk)
{
  for (auto action : {VScrollAction::Bottom, VScrollAction::PageDown})
  {
    LineCacheT<wchar_t> cache;
    cache.addBlock(makeBlock(7, 3));  // lines 7,8,9 -> offsets 28,32,36

    // File is exactly the 10 lines (40 bytes), so Bottom's target (last byte)
    // is inside the cached range once lines 0-6 arrive below.
    ScrollModelT<wchar_t> model{cache};
    model.restart(40, 36);

    model.verticalScroll(VScrollAction::LineUp, 4, 0);  // starved: 2 owed
    model.verticalScroll(action, 0, 0);
    const uint64_t afterAction{model.getRenderInfo().topOffset};

    // The backward fetch from the starved walk now lands.
    cache.addBlock(makeBlock(0, 7));
    auto more{model.continuePendingScroll()};

    EXPECT_EQ(model.getRenderInfo().topOffset, afterAction)
      << "Stale walk resumed after action " << name(action);
    EXPECT_EQ(more.lines, 0U) << "after action " << name(action);
  }
}

// When a LineUp walk succeeds immediately (the cache already has enough lines),
// no walk is left pending - a later continuePendingScroll() call must be a no-op.
TEST(ScrollModelTests, ContinuePendingScroll_NoOpWhenNothingPending)
{
  LineCacheT<wchar_t> cache;
  cache.addBlock(makeBlock(0, 10));  // lines 0-9, offsets 0..36 - all available up front

  ScrollModelT<wchar_t> model{cache};
  model.restart(1000, 36);  // topOffset starts at line 9

  model.verticalScroll(VScrollAction::LineUp, 4, 0);
  ASSERT_EQ(model.getRenderInfo().topOffset, 20U);  // fully satisfied in one step: line 9 - 4 = line 5

  auto more{model.continuePendingScroll()};

  EXPECT_EQ(more.lines, 0U);
  EXPECT_EQ(more.bytes, 0U);
  EXPECT_EQ(model.getRenderInfo().topOffset, 20U) << "Must not move topOffset when nothing is pending";
}

// ---------------------------------------------------------------------------
// Page steps. The last row drawn is almost always cut off by the
// window's bottom edge, so a page is one line less than was drawn: PageDown makes
// that partial row the first, and PageUp leaves the line above the old view on the
// last full row. No attempt is made to detect an exact fit — that costs one
// repeated line per page, which is harmless and rare.
// ---------------------------------------------------------------------------

namespace
{
// Fill RenderInfo the way both renderers do after drawing `rows` lines from `topLine`,
// the last of them cut off by the window's bottom edge
void renderPage(ScrollModelT<wchar_t>& model, int topLine, int rows)
{
  RenderInfo& info{model.info()};
  info.topOffset = static_cast<uint64_t>(topLine) * 4;
  info.bottomOffset = static_cast<uint64_t>(topLine + rows - 1) * 4;
  info.nextOffset = static_cast<uint64_t>(topLine + rows) * 4;
  info.linesVisible = static_cast<size_t>(rows);
  info.linesRendered = static_cast<size_t>(rows);
}
}

TEST(ScrollModelTests, PageDown_PartialLastRowBecomesTheFirst)
{
  LineCacheT<wchar_t> cache;
  cache.addBlock(makeBlock(0, 50));
  ScrollModelT<wchar_t> model{cache};
  (void)model.restart(200, 40);
  renderPage(model, 10, 10);  // lines 10-19, line 19 partial

  (void)model.verticalScroll(VScrollAction::PageDown, 0, 0);

  EXPECT_EQ(model.getRenderInfo().topOffset, 19U * 4);
}

TEST(ScrollModelTests, PageUp_LineAboveTheViewLandsOnTheLastFullRow)
{
  LineCacheT<wchar_t> cache;
  cache.addBlock(makeBlock(0, 50));
  ScrollModelT<wchar_t> model{cache};
  (void)model.restart(200, 120);
  renderPage(model, 30, 10);  // lines 30-39, row 9 partial

  (void)model.verticalScroll(VScrollAction::PageUp, 0, 0);

  // Lines 21-30 now: line 29 on row 8, the last full one; line 30 on the partial row
  EXPECT_EQ(model.getRenderInfo().topOffset, 21U * 4);
}

// With one row drawn, "one less" would be zero: both directions must still move.
TEST(ScrollModelTests, PageSteps_OneRowDrawn_StillMove)
{
  LineCacheT<wchar_t> cache;
  cache.addBlock(makeBlock(0, 50));

  ScrollModelT<wchar_t> down{cache};
  (void)down.restart(200, 40);
  renderPage(down, 10, 1);
  (void)down.verticalScroll(VScrollAction::PageDown, 0, 0);
  EXPECT_EQ(down.getRenderInfo().topOffset, 11U * 4);

  ScrollModelT<wchar_t> model{cache};
  (void)model.restart(200, 40);
  renderPage(model, 10, 1);
  (void)model.verticalScroll(VScrollAction::PageUp, 0, 0);
  EXPECT_EQ(model.getRenderInfo().topOffset, 9U * 4);
}

// A view that already reaches the end of the file has no partial row to keep: PageDown
// moves past it exactly as before.
TEST(ScrollModelTests, PageDown_EndOfFileInWindow_Unchanged)
{
  LineCacheT<wchar_t> cache;
  cache.addBlock(makeBlock(0, 50));
  ScrollModelT<wchar_t> model{cache};
  (void)model.restart(200, 180);
  renderPage(model, 45, 5);  // lines 45-49, the file's last
  model.setEndOfFileInWindow(true);

  (void)model.verticalScroll(VScrollAction::PageDown, 0, 0);

  EXPECT_EQ(model.getRenderInfo().topOffset, 200U);
}

// ---------------------------------------------------------------------------
// hitTest below the text. A file shorter than the window leaves
// empty space under its last line; dragging a selection into it used to stop the
// selection where the pointer left the text.
// ---------------------------------------------------------------------------

namespace
{
constexpr float HIT_LINE_HEIGHT{16.0F};
constexpr float HIT_CHAR_WIDTH{8.0F};

// A point one character into the text, `row` rows below the top margin
std::pair<float, float> hitPoint(const ScrollModelT<wchar_t>& model, float row)
{
  const RenderInfo& info{model.getRenderInfo()};
  const float x{info.offsetGutterWidth + TEXT_MARGIN_DIP + (1.5F * HIT_CHAR_WIDTH)};
  const float y{info.topMargin + ((row + 0.5F) * HIT_LINE_HEIGHT)};
  return {x, y};
}
}

TEST(ScrollModelTests, HitTest_BelowText_LastLineEnd_ClampsToEndOfLastLine)
{
  LineCacheT<wchar_t> cache;
  cache.addBlock(makeBlock(0, 3));  // lines 0,1,2 -> offsets 0,4,8
  ScrollModelT<wchar_t> model{cache};
  (void)model.restart(12, 0);

  const auto [x, y]{hitPoint(model, 10.0F)};  // ten rows down, seven below the text
  const SelectionPoint hit{model.hitTest(x, y, HIT_LINE_HEIGHT, HIT_CHAR_WIDTH,
                                         BelowText::LastLineEnd)};

  EXPECT_EQ(hit, (SelectionPoint{.lineOffset = 8, .charIndex = 3}));
}

TEST(ScrollModelTests, HitTest_BelowText_DefaultIsInvalid)
{
  LineCacheT<wchar_t> cache;
  cache.addBlock(makeBlock(0, 3));
  ScrollModelT<wchar_t> model{cache};
  (void)model.restart(12, 0);

  const auto [x, y]{hitPoint(model, 10.0F)};
  const SelectionPoint hit{model.hitTest(x, y, HIT_LINE_HEIGHT, HIT_CHAR_WIDTH)};

  EXPECT_EQ(hit.lineOffset, MAX_FILE_OFFSET);
}

TEST(ScrollModelTests, HitTest_OnText_IgnoresBelowTextMode)
{
  LineCacheT<wchar_t> cache;
  cache.addBlock(makeBlock(0, 3));
  ScrollModelT<wchar_t> model{cache};
  (void)model.restart(12, 0);

  const auto [x, y]{hitPoint(model, 1.0F)};
  const SelectionPoint hit{model.hitTest(x, y, HIT_LINE_HEIGHT, HIT_CHAR_WIDTH,
                                         BelowText::LastLineEnd)};

  EXPECT_EQ(hit, (SelectionPoint{.lineOffset = 4, .charIndex = 1}));
}

TEST(ScrollModelTests, HitTest_BelowText_EmptyCache_IsInvalid)
{
  LineCacheT<wchar_t> cache;
  ScrollModelT<wchar_t> model{cache};
  (void)model.restart(0, 0);

  const auto [x, y]{hitPoint(model, 2.0F)};
  const SelectionPoint hit{model.hitTest(x, y, HIT_LINE_HEIGHT, HIT_CHAR_WIDTH,
                                         BelowText::LastLineEnd)};

  EXPECT_EQ(hit.lineOffset, MAX_FILE_OFFSET);
}

// ---------------------------------------------------------------------------
// visibleLineBudget — the one number linesVisible is allowed to be.
//
// Both renderers start their walk at topMargin (plus any pinned title band) and
// continue while yPos < viewportHeight, so the budget MUST be
// ceil((H - topMargin - band) / lineHeight). Overestimate it by one and
// "viewport filled" is unreachable: createDataRequest() sets incompleteRender
// forever, the caller re-requests data it already has, the cache hit repaints,
// and WM_PAINT spins silently.
//
// ceil(H / lineHeight) -- topMargin never subtracted -- hits exactly that loop
// (linesVisible=44 linesRendered=43, an 889 KB file whose 3593 lines were already
// cached): a busy CPU at idle and an undraggable scrollbar. The regression case
// below is the measured one.
// ---------------------------------------------------------------------------

TEST(VisibleLineBudgetTests, SubtractsTopMargin_TheWindowsPaintLoopRegression)
{
  // The measured case: viewport 650 px, 15 px lines, 5 px top margin.
  // The walk fits 43 (y = 5, 20, ... 635; 650 is past yMax).
  // The old Windows formula ceil(650/15) = 44 — one too many, and the loop.
  EXPECT_EQ(43U, visibleLineBudget(650.0F, 15.0F, 5.0F));
}

TEST(VisibleLineBudgetTests, MatchesWalkCapacityAcrossEveryViewportHeight)
{
  // Brute-force agreement with the walk the renderers actually run, at the
  // heights where an off-by-one hides: H mod lineHeight <= topMargin.
  constexpr float LINE_HEIGHT{15.0F};
  constexpr float TOP_MARGIN{5.0F};

  // Start above the margin: below it the walk fits nothing, and the budget
  // deliberately floors at one line instead of reporting zero (see
  // NeverReturnsZero, and the std::max in visibleLineBudget). A client area
  // that short is not reachable through a real window, and matching Linux's
  // floor matters more than agreeing with a walk that cannot run.
  for (int height{static_cast<int>(TOP_MARGIN) + 1}; height <= 2000; ++height)
  {
    const auto viewportHeight{static_cast<float>(height)};

    // Count what the render loop would actually draw: yPos starts at the
    // margin and the body runs while yPos < viewportHeight.
    size_t walkFits{0};
    for (float yPos{TOP_MARGIN}; yPos < viewportHeight; yPos += LINE_HEIGHT)
    {
      ++walkFits;
    }

    EXPECT_EQ(walkFits, visibleLineBudget(viewportHeight, LINE_HEIGHT, TOP_MARGIN))
      << "budget disagrees with the walk at viewportHeight=" << height
      << " — that is the silent repaint loop";
  }
}

TEST(VisibleLineBudgetTests, SubtractsThePinnedTitleBand)
{
  // A pinned band consumes viewport height, so it comes out of the budget and
  // goes into where the walk starts — one quantity, both sides of the equation.
  EXPECT_EQ(43U, visibleLineBudget(650.0F, 15.0F, 5.0F, 0.0F));
  EXPECT_EQ(41U, visibleLineBudget(650.0F, 15.0F, 5.0F, 30.0F));  // two 15 px titles
}

TEST(VisibleLineBudgetTests, NeverReturnsZero)
{
  // A viewport shorter than one line still renders one line rather than
  // reporting a budget of zero, which would make needMore permanently false.
  EXPECT_EQ(1U, visibleLineBudget(10.0F, 15.0F, 5.0F));
  EXPECT_EQ(1U, visibleLineBudget(0.0F, 15.0F, 5.0F));
  EXPECT_EQ(1U, visibleLineBudget(5.0F, 15.0F, 5.0F));
}

TEST(VisibleLineBudgetTests, GuardsAgainstNonPositiveLineHeight)
{
  // A zero or negative line height must not divide by zero or loop forever.
  EXPECT_EQ(1U, visibleLineBudget(650.0F, 0.0F, 5.0F));
  EXPECT_EQ(1U, visibleLineBudget(650.0F, -3.0F, 5.0F));
}
