// SelectionControllerTests.cpp
// Tests for the selection drag/click state machine. The controller takes content-space points and an injected click
// environment (time/metrics), and returns Effects instead of making Win32 calls,
// which is what makes it testable.

#include <gtest/gtest.h>
#include "../guiwin32/rendering/SelectionController.h"
#include "../guiwin32/rendering/FormattedDataWide.h"
#include "../guiwin32/rendering/LineCache.h"

using namespace fview;

namespace
{
// Fixed-width lines: "Lxx" (3 chars) + newline = 4 bytes; line i starts at i*4.
FormattedBlockWidePtr makeBlock(int firstLineIndex, int lineCount)
{
  auto block{std::make_shared<FormattedBlockWide>()};

  for (int i{0}; i < lineCount; ++i)
  {
    const int lineIndex{firstLineIndex + i};
    const std::wstring text{L"L" + std::to_wstring(lineIndex / 10) +
                            std::to_wstring(lineIndex % 10)};

    LineDescriptorWide desc{};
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

LineCache makeCache(int firstLine, int lineCount)
{
  LineCache cache;
  cache.addBlock(makeBlock(firstLine, lineCount));
  return cache;
}

SelectionController::ClickEnvironment quietEnv()
{
  // tickNow far from any recorded double-click, so triple-click never triggers
  SelectionController::ClickEnvironment env{};
  env.tickNow = 100000;
  env.doubleClickMs = 500;
  env.cxDoubleClick = 4;
  env.cyDoubleClick = 4;
  return env;
}
}

// A plain click (down + up without movement) clears the selection and reports
// the clicked line as the new "you are here" position.
TEST(SelectionControllerTests, PlainClick_ReportsClickedLine_NoSelection)
{
  auto cache{makeCache(0, 10)};
  SelectionController sel;

  auto down{sel.buttonDown({.lineOffset = 8, .charIndex = 1}, false, 100, 50, quietEnv(), cache)};
  EXPECT_TRUE(down.capture);
  EXPECT_TRUE(down.repaint);

  auto effects{sel.buttonUp(cache)};
  EXPECT_TRUE(effects.release);
  ASSERT_TRUE(effects.clickedLine.has_value());
  EXPECT_EQ(*effects.clickedLine, 8U);          // line 2 starts at offset 8
  EXPECT_TRUE(sel.state().isEmpty());
  EXPECT_TRUE(sel.text().empty());
}

// A drag commits the dragged range as selection text at button-up.
TEST(SelectionControllerTests, Drag_CommitsSelectionText)
{
  auto cache{makeCache(0, 10)};
  SelectionController sel;

  sel.buttonDown({.lineOffset = 0, .charIndex = 0}, false, 10, 10, quietEnv(), cache);

  // Drag onto line 1, char 3
  auto move{sel.mouseMove({.lineOffset = 4, .charIndex = 3})};
  EXPECT_TRUE(move.repaint);

  auto effects{sel.buttonUp(cache)};
  EXPECT_FALSE(effects.clickedLine.has_value());
  EXPECT_FALSE(sel.state().isEmpty());
  EXPECT_EQ(sel.text(), L"L00\r\nL01");     // full line 0 + line 1 up to char 3
}

// A drag onto the next character selects that character, however few pixels it
// took (a pixel threshold would turn this into a plain click, so a one-character
// selection would vanish on release).
TEST(SelectionControllerTests, OneCharacterDrag_CommitsSelection)
{
  auto cache{makeCache(0, 10)};
  SelectionController sel;

  sel.buttonDown({.lineOffset = 4, .charIndex = 0}, false, 10, 10, quietEnv(), cache);
  sel.mouseMove({.lineOffset = 4, .charIndex = 1});

  auto effects{sel.buttonUp(cache)};
  EXPECT_FALSE(effects.clickedLine.has_value());
  EXPECT_FALSE(sel.state().isEmpty());
  EXPECT_EQ(sel.text(), L"L");
}

// Movement that never leaves the pressed character is still a plain click, however
// far the pointer went — e.g. a wobble in the empty space past a line's end, where
// every x resolves to the same end-of-line point.
TEST(SelectionControllerTests, MovementWithinOneCharacter_StillCountsAsClick)
{
  auto cache{makeCache(0, 10)};
  SelectionController sel;

  sel.buttonDown({.lineOffset = 4, .charIndex = 3}, false, 200, 10, quietEnv(), cache);
  sel.mouseMove({.lineOffset = 4, .charIndex = 3});  // same point, far away

  auto effects{sel.buttonUp(cache)};
  ASSERT_TRUE(effects.clickedLine.has_value());
  EXPECT_EQ(*effects.clickedLine, 4U);
  EXPECT_TRUE(sel.state().isEmpty());
}

// Click at A, then Shift+click at B selects A..B, as in every editor. The plain click leaves no selection, but its point survives as the anchor.
TEST(SelectionControllerTests, ClickThenShiftClick_SelectsFromTheClickedPoint)
{
  auto cache{makeCache(0, 10)};
  SelectionController sel;

  sel.buttonDown({.lineOffset = 4, .charIndex = 1}, false, 10, 30, quietEnv(), cache);
  sel.buttonUp(cache);
  ASSERT_TRUE(sel.state().isEmpty());

  sel.buttonDown({.lineOffset = 12, .charIndex = 2}, true, 30, 70, quietEnv(), cache);
  auto effects{sel.buttonUp(cache)};

  EXPECT_FALSE(effects.clickedLine.has_value());
  EXPECT_EQ(sel.state().anchor, (SelectionPoint{.lineOffset = 4, .charIndex = 1}));
  EXPECT_EQ(sel.state().active, (SelectionPoint{.lineOffset = 12, .charIndex = 2}));
  EXPECT_EQ(sel.text(), L"01\r\nL02\r\nL0");
}

// clear() (file open/close) forgets the clicked point too: a Shift+click in the next
// file must not extend from a point in the previous one.
TEST(SelectionControllerTests, Clear_ForgetsTheClickedPoint)
{
  auto cache{makeCache(0, 10)};
  SelectionController sel;

  sel.buttonDown({.lineOffset = 4, .charIndex = 1}, false, 10, 30, quietEnv(), cache);
  sel.buttonUp(cache);
  sel.clear();

  sel.buttonDown({.lineOffset = 12, .charIndex = 2}, true, 30, 70, quietEnv(), cache);
  auto effects{sel.buttonUp(cache)};

  ASSERT_TRUE(effects.clickedLine.has_value());   // an ordinary click
  EXPECT_EQ(*effects.clickedLine, 12U);
  EXPECT_TRUE(sel.state().isEmpty());
}

// Mouse moves outside the rendered area (invalid hit test) must not move the
// active endpoint.
TEST(SelectionControllerTests, MoveOutsideRenderedArea_KeepsActiveEndpoint)
{
  auto cache{makeCache(0, 10)};
  SelectionController sel;

  sel.buttonDown({.lineOffset = 0, .charIndex = 0}, false, 10, 10, quietEnv(), cache);
  sel.mouseMove({.lineOffset = 4, .charIndex = 2});

  auto beforeActive{sel.state().active};
  auto move{sel.mouseMove({.lineOffset = fview::MAX_FILE_OFFSET, .charIndex = 0})};
  EXPECT_FALSE(move.repaint);
  EXPECT_EQ(sel.state().active, beforeActive);
}

// Shift+click extends an existing selection instead of restarting it, and
// always commits as a selection (never resets to a plain click).
TEST(SelectionControllerTests, ShiftClick_ExtendsExistingSelection)
{
  auto cache{makeCache(0, 10)};
  SelectionController sel;

  sel.buttonDown({.lineOffset = 0, .charIndex = 0}, false, 10, 10, quietEnv(), cache);
  sel.mouseMove({.lineOffset = 4, .charIndex = 3});
  sel.buttonUp(cache);
  ASSERT_EQ(sel.state().anchor.lineOffset, 0U);

  sel.buttonDown({.lineOffset = 12, .charIndex = 2}, true, 100, 80, quietEnv(), cache);  // shift+click on line 3
  auto effects{sel.buttonUp(cache)};

  EXPECT_FALSE(effects.clickedLine.has_value());                   // never a plain click
  EXPECT_EQ(sel.state().anchor.lineOffset, 0U);               // anchor kept
  EXPECT_EQ(sel.state().active.lineOffset, 12U);              // extended to line 3
  EXPECT_EQ(sel.text(), L"L00\r\nL01\r\nL02\r\nL0");          // committed
}

// Double click selects the word under the point.
TEST(SelectionControllerTests, DoubleClick_SelectsWord)
{
  auto cache{makeCache(0, 10)};
  SelectionController sel;

  auto effects{sel.doubleClick({.lineOffset = 8, .charIndex = 1}, 100, 50, 1000, cache)};
  EXPECT_TRUE(effects.repaint);
  EXPECT_EQ(sel.text(), L"L02");
}

// A button-down within double-click time and distance of a double click is a
// triple click: it selects the whole line, and a fourth click doesn't re-fire.
TEST(SelectionControllerTests, TripleClick_SelectsWholeLine_AndIsConsumed)
{
  auto cache{makeCache(0, 10)};
  SelectionController sel;

  sel.doubleClick({.lineOffset = 8, .charIndex = 1}, 100, 50, 1000, cache);

  SelectionController::ClickEnvironment env{};
  env.tickNow = 1200;          // 200ms after the double click
  env.doubleClickMs = 500;
  env.cxDoubleClick = 4;
  env.cyDoubleClick = 4;

  auto third{sel.buttonDown({.lineOffset = 8, .charIndex = 1}, false, 101, 51, env, cache)};
  EXPECT_TRUE(third.repaint);
  EXPECT_FALSE(third.capture);                 // no drag started
  EXPECT_EQ(sel.state().anchor.charIndex, 0U);
  EXPECT_EQ(sel.text(), L"L02");               // whole line

  // Fourth click at the same spot: the triple click was consumed, so this
  // starts a normal drag instead of re-selecting the line.
  auto fourth{sel.buttonDown({.lineOffset = 8, .charIndex = 1}, false, 102, 52, env, cache)};
  EXPECT_TRUE(fourth.capture);
}

// selectAll spans the whole cache and commits the text.
TEST(SelectionControllerTests, SelectAll_SpansCache)
{
  auto cache{makeCache(0, 3)};
  SelectionController sel;

  auto effects{sel.selectAll(cache)};
  EXPECT_TRUE(effects.repaint);
  EXPECT_EQ(sel.state().anchor.lineOffset, 0U);
  EXPECT_EQ(sel.state().active.lineOffset, 8U);
  EXPECT_EQ(sel.text(), L"L00\r\nL01\r\nL02");
}

// byteRange reports the full byte span of the selected lines (used by export).
TEST(SelectionControllerTests, ByteRange_CoversSelectedLines)
{
  auto cache{makeCache(0, 10)};
  SelectionController sel;

  sel.buttonDown({.lineOffset = 4, .charIndex = 0}, false, 10, 10, quietEnv(), cache);
  sel.mouseMove({.lineOffset = 12, .charIndex = 2});
  sel.buttonUp(cache);

  auto [start, bytes]{sel.byteRange(cache)};
  EXPECT_EQ(start, 4U);
  EXPECT_EQ(bytes, 12U);   // lines 1-3: offsets 4..16 (end line's fileBytes included)
}

// Three whole lines selected by dragging: the end point lands at column 0 of the fourth,
// which the selection covers none of -- so it is not exported, as it is not copied.
TEST(SelectionControllerTests, ByteRange_EndAtColumnZero_LeavesThatLineOut)
{
  auto cache{makeCache(0, 10)};
  SelectionController sel;

  sel.buttonDown({.lineOffset = 4, .charIndex = 0}, false, 10, 10, quietEnv(), cache);
  sel.mouseMove({.lineOffset = 16, .charIndex = 0});
  sel.buttonUp(cache);

  auto [start, bytes]{sel.byteRange(cache)};
  EXPECT_EQ(start, 4U);
  EXPECT_EQ(bytes, 12U);   // lines at 4, 8 and 12; the line at 16 is not selected

  // Dragged upwards, the same: ordered() puts column 0 of line 16 at the end.
  SelectionController controller;
  controller.buttonDown({.lineOffset = 16, .charIndex = 0}, false, 10, 10, quietEnv(), cache);
  controller.mouseMove({.lineOffset = 4, .charIndex = 0});
  controller.buttonUp(cache);
  auto [upStart, upBytes]{controller.byteRange(cache)};
  EXPECT_EQ(upStart, 4U);
  EXPECT_EQ(upBytes, 12U);
}

TEST(SelectionControllerTests, ByteRange_NoSelection_ReturnsZeros)
{
  auto cache{makeCache(0, 10)};
  const SelectionController sel;

  auto [start, bytes]{sel.byteRange(cache)};
  EXPECT_EQ(start, 0U);
  EXPECT_EQ(bytes, 0U);
}

// ESC clears an active selection exactly once.
TEST(SelectionControllerTests, ClearIfAny_TrueOnceThenFalse)
{
  auto cache{makeCache(0, 10)};
  SelectionController sel;

  sel.selectAll(cache);
  EXPECT_TRUE(sel.clearIfAny());
  EXPECT_FALSE(sel.clearIfAny());
  EXPECT_TRUE(sel.state().isEmpty());
}
