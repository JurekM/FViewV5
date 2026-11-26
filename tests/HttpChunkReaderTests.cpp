#include <gtest/gtest.h>
#include "HttpChunkReader.h"

using namespace fview;

// HttpChunkReader has no network test harness (no mock seam over libcurl), so these
// tests exercise only the pure byte-range math used for backward reads — the part that
// was previously wrong (see the TODO this replaced: backward reads silently did a
// forward read from 'position' instead of ending at it). The networking code itself
// (curl setup, HTTP response handling) is unchanged and remains untested, matching its
// prior coverage.

// Normal case: chunkSize bytes ending at (not starting at) position.
TEST(HttpChunkReaderTests, ComputeBackwardRange_NormalCase_EndsAtPosition)
{
  auto [start, size] = HttpChunkReader::computeBackwardRange(
    /*fileSize=*/1000, /*position=*/500, /*chunkSize=*/100);

  EXPECT_EQ(start, 400U);
  EXPECT_EQ(size, 100U);
  EXPECT_EQ(start + size, 500U) << "Range must end exactly at position";
}

// chunkSize larger than position: must clamp so the range never starts before byte 0.
TEST(HttpChunkReaderTests, ComputeBackwardRange_ChunkLargerThanPosition_ClampsToStartOfFile)
{
  auto [start, size] = HttpChunkReader::computeBackwardRange(
    /*fileSize=*/1000, /*position=*/50, /*chunkSize=*/200);

  EXPECT_EQ(start, 0U);
  EXPECT_EQ(size, 50U);
}

// position beyond fileSize (e.g. stale scroll-to-bottom request): clamp position to fileSize.
TEST(HttpChunkReaderTests, ComputeBackwardRange_PositionBeyondFileSize_ClampsToFileSize)
{
  auto [start, size] = HttpChunkReader::computeBackwardRange(
    /*fileSize=*/1000, /*position=*/5000, /*chunkSize=*/100);

  EXPECT_EQ(start, 900U);
  EXPECT_EQ(size, 100U);
}

// position == 0: nothing precedes it, so the range must be empty and start at 0.
TEST(HttpChunkReaderTests, ComputeBackwardRange_PositionZero_ReturnsEmptyRange)
{
  auto [start, size] = HttpChunkReader::computeBackwardRange(
    /*fileSize=*/1000, /*position=*/0, /*chunkSize=*/100);

  EXPECT_EQ(start, 0U);
  EXPECT_EQ(size, 0U);
}
