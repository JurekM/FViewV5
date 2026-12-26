// FormattedDataTypedTests.cpp
// Typed tests pinning the invariant that both FormattedBlockT instantiations
// (UTF-8 char and UTF-16 wchar_t) fail identically on an out-of-bounds
// getLine(): a visible error-message line, never a silent empty line.
//
// History: before the 5b-0 unification these were two hand-maintained mirror
// types that had drifted — the wide getLine() returned a silently empty line
// on a bad index while the UTF-8 twin returned an error line. The empty line
// was the dangerous variant: it satisfied line.empty(), so guards would
// misclassify "bug: bad index" as "normal: no line here", and its zeroed
// LineInformation (fileOffset 0, nextOffset() 0) could quietly poison render
// offset math several steps away from the root cause. These tests state the
// unified contract once, for both encodings; the per-encoding suites
// (FormattedDataTests, FormattedDataWideTests) keep their own copies too.

#include <gtest/gtest.h>
#include <memory>
#include <string>
#include "FormattedData.h"

using namespace fview;

namespace
{

template <typename CharT>
class FormattedDataTypedTests : public ::testing::Test
{
};

}  // namespace

using BlockCharTypes = ::testing::Types<char, wchar_t>;
TYPED_TEST_SUITE(FormattedDataTypedTests, BlockCharTypes);

TYPED_TEST(FormattedDataTypedTests, GetLine_OutOfBounds_ReturnsNonEmptyErrorLine)
{
  auto block{std::make_shared<FormattedBlockT<TypeParam>>()};

  LineDescriptor desc{};
  desc.fileOffset = 0;
  desc.fileBytes = 5;
  desc.bufferOffset = 0;
  desc.lineLength = 4;
  block->textBuffer = {TypeParam('T'), TypeParam('e'), TypeParam('s'), TypeParam('t'), TypeParam('\0')};
  block->lines.push_back(desc);

  const auto result{block->getLine(10)};

  EXPECT_TRUE(result.information.isErrorMessage);
  EXPECT_FALSE(result.text.empty());
  // The critical property: an OOB result must NOT satisfy empty(), so
  // `if (line.empty())` guards cannot silently swallow an indexing bug.
  EXPECT_FALSE(result.empty());
}

TYPED_TEST(FormattedDataTypedTests, GetLine_EmptyBlock_ReturnsNonEmptyErrorLine)
{
  auto block{std::make_shared<FormattedBlockT<TypeParam>>()};

  const auto result{block->getLine(0)};

  EXPECT_TRUE(result.information.isErrorMessage);
  EXPECT_FALSE(result.empty());
}
