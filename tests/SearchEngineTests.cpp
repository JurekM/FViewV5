#include <gtest/gtest.h>
#include <filesystem>
#include <fstream>
#include <initializer_list>
#include <memory>
#include <vector>
#include "DiskChunkReader.h"
#include "FaultInjectingChunkReader.h"
#include "SearchEngine.h"
#include "Manager.h"

using namespace fview;

namespace
{
// Helper: write content to a temp file and return its path.
// Use a unique suffix per test to avoid cross-test file conflicts.
std::string tempFilePath(const std::string& content, const std::string& suffix = "")
{
  auto name{std::string("fview_se_") + suffix + ".txt"};
  auto path{std::filesystem::temp_directory_path() / name};
  std::ofstream file(path, std::ios::binary);
  file << content;
  return path.string();
}
}  // namespace

// Test content used across multiple tests:
//
//   "hello world\n"      offset 0,  bytes 12
//   "foo bar baz\n"      offset 12, bytes 12
//   "Hello Again\n"      offset 24, bytes 12
//   "another line\n"     offset 36, bytes 13
//
// Total: 49 bytes

namespace
{

class SearchEngineTests : public ::testing::Test
{
protected:
  SearchEngine _engine{};
  std::string _formatterName{"text"};
  fview::FormatterOptions _options{};
};

}  // namespace

// 1. findNext returns the first matching line's offset.
TEST_F(SearchEngineTests, FindNextReturnsFirstMatch)
{
  // "hello world\n" starts at offset 0
  const std::string content{"hello world\nfoo bar baz\nHello Again\nanother line\n"};
  const std::string path{tempFilePath(content, "next1")};

  const auto result{_engine.findNext(path, _formatterName, _options, 0, "hello", true)};
  ASSERT_TRUE(result.has_value());
  EXPECT_EQ(result->lineOffset, 0U);
}

// 2. findNext with fromFileOffset past first match skips to second match.
TEST_F(SearchEngineTests, FindNextSkipsPastOffset)
{
  // "hello world\n" at offset 0 (12 bytes)
  // "Hello Again\n" at offset 24
  // Start search at offset 12 to skip first line; case-insensitive so "Hello" matches.
  const std::string content{"hello world\nfoo bar baz\nHello Again\nanother line\n"};
  const std::string path{tempFilePath(content, "next2")};

  const auto result{_engine.findNext(path, _formatterName, _options, 12, "hello", false)};
  ASSERT_TRUE(result.has_value());
  // Second "hello" (case-insensitive) is on line starting at offset 24
  EXPECT_EQ(result->lineOffset, 24U);
}

// 3. findNext returns nullopt when query not present.
TEST_F(SearchEngineTests, FindNextReturnsNulloptWhenNotFound)
{
  const std::string content{"hello world\nfoo bar baz\n"};
  const std::string path{tempFilePath(content, "next3")};

  const auto result{_engine.findNext(path, _formatterName, _options, 0, "zzz", true)};
  EXPECT_FALSE(result.has_value());
}

// 4. findNext is case-sensitive when flag=true (uppercase query finds uppercase, not lowercase).
TEST_F(SearchEngineTests, FindNextCaseSensitiveMatchesUppercaseOnly)
{
  // "hello world\n" at offset 0
  // "Hello Again\n" at offset 24
  const std::string content{"hello world\nfoo bar baz\nHello Again\nanother line\n"};
  const std::string path{tempFilePath(content, "next4")};

  // Case-sensitive search for "Hello" should NOT match the lowercase "hello" on line 0.
  const auto result{_engine.findNext(path, _formatterName, _options, 0, "Hello", true)};
  ASSERT_TRUE(result.has_value());
  EXPECT_EQ(result->lineOffset, 24U);  // Matches "Hello Again" at offset 24
}

// 5. findNext is case-insensitive when flag=false.
TEST_F(SearchEngineTests, FindNextCaseInsensitiveMatchesBothCases)
{
  // "hello world\n" at offset 0 should be found when searching for "HELLO" case-insensitively.
  const std::string content{"hello world\nfoo bar baz\nHello Again\nanother line\n"};
  const std::string path{tempFilePath(content, "next5")};

  const auto result{_engine.findNext(path, _formatterName, _options, 0, "HELLO", false)};
  ASSERT_TRUE(result.has_value());
  EXPECT_EQ(result->lineOffset, 0U);  // First match on the very first line
}

// Regression: findNext must find a match located beyond the first Manager chunk
// read from fromFileOffset. findNext() calls manager.start(..., 0, 0) with prefetch
// off, which per Manager::startNextRead() means getNext() drains exactly ONE
// chunk (DEFAULT_CHUNK_SIZE — 4KB in Debug, 4MB in Release) and then stops. A
// match further away than that was silently reported as "not found", which the
// GUI's find-bar then treated as a wrap-around — even with more matches visible
// on screen. Sized off Manager::DEFAULT_CHUNK_SIZE so this fails the same way in
// both Debug and Release configurations rather than only in Debug.
TEST_F(SearchEngineTests, FindNext_MatchBeyondFirstChunk_StillFound)
{
  std::string content{"start\n"};
  while (content.size() < Manager::DEFAULT_CHUNK_SIZE * 2)
  {
    content += "filler line of padding text to grow the file past one chunk\n";
  }
  const uint64_t expectedOffset{content.size()};
  content += "needle-target\n";

  const std::string path{tempFilePath(content, "next_beyond_chunk")};

  const auto result{_engine.findNext(path, _formatterName, _options, 0, "needle-target", false)};
  ASSERT_TRUE(result.has_value());
  EXPECT_EQ(result->lineOffset, expectedOffset);
}

// 6. findPrev returns last match before the given offset.
TEST_F(SearchEngineTests, FindPrevReturnsLastMatchBeforeOffset)
{
  // "hello world\n"  offset 0,  bytes 12
  // "foo bar baz\n"  offset 12, bytes 12
  // "Hello Again\n"  offset 24, bytes 12
  // "another line\n" offset 36, bytes 13
  //
  // Search backward from offset 24 (before "Hello Again") for "hello" case-insensitively.
  // Lines before offset 24: offsets 0 and 12. "hello world" at offset 0 matches.
  const std::string content{"hello world\nfoo bar baz\nHello Again\nanother line\n"};
  const std::string path{tempFilePath(content, "prev1")};

  const auto result{_engine.findPrev(path, _formatterName, _options, 24, "hello", false)};
  ASSERT_TRUE(result.has_value());
  EXPECT_EQ(result->lineOffset, 0U);
}

// 7. findPrev returns nullopt when beforeFileOffset=0.
TEST_F(SearchEngineTests, FindPrevReturnsNulloptWhenOffsetIsZero)
{
  const std::string content{"hello world\nfoo bar baz\n"};
  const std::string path{tempFilePath(content, "prev2")};

  const auto result{_engine.findPrev(path, _formatterName, _options, 0, "hello", true)};
  EXPECT_FALSE(result.has_value());
}

// Every other findPrev test uses a file smaller than one Manager chunk, so the "no match in
// this window - slide it further back and retry" path in SearchEngine::findPrev() was
// never exercised. Places the target at offset 0 and searches backward from EOF in a
// file sized past 2 chunks, forcing at least two window-slides to reach it. Sized off
// Manager::DEFAULT_CHUNK_SIZE so this exercises the same path in Debug and Release.
TEST_F(SearchEngineTests, FindPrev_MatchBeyondFirstWindow_StillFound)
{
  std::string content{"needle-target\n"};
  while (content.size() < Manager::DEFAULT_CHUNK_SIZE * 2)
  {
    content += "filler line of padding text to grow the file past one chunk\n";
  }

  const std::string path{tempFilePath(content, "prev_beyond_window")};

  const auto result{_engine.findPrev(path, _formatterName, _options, content.size(), "needle-target", false)};
  ASSERT_TRUE(result.has_value());
  EXPECT_EQ(result->lineOffset, 0U);
}

// 8. byteStart and byteLength are correct for a known string.
TEST_F(SearchEngineTests, ByteStartAndLengthAreCorrect)
{
  // "foo bar baz\n" at offset 12.
  //  01234567890
  // "bar" starts at byte index 4 within the line text, length 3.
  const std::string content{"hello world\nfoo bar baz\nHello Again\nanother line\n"};
  const std::string path{tempFilePath(content, "next8")};

  const auto result{_engine.findNext(path, _formatterName, _options, 12, "bar", true)};
  ASSERT_TRUE(result.has_value());
  EXPECT_EQ(result->lineOffset, 12U);
  EXPECT_EQ(result->byteStart, 4U);   // "foo " = 4 bytes before "bar"
  EXPECT_EQ(result->byteLength, 3U);  // "bar" = 3 bytes
}

// ============================================================================
// findAll tests
// ============================================================================

// FA-1. Returns all matching lines (and only those lines).
TEST_F(SearchEngineTests, FindAll_ReturnsAllMatchingLines)
{
  // Lines at offsets 0 (12 bytes), 12 (12 bytes), 24 (12 bytes).
  // "hello" appears on lines 0 and 24; line 12 has no match.
  const std::string content{"hello world\nfoo bar baz\nhello again\n"};
  const std::string path{tempFilePath(content, "all1")};

  const auto results{_engine.findAll(path, _formatterName, _options, "hello", true)};
  ASSERT_EQ(results.size(), 2U);
  EXPECT_EQ(results[0].lineOffset, 0U);
  EXPECT_EQ(results[1].lineOffset, 24U);
}

// FA-2. When a line contains the query twice, only one SearchMatch is returned.
TEST_F(SearchEngineTests, FindAll_OnlyOneMatchPerLine)
{
  // "foo foo\n" — "foo" appears twice on the same line.
  const std::string content{"foo foo\n"};
  const std::string path{tempFilePath(content, "all2")};

  const auto results{_engine.findAll(path, _formatterName, _options, "foo", true)};
  ASSERT_EQ(results.size(), 1U);
  EXPECT_EQ(results[0].lineOffset, 0U);
}

// FA-3. Case-sensitive: uppercase query must not match lowercase line.
TEST_F(SearchEngineTests, FindAll_CaseSensitive_NoMatch)
{
  const std::string content{"hello world\n"};
  const std::string path{tempFilePath(content, "all3")};

  const auto results{_engine.findAll(path, _formatterName, _options, "Hello", true)};
  EXPECT_TRUE(results.empty());
}

// FA-4. Case-insensitive: uppercase query matches lowercase line.
TEST_F(SearchEngineTests, FindAll_CaseInsensitive_Matches)
{
  const std::string content{"hello world\n"};
  const std::string path{tempFilePath(content, "all4")};

  const auto results{_engine.findAll(path, _formatterName, _options, "HELLO", false)};
  ASSERT_EQ(results.size(), 1U);
  EXPECT_EQ(results[0].lineOffset, 0U);
}

// FA-5. No match in any line returns an empty vector.
TEST_F(SearchEngineTests, FindAll_NoMatch_ReturnsEmptyVector)
{
  const std::string content{"hello world\nfoo bar baz\n"};
  const std::string path{tempFilePath(content, "all5")};

  const auto results{_engine.findAll(path, _formatterName, _options, "zzz", true)};
  EXPECT_TRUE(results.empty());
}

// FA-6. Non-existent file returns empty vector without crashing.
TEST_F(SearchEngineTests, FindAll_NonExistentFile_ReturnsEmpty)
{
  const auto results{_engine.findAll("Z:\\no\\such\\file.txt", _formatterName, _options, "hello", true)};
  EXPECT_TRUE(results.empty());
}

// Regression: findAll once drained the ENTIRE file
// through one prefetch-enabled getNext(), holding every formatted block in
// memory at once — a 13.5 GB file exhausted an 8 GB machine — and an in-flight
// Mark All was uncancellable (SearchWorker::cancel() joins the worker, freezing
// the GUI until the drain finished). findAll now walks one chunk-window at a
// time like findNext and polls shouldCancel between windows.

// FA-7. Matches spread across several chunks are all found, exactly once each
// (window walk + full re-read of the boundary-cut line, no duplicates from the
// re-formatted overlap). Sized off DEFAULT_CHUNK_SIZE to exercise the window
// stepping in both Debug (4 KB) and Release (4 MB) configurations.
TEST_F(SearchEngineTests, FindAll_MatchesAcrossMultipleChunks_FoundExactlyOnce)
{
  std::string content;
  std::vector<uint64_t> expected;
  size_t counter{0};
  while (content.size() < Manager::DEFAULT_CHUNK_SIZE * 3)
  {
    if (counter % 50 == 0)
    {
      expected.push_back(content.size());
      content += "needle line " + std::to_string(counter) + "\n";
    }
    else
    {
      content += "filler line of padding text to grow the file past chunks\n";
    }
    ++counter;
  }
  const std::string path{tempFilePath(content, "all_multi_chunk")};

  const auto results{_engine.findAll(path, _formatterName, _options, "needle", true)};
  ASSERT_EQ(results.size(), expected.size());
  for (size_t i{0}; i < expected.size(); ++i)
  {
    EXPECT_EQ(results[i].lineOffset, expected[i]) << "match index " << i;
  }
}

// FA-8. shouldCancel is polled per chunk-window, so a cancel raised mid-scan
// stops the walk promptly and returns empty (partial results would bookmark a
// random subset of the file). The call count doubles as proof the scan is
// windowed: the old single-drain implementation could poll at most once.
TEST_F(SearchEngineTests, FindAll_CancelledMidScan_ReturnsEmpty)
{
  std::string content;
  while (content.size() < Manager::DEFAULT_CHUNK_SIZE * 3)
  {
    content += "needle in every chunk, plenty of padding text around it\n";
  }
  const std::string path{tempFilePath(content, "all_cancel")};

  int polls{0};
  const auto cancelAfterFirstWindow{[&polls] { return 1 < ++polls; }};

  const auto results{_engine.findAll(path, _formatterName, _options, "needle", true,
                                    cancelAfterFirstWindow)};
  EXPECT_TRUE(results.empty());
  EXPECT_LT(1, polls);
}

// FA-9 / FP: findNext and findPrev poll shouldCancel between chunk-windows the
// same way findAll does — without it, a no-match scan over a huge file cannot
// be interrupted and SearchWorker::cancel()'s join freezes the GUI thread.
TEST_F(SearchEngineTests, FindNext_CancelledMidScan_ReturnsNullopt)
{
  std::string content;
  while (content.size() < Manager::DEFAULT_CHUNK_SIZE * 3)
  {
    content += "filler line of padding text with no match anywhere here\n";
  }
  const std::string path{tempFilePath(content, "next_cancel")};

  int polls{0};
  const auto cancelAfterFirstWindow{[&polls] { return 1 < ++polls; }};

  const auto result{_engine.findNext(path, _formatterName, _options, 0, "needle", true,
                                    cancelAfterFirstWindow)};
  EXPECT_FALSE(result.has_value());
  EXPECT_LT(1, polls);
}

TEST_F(SearchEngineTests, FindPrev_CancelledMidScan_ReturnsNullopt)
{
  std::string content;
  while (content.size() < Manager::DEFAULT_CHUNK_SIZE * 3)
  {
    content += "filler line of padding text with no match anywhere here\n";
  }
  const std::string path{tempFilePath(content, "prev_cancel")};

  int polls{0};
  const auto cancelAfterFirstWindow{[&polls] { return 1 < ++polls; }};

  const auto result{_engine.findPrev(path, _formatterName, _options, content.size(), "needle",
                                    true, cancelAfterFirstWindow)};
  EXPECT_FALSE(result.has_value());
  EXPECT_LT(1, polls);
}

// Boundary-straddle regressions: a match whose bytes
// span a chunk-window boundary must still be found. findNext used to search the
// boundary-cut fragment and restart at the fragment END (the straddle point),
// so neither window ever saw the match whole. findPrev's backward windows slid
// by raw chunkSize, splitting the straddling line into two fragments.

namespace
{
// Builds content where `needle` straddles the byte offset `boundary` inside one
// line, preceded by filler lines. Returns the straddling line's start offset.
uint64_t buildStraddleContent(std::string& content, uint64_t boundary,
                                     const std::string& needle)
{
  while (content.size() + 120 < boundary)
  {
    content += "filler line of padding text to grow the file toward the boundary\n";
  }
  const uint64_t lineStart{content.size()};
  // Pad so the needle's midpoint lands exactly on the boundary.
  while (content.size() + needle.size() / 2 < boundary)
  {
    content += 'x';
  }
  content += needle;
  content += "-tail-padding-so-the-line-continues-past-the-boundary\n";
  return lineStart;
}
}  // namespace

TEST_F(SearchEngineTests, FindNext_MatchStraddlingChunkBoundary_StillFound)
{
  std::string content;
  const std::string needle{"straddle-needle-target"};
  const uint64_t lineStart{
    buildStraddleContent(content, Manager::DEFAULT_CHUNK_SIZE, needle)};
  content += "trailer line so the straddling line is not the end of file\n";
  const std::string path{tempFilePath(content, "next_straddle")};

  const auto result{_engine.findNext(path, _formatterName, _options, 0, needle, true)};
  ASSERT_TRUE(result.has_value());
  EXPECT_EQ(result->lineOffset, lineStart);
}

TEST_F(SearchEngineTests, FindPrev_MatchStraddlingWindowBoundary_StillFound)
{
  // findPrev's first backward window is [size - CHUNK, size). Build the file to
  // exactly 2*CHUNK so that window boundary is CHUNK, with the needle planted
  // across it — the file size must be exact or the boundary drifts off the
  // needle and the test stops testing the straddle.
  std::string content;
  const std::string needle{"straddle-needle-target"};
  const uint64_t lineStart{
    buildStraddleContent(content, Manager::DEFAULT_CHUNK_SIZE, needle)};
  const uint64_t targetSize{Manager::DEFAULT_CHUNK_SIZE * 2};
  while (content.size() + 60 < targetSize)
  {
    content += "zfiller line of padding text after the straddling line xy\n";
  }
  while (content.size() + 1 < targetSize)
  {
    content += 'z';
  }
  content += '\n';
  ASSERT_EQ(content.size(), targetSize);
  const std::string path{tempFilePath(content, "prev_straddle")};

  const auto result{_engine.findPrev(path, _formatterName, _options, content.size(), needle, true)};
  ASSERT_TRUE(result.has_value());
  EXPECT_EQ(result->lineOffset, lineStart);
}

// 9. Non-existent file returns nullopt without crashing.
TEST_F(SearchEngineTests, FindNext_NonExistentFile_ReturnsNullopt)
{
  const auto result{_engine.findNext("Z:\\no\\such\\file.txt", _formatterName, _options, 0, "hello", true)};
  EXPECT_FALSE(result.has_value());
}

TEST_F(SearchEngineTests, FindPrev_NonExistentFile_ReturnsNullopt)
{
  const auto result{_engine.findPrev("Z:\\no\\such\\file.txt", _formatterName, _options, 100, "hello", true)};
  EXPECT_FALSE(result.has_value());
}

// 10. Match on the last line of the file is found.
TEST_F(SearchEngineTests, FindNext_MatchOnLastLine)
{
  // "no match\n" = 9 bytes; two of them → "keyword\n" at offset 18.
  const std::string content{"no match\nno match\nkeyword\n"};
  const std::string path{tempFilePath(content, "lastline")};

  const auto result{_engine.findNext(path, _formatterName, _options, 0, "keyword", true)};
  ASSERT_TRUE(result.has_value());
  EXPECT_EQ(result->lineOffset, 18U);
}

// 11. findPrev returns the LAST (most recent) match before beforeFileOffset,
//     not the first one.
TEST_F(SearchEngineTests, FindPrev_MultipleMatches_ReturnsLastBeforeOffset)
{
  // "hello\n" = 6 bytes; three lines at offsets 0, 6, 12.
  // Searching before offset 12 → only offsets 0 and 6 qualify; result = 6.
  const std::string content{"hello\nhello\nhello\n"};
  const std::string path{tempFilePath(content, "prevlast")};

  const auto result{_engine.findPrev(path, _formatterName, _options, 12, "hello", true)};
  ASSERT_TRUE(result.has_value());
  EXPECT_EQ(result->lineOffset, 6U);
}

// 12. wcharStart and wcharLength equal byteStart and byteLength for ASCII content.
TEST_F(SearchEngineTests, WcharOffsets_AsciiContent_MatchByteOffsets)
{
  // "foo bar\n": "bar" at byteStart=4, byteLength=3.
  const std::string content{"foo bar\n"};
  const std::string path{tempFilePath(content, "wchar_ascii")};

  const auto result{_engine.findNext(path, _formatterName, _options, 0, "bar", true)};
  ASSERT_TRUE(result.has_value());
  EXPECT_EQ(result->byteStart,    4U);
  EXPECT_EQ(result->byteLength,   3U);
  EXPECT_EQ(result->wcharStart,   4U);  // ASCII: 1 byte = 1 code unit
  EXPECT_EQ(result->wcharLength,  3U);
}

// 13. A 2-byte UTF-8 sequence (é = U+00E9) before the match makes wcharStart
//     differ from byteStart.  "é" is 2 bytes but 1 UTF-16 code unit.
//     Line: "éfoo\n" — "foo" at byteStart=2, wcharStart=1.
TEST_F(SearchEngineTests, WcharOffsets_MultibyteBeforeMatch_StartsAreDifferent)
{
  const std::string content{"\xC3\xA9" "foo\n"};  // éfoo\n
  const std::string path{tempFilePath(content, "wchar_pre")};

  const auto result{_engine.findNext(path, _formatterName, _options, 0, "foo", true)};
  ASSERT_TRUE(result.has_value());
  EXPECT_EQ(result->byteStart,   2U);   // é occupies 2 bytes
  EXPECT_EQ(result->byteLength,  3U);
  EXPECT_EQ(result->wcharStart,  1U);   // é occupies 1 UTF-16 code unit
  EXPECT_EQ(result->wcharLength, 3U);
}

// 14. A 2-byte UTF-8 match (é) has wcharLength=1 but byteLength=2.
//     Line: "café\n" — "é" at byteStart=3, byteLength=2, wcharStart=3, wcharLength=1.
TEST_F(SearchEngineTests, WcharOffsets_MultibyteMatch_LengthsDiffer)
{
  const std::string content{"caf\xC3\xA9\n"};  // café\n
  const std::string path{tempFilePath(content, "wchar_len")};

  const auto result{_engine.findNext(path, _formatterName, _options, 0, "\xC3\xA9", true)};
  ASSERT_TRUE(result.has_value());
  EXPECT_EQ(result->byteStart,   3U);
  EXPECT_EQ(result->byteLength,  2U);
  EXPECT_EQ(result->wcharStart,  3U);   // c, a, f → 3 code units before é
  EXPECT_EQ(result->wcharLength, 1U);   // é = 1 UTF-16 code unit
}

// ---------------------------------------------------------------------------
// Read errors: a search skips
// a failed read, counts it, and tries the next chunk -- so a match past a bad spot is
// still found, and the tally says what was skipped on the way.
// ---------------------------------------------------------------------------

namespace
{

class SearchReadErrorTests : public SearchEngineTests
{
protected:
  static constexpr uint64_t CHUNK{Manager::DEFAULT_CHUNK_SIZE};

  /// Six chunks of filler with "needle" lines at the given chunk positions (in chunks,
  /// e.g. 0.5 = halfway through the first). @returns the needles' line offsets.
  std::vector<uint64_t> writeFile(std::initializer_list<double> needlesAtChunk, const std::string& suffix)
  {
    std::string content;
    std::vector<uint64_t> needles;
    auto next{needlesAtChunk.begin()};
    while (content.size() < 6 * CHUNK)
    {
      if (next != needlesAtChunk.end() && static_cast<double>(CHUNK) * *next <= static_cast<double>(content.size()))
      {
        needles.push_back(content.size());
        content += "needle here\n";
        ++next;
      }
      else
      {
        content += "filler line of padding text to grow the file past chunks\n";
      }
    }
    _path = tempFilePath(content, suffix);
    _fileSize = content.size();
    return needles;
  }

  /// An engine whose reads fail wherever they cover one of @p faults.
  static SearchEngine faulting(const std::vector<uint64_t>& faults)
  {
    return SearchEngine{[faults](const std::string&) -> std::unique_ptr<ChunkReader>
                        {
                          return std::make_unique<FaultInjectingChunkReader>(
                            std::make_unique<DiskChunkReader>(), faults);
                        }};
  }

  std::string _path{};
  uint64_t _fileSize{0};
};

}  // namespace

TEST_F(SearchReadErrorTests, FindNext_MatchPastAReadError_IsFound_ErrorCounted)
{
  const auto needles{writeFile({4.5}, "err_next")};
  ASSERT_EQ(1U, needles.size());
  const SearchEngine engine{faulting({3 * CHUNK / 2})};

  ReadErrorTally errors{};
  const auto match{engine.findNext(_path, _formatterName, _options, 0, "needle", true, {}, &errors)};
  ASSERT_TRUE(match.has_value()) << "the search must carry on past the failed read";
  EXPECT_EQ(needles.front(), match->lineOffset);
  EXPECT_EQ(1U, errors.count);
  EXPECT_LE(errors.first.start, 3 * CHUNK / 2);
  EXPECT_LT(3 * CHUNK / 2, errors.first.next);
}

TEST_F(SearchReadErrorTests, FindNext_NoMatch_EveryErrorToTheEndCounted)
{
  writeFile({}, "err_next_none");
  const SearchEngine engine{faulting({CHUNK / 2, 7 * CHUNK / 2})};

  ReadErrorTally errors{};
  EXPECT_FALSE(engine.findNext(_path, _formatterName, _options, 0, "needle", true, {}, &errors));
  EXPECT_EQ(2U, errors.count) << "not found means the whole file was tried";
}

TEST_F(SearchReadErrorTests, FindNext_MatchBeforeTheError_LeavesItUnmet)
{
  writeFile({0.2}, "err_next_before");
  const SearchEngine engine{faulting({7 * CHUNK / 2})};

  ReadErrorTally errors{};
  EXPECT_TRUE(engine.findNext(_path, _formatterName, _options, 0, "needle", true, {}, &errors));
  EXPECT_FALSE(errors.any());
}

TEST_F(SearchReadErrorTests, FindPrev_MatchBeforeAReadError_IsFound_ErrorCounted)
{
  const auto needles{writeFile({0.5}, "err_prev")};
  ASSERT_EQ(1U, needles.size());
  const SearchEngine engine{faulting({7 * CHUNK / 2})};

  ReadErrorTally errors{};
  const auto match{engine.findPrev(_path, _formatterName, _options, _fileSize, "needle", true, {}, &errors)};
  ASSERT_TRUE(match.has_value()) << "the search must carry on back past the failed read";
  EXPECT_EQ(needles.front(), match->lineOffset);
  EXPECT_EQ(1U, errors.count);
  EXPECT_LE(errors.first.start, 7 * CHUNK / 2);
  EXPECT_LT(7 * CHUNK / 2, errors.first.next);
}

TEST_F(SearchReadErrorTests, FindAll_MatchesOnBothSidesOfAReadError_AllFound_ErrorCounted)
{
  const auto needles{writeFile({0.5, 1.5, 4.5}, "err_all")};
  ASSERT_EQ(3U, needles.size());
  // Fail the read covering the middle needle: it is lost, the others are found.
  const SearchEngine engine{faulting({needles[1]})};

  ReadErrorTally errors{};
  const auto results{engine.findAll(_path, _formatterName, _options, "needle", true, {}, &errors)};
  ASSERT_EQ(2U, results.size());
  EXPECT_EQ(needles[0], results[0].lineOffset);
  EXPECT_EQ(needles[2], results[1].lineOffset);
  EXPECT_EQ(1U, errors.count);
}

// The Find bar's percentage: each walk reports, once per
// chunk-window, how far it has come through the range it walks -- never past it, never back.
TEST_F(SearchEngineTests, Progress_ReportsTheRangeWalked_OncePerWindow)
{
  std::string content{};
  while (content.size() < 3 * fview::Manager::DEFAULT_CHUNK_SIZE)
  {
    content += "a line of text that does not match\n";
  }
  const std::string path{tempFilePath(content, "progress")};
  const uint64_t size{content.size()};

  auto check{[](const std::vector<std::pair<uint64_t, uint64_t>>& reports, uint64_t total)
  {
    ASSERT_LE(3U, reports.size()) << "one per window, and the file is three windows";
    uint64_t last{0};
    for (const auto& [done, reportedTotal] : reports)
    {
      EXPECT_EQ(total, reportedTotal);
      EXPECT_LE(last, done);
      EXPECT_LE(done, total);
      last = done;
    }
  }};

  const fview::SearchEngine engine;
  std::vector<std::pair<uint64_t, uint64_t>> reports{};
  const auto record{[&reports](uint64_t done, uint64_t total) { reports.emplace_back(done, total); }};

  (void)engine.findAll(path, "text", {}, "zebra", true, {}, nullptr, record);
  check(reports, size);

  reports.clear();
  const uint64_t from{size / 3};
  (void)engine.findNext(path, "text", {}, from, "zebra", true, {}, nullptr, record);
  check(reports, size - from);

  reports.clear();
  (void)engine.findPrev(path, "text", {}, size, "zebra", true, {}, nullptr, record);
  check(reports, size);
}
