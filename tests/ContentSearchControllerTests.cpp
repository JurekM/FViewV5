// ContentSearchControllerTests.cpp
// Typed tests for fview::ContentSearchControllerT<CharT> (common/ContentSearchControllerT.h)
// running against BOTH instantiations (UTF-8 char, UTF-16 wchar_t) — proof that the
// find/wrap/status policy the Windows GUI and the Qt GUI share is actually identical
// for both platforms, not just an assertion in a comment. Covers the F3/Shift+F3
// start-offset policy (wrap arming/consumption, "you are here" anchoring,
// step-past-active-match), result adoption, and status text. The async execution
// path (SearchWorker) is not exercised here.
//
// makeHighlights() stays platform-specific (see ContentSearchControllerT.h) and is
// covered separately below, using the concrete Windows ContentSearchController —
// Win32-free, so it runs on Linux CI too, same as before.

#include <gtest/gtest.h>
#include <filesystem>
#include <fstream>
#include <string>
#include <type_traits>
#include <chrono>
#include <condition_variable>
#include <mutex>
#include <utility>
#include "../guiwin32/ContentSearchController.h"
#include "TextConvert.h"

namespace
{
fview::FindOutcome* heapMatch(uint64_t lineOffset, uint64_t lineEnd, size_t wcharStart, size_t len)
{
  fview::SearchMatch match{};
  match.lineOffset = lineOffset;
  match.lineEnd = lineEnd;
  match.wcharStart = wcharStart;
  match.wcharLength = len;
  // NOLINTNEXTLINE(cppcoreguidelines-owning-memory): the payload protocol is a raw pointer
  return new fview::FindOutcome{.match = match, .readErrors = {}};
}

/// @brief Widen an ASCII literal to the suite's character type.
template <typename CharT>
std::basic_string<CharT> widen(std::string_view ascii)
{
  return std::basic_string<CharT>(ascii.begin(), ascii.end());
}

/// @brief Swallows worker notifications. Must outlive the controller it is
///        passed to — ~SearchWorker cancels and joins the in-flight search.
class NullNotifier : public fview::WorkerNotifier
{
public:
  void notify(fview::NotifyEvent event, uint64_t /*first*/, uint64_t /*second*/,
              void* payload) override
  {
    if (event == fview::NotifyEvent::FindAllResult)
    {
      // NOLINTNEXTLINE(cppcoreguidelines-owning-memory): the payload protocol is a raw pointer
      delete static_cast<fview::FindAllOutcome*>(payload);
    }
    else if (event == fview::NotifyEvent::FindResult || event == fview::NotifyEvent::FindNotFound)
    {
      // NOLINTNEXTLINE(cppcoreguidelines-owning-memory): the payload protocol is a raw pointer
      delete static_cast<fview::FindOutcome*>(payload);
    }
  }
};

std::string tempFilePath(const std::string& content, const std::string& suffix)
{
  const auto path{std::filesystem::temp_directory_path() /
                  (std::string("fview_csc_") + suffix + ".txt")};
  std::ofstream file(path, std::ios::binary);
  file << content;
  return path.string();
}

template <typename CharT>
class ContentSearchControllerTypedTests : public ::testing::Test
{
};

using SearchCharTypes = ::testing::Types<char, wchar_t>;
TYPED_TEST_SUITE(ContentSearchControllerTypedTests, SearchCharTypes);
}  // namespace

// With no position known, the search starts from the top of the viewport.
TYPED_TEST(ContentSearchControllerTypedTests, NextFrom_NoAnchor_UsesTopOffset)
{
  fview::ContentSearchControllerT<TypeParam> search;
  EXPECT_EQ(search.computeNextFrom(false, std::nullopt, 480U), 480U);
}

// With a "you are here" line, the search starts from that line inclusive.
TYPED_TEST(ContentSearchControllerTypedTests, NextFrom_CurrentLine_Inclusive)
{
  fview::ContentSearchControllerT<TypeParam> search;
  EXPECT_EQ(search.computeNextFrom(false, uint64_t{96}, 480U), 96U);
}

// Repeating the same query while standing on the active match steps past it,
// so F3 advances instead of re-finding the same hit. A *different* query
// anchors on the current line inclusively instead.
TYPED_TEST(ContentSearchControllerTypedTests, NextFrom_SameQueryOnActiveMatch_StepsPastIt)
{
  fview::ContentSearchControllerT<TypeParam> search;
  // onFindResult records the match state even when no query is active
  // (mirrors the original ContentWindow behavior; adoption for scrolling is
  // what the missing-query guard suppresses).
  auto adopted{search.onFindResult(heapMatch(96, 112, 0, 4))};
  ASSERT_FALSE(adopted.has_value());

  EXPECT_EQ(search.computeNextFrom(true, uint64_t{96}, 0U), 112U);   // step past match
  EXPECT_EQ(search.computeNextFrom(false, uint64_t{96}, 0U), 96U);   // new query: inclusive
  EXPECT_EQ(search.computeNextFrom(true, uint64_t{32}, 0U), 32U);    // standing elsewhere: inclusive
}

// One "not found" arms wrap; the next find fires from the file start and the
// arming is consumed (the find after that anchors normally again).
TYPED_TEST(ContentSearchControllerTypedTests, NextFrom_WrapArmed_FiresFromFileStart_Once)
{
  fview::ContentSearchControllerT<TypeParam> search;
  search.onNotFound();
  EXPECT_EQ(search.computeNextFrom(true, uint64_t{96}, 480U), 0U);   // wrap consumed
  EXPECT_EQ(search.computeNextFrom(true, uint64_t{96}, 480U), 96U);  // back to anchor
}

// findPrev wrap fires from past-EOF so the whole file is scanned backward.
TYPED_TEST(ContentSearchControllerTypedTests, PrevBefore_WrapArmed_FiresFromFileEnd_Once)
{
  fview::ContentSearchControllerT<TypeParam> search;
  search.onNotFound();
  EXPECT_EQ(search.computePrevBefore(true, uint64_t{96}, 480U), UINT64_MAX);
  EXPECT_EQ(search.computePrevBefore(true, uint64_t{96}, 480U), 96U);
}

// A click dismisses a pending wrap: the user deliberately repositioned.
TYPED_TEST(ContentSearchControllerTypedTests, DismissWrap_CancelsArmedWrap)
{
  fview::ContentSearchControllerT<TypeParam> search;
  search.onNotFound();
  search.dismissWrap();
  EXPECT_EQ(search.computeNextFrom(true, uint64_t{96}, 480U), 96U);
}

// Status reflects the query/match lifecycle; cancel resets everything.
TYPED_TEST(ContentSearchControllerTypedTests, Status_EmptyUntilQuery_CancelResets)
{
  fview::ContentSearchControllerT<TypeParam> search;
  EXPECT_TRUE(search.getStatus().empty());

  // A stale find result without an active query must not be adopted
  auto adopted{search.onFindResult(heapMatch(0, 16, 0, 4))};
  EXPECT_FALSE(adopted.has_value());
  EXPECT_TRUE(search.getStatus().empty());

  search.cancel();
  EXPECT_TRUE(search.getStatus().empty());
  EXPECT_FALSE(search.activeMatch().has_value());
}

// Mark All must record the query and case flag it dispatched, exactly as
// findNext() does. Both GUIs' makeHighlights() open with "no query, no
// highlights", so a Mark All with no prior Find Next used to bookmark the
// matching lines while highlighting none of the matched words.
TYPED_TEST(ContentSearchControllerTypedTests, BookmarkAll_RecordsQueryAndCaseFlag)
{
  // Declared before the controller so it outlives the search ~SearchWorker joins.
  NullNotifier notifier;
  const std::string path{tempFilePath("alpha beta alpha\ngamma\n", "markall")};

  fview::ContentSearchControllerT<TypeParam> search;
  search.bookmarkAll(notifier, widen<TypeParam>(path), "text", {}, widen<TypeParam>("alpha"), true);

  EXPECT_EQ(search.query(), "alpha");
  EXPECT_TRUE(search.caseSensitive());
}

// The read errors a search skipped travel back in its outcome and are kept until the
// next search starts.
namespace
{
fview::ReadErrorTally tally(size_t count)
{
  fview::ReadErrorTally errors{};
  for (size_t i{0}; i < count; ++i)
  {
    errors.add({.start = 4096 * (i + 1), .next = 4096 * (i + 2)});
  }
  return errors;
}

fview::SearchMatch match(uint64_t lineOffset)
{
  fview::SearchMatch match{};
  match.lineOffset = lineOffset;
  match.lineEnd = lineOffset + 16;
  return match;
}
}  // namespace

TYPED_TEST(ContentSearchControllerTypedTests, Outcomes_CarryTheirReadErrors_UntilTheNextSearch)
{
  NullNotifier notifier;
  const std::string path{tempFilePath("alpha\n", "outcomes")};
  fview::ContentSearchControllerT<TypeParam> search;
  search.bookmarkAll(notifier, widen<TypeParam>(path), "text", {}, widen<TypeParam>("alpha"), true);

  // Mark All bookmarks its matches itself and says how many were new.
  fview::Bookmarks bookmarks;
  EXPECT_EQ(2U, search.onFindAllResult(new fview::FindAllOutcome{{match(0), match(32)}, tally(3)},
                                       bookmarks));
  EXPECT_EQ(2U, bookmarks.count());
  EXPECT_EQ(3U, search.readErrors().count);

  EXPECT_TRUE(search.onFindResult(new fview::FindOutcome{match(64), tally(1)}).has_value());
  EXPECT_EQ(1U, search.readErrors().count);

  search.onNotFound(new fview::FindOutcome{.match = std::nullopt, .readErrors = tally(2)});
  EXPECT_EQ(2U, search.readErrors().count);

  search.onNotFound();  // no payload: no errors known
  EXPECT_FALSE(search.readErrors().any());

  search.onNotFound(new fview::FindOutcome{.match = std::nullopt, .readErrors = tally(2)});
  search.cancel();
  EXPECT_FALSE(search.readErrors().any()) << "cancel forgets the last outcome";
}

namespace
{
template <typename CharT>
std::string utf8(const std::basic_string<CharT>& text)
{
  if constexpr (std::is_same_v<CharT, char>)
  {
    return text;
  }
  else
  {
    return fview::wideToUtf8(text);
  }
}
}  // namespace

// Through both instantiations: the Find bar says what the last search came to and what it skipped.
TYPED_TEST(ContentSearchControllerTypedTests, Status_SaysWhatTheSearchCameToAndWhatItSkipped)
{
  NullNotifier notifier;
  const std::string path{tempFilePath("alpha\n", "status_errors")};
  fview::ContentSearchControllerT<TypeParam> search;
  search.bookmarkAll(notifier, widen<TypeParam>(path), "text", {}, widen<TypeParam>("alpha"), true);

  fview::Bookmarks bookmarks;
  (void)search.onFindAllResult(new fview::FindAllOutcome{.matches = {match(0), match(32)},
                                                         .readErrors = {}}, bookmarks);
  EXPECT_EQ("2 matches, 2 newly marked", utf8(search.getStatus()));
  (void)search.onFindAllResult(new fview::FindAllOutcome{.matches = {match(0)},
                                                         .readErrors = tally(1)}, bookmarks);
  EXPECT_EQ("1 match, 0 newly marked \xE2\x80\x94 1 read error at 4.0 KB\xE2\x80\x93" "8.0 KB",
            utf8(search.getStatus()))
    << "the same line again: already marked, so nothing is new";
  (void)search.onFindAllResult(new fview::FindAllOutcome{.matches = {},
                                                         .readErrors = {}}, bookmarks);
  EXPECT_EQ("0 matches", utf8(search.getStatus()));

  // Counts read with commas between thousands.
  search.bookmarkAll(notifier, widen<TypeParam>(path), "text", {}, widen<TypeParam>("alpha"), true);
  std::vector<fview::SearchMatch> many{};
  for (uint64_t i{0}; i < 1234; ++i)
  {
    many.push_back(match(1000 + i * 100));
  }
  (void)search.onFindAllResult(new fview::FindAllOutcome{.matches = std::move(many),
                                                         .readErrors = {}}, bookmarks);
  EXPECT_EQ("1,234 matches, 1,234 newly marked", utf8(search.getStatus()));

  (void)search.onFindResult(new fview::FindOutcome{.match = match(64), .readErrors = tally(2)});
  EXPECT_EQ("Found \xE2\x80\x94 skipped 2 read errors, first at 4.0 KB\xE2\x80\x93" "8.0 KB",
            utf8(search.getStatus()));
  (void)search.onFindResult(new fview::FindOutcome{.match = match(64), .readErrors = {}});
  EXPECT_EQ("Found", utf8(search.getStatus()));

  search.onNotFound(new fview::FindOutcome{.match = std::nullopt, .readErrors = tally(9)});
  EXPECT_EQ("Not found \xE2\x80\x94 9 read errors, first at 4.0 KB\xE2\x80\x93" "8.0 KB",
            utf8(search.getStatus()))
    << "not found, though the previous match is still highlighted";
  search.onNotFound(new fview::FindOutcome{.match = std::nullopt, .readErrors = {}});
  EXPECT_EQ("Not found", utf8(search.getStatus()));
}

// A result arriving after cancel (no query) is stale: its errors are not adopted either.
TYPED_TEST(ContentSearchControllerTypedTests, StaleOutcome_ErrorsNotAdopted)
{
  fview::ContentSearchControllerT<TypeParam> search;
  EXPECT_FALSE(search.onFindResult(new fview::FindOutcome{match(0), tally(1)}).has_value());
  search.onNotFound(new fview::FindOutcome{.match = std::nullopt, .readErrors = tally(1)});
  fview::Bookmarks bookmarks;
  EXPECT_EQ(0U, search.onFindAllResult(new fview::FindAllOutcome{{match(0)}, tally(1)}, bookmarks));
  EXPECT_EQ(0U, bookmarks.count()) << "a stale Mark All marks nothing";
  EXPECT_FALSE(search.readErrors().any());
}

// ---------------------------------------------------------------------------
// makeHighlights() — platform-specific (see ContentSearchControllerT.h), so
// this is not part of the typed suite above. Covered here via the concrete
// Windows ContentSearchController, which is Win32-free and runs on Linux CI.

namespace
{
FormattedBlockWidePtr makeBlock(uint64_t startOffset, const std::vector<std::wstring>& lines)
{
  auto block{std::make_shared<FormattedBlockWide>()};

  uint64_t offset{startOffset};
  for (const auto& text : lines)
  {
    LineDescriptorWide desc{};
    desc.fileOffset = offset;
    desc.fileBytes = text.size() + 1;
    desc.bufferOffset = block->textBuffer.size();
    desc.lineLength = text.size();

    block->textBuffer.append(text);
    block->textBuffer.push_back(L'\0');
    block->lines.push_back(desc);

    offset += desc.fileBytes;
  }

  return block;
}
}  // namespace

// makeHighlights finds every occurrence in cached lines; with no query it
// returns nothing.
TEST(ContentSearchControllerTests, MakeHighlights_NoQuery_Empty)
{
  LineCache cache;
  cache.addBlock(makeBlock(0, {L"alpha beta alpha", L"gamma"}));

  const ContentSearchController search;
  EXPECT_TRUE(search.makeHighlights(cache).empty());
}

// An error line stands for bytes that could not be read, and Find skips it. A highlight on
// its text marked a place F3 never lands.
TEST(ContentSearchControllerTests, MakeHighlights_SkipsErrorLines)
{
  NullNotifier notifier;
  const std::string path{tempFilePath("read\n", "errorline")};
  ContentSearchController search;
  // bookmarkAll() records the query without needing its result, which is all this needs.
  search.bookmarkAll(notifier, fview::utf8ToWide(path), "text", {}, L"read", false);

  auto block{makeBlock(0, {L"read this", L"Read error at 7.7 KB-11.7 KB (4.0 KB): failed"})};
  block->lines[1].isErrorMessage = true;
  LineCache cache;
  cache.addBlock(block);

  const std::vector<fview::MatchHighlight> highlights{search.makeHighlights(cache)};
  ASSERT_EQ(highlights.size(), 1U);
  EXPECT_EQ(highlights.front().lineOffset, 0U);
}

// The Find bar shows a search
// running, its percentage, and Stop -- which keeps the query and says so.
TYPED_TEST(ContentSearchControllerTypedTests, RunningProgressAndStop)
{
  NullNotifier notifier;
  const std::string path{tempFilePath("alpha\nbeta\n", "running")};
  fview::ContentSearchControllerT<TypeParam> search;
  EXPECT_FALSE(search.isRunning());
  search.onFindProgress(1, 2);
  EXPECT_TRUE(search.progressText().empty()) << "no search, no percentage";

  search.findNext(notifier, widen<TypeParam>(path), "text", {}, widen<TypeParam>("zeta"), true,
                  std::nullopt, 0);
  EXPECT_TRUE(search.isRunning());
  EXPECT_TRUE(search.progressText().empty()) << "nothing until the first notice";
  search.onFindProgress(42, 100);
  EXPECT_EQ("42%", utf8(search.progressText()));
  search.onFindProgress(200, 100);
  EXPECT_EQ("100%", utf8(search.progressText())) << "a file that grew does not pass 100%";

  search.stop();
  EXPECT_FALSE(search.isRunning());
  EXPECT_TRUE(search.progressText().empty());
  EXPECT_EQ("Search stopped", utf8(search.getStatus()));
  EXPECT_EQ("zeta", search.query()) << "the query stays, to be edited and run again";

  // The stopped search's result may already be queued: it is not an answer.
  EXPECT_FALSE(search.onFindResult(new fview::FindOutcome{match(0), {}}).has_value());
  EXPECT_EQ("Search stopped", utf8(search.getStatus()));

  // The next search's result is.
  search.findNext(notifier, widen<TypeParam>(path), "text", {}, widen<TypeParam>("zeta"), true,
                  std::nullopt, 0);
  EXPECT_TRUE(search.onFindResult(new fview::FindOutcome{match(0), {}}).has_value());
  EXPECT_FALSE(search.isRunning());
  EXPECT_EQ("Found", utf8(search.getStatus()));
}

namespace
{
/// @brief Catches the one StartResolved payload a resolveStart() posts, for the test to adopt.
class StartCatcher : public fview::WorkerNotifier
{
public:
  void notify(fview::NotifyEvent event, uint64_t /*first*/, uint64_t /*second*/,
              void* payload) override
  {
    if (event == fview::NotifyEvent::StartResolved)
    {
      const std::lock_guard lock{_mutex};
      _outcome = static_cast<fview::StartOutcome*>(payload);
      _arrived.notify_all();
    }
  }

  fview::StartOutcome* wait()
  {
    std::unique_lock lock{_mutex};
    _arrived.wait_for(lock, std::chrono::seconds{10}, [this] { return _outcome != nullptr; });
    return std::exchange(_outcome, nullptr);
  }

private:
  std::mutex _mutex{};
  std::condition_variable _arrived{};
  fview::StartOutcome* _outcome{nullptr};
};
}  // namespace

// The command line's start in the viewer: the same resolution
// as fviewcli's, adopted as a Find's would be -- the query, the active match, the status.
TYPED_TEST(ContentSearchControllerTypedTests, ResolveStart_LandsAsFviewcliDoes_AndAdoptsTheFind)
{
  // Each line 6 bytes: "line0\n" at 0, "line1\n" at 6, ...
  std::string content{};
  for (int i{0}; i < 10; ++i)
  {
    content += "line" + std::to_string(i) + "\n";
  }
  const std::string path{tempFilePath(content, "start")};
  const auto file{widen<TypeParam>(path)};
  StartCatcher catcher{};
  fview::ContentSearchControllerT<TypeParam> search;

  // --line 3 --find LINE7 --before 2: from line 3 (offset 12) on to line7 (42), then 2 up (30).
  fview::ExportRange range{};
  range.line = 3;
  range.find = "LINE7";
  range.before = 2;
  search.resolveStart(catcher, file, "text", {}, range);
  EXPECT_TRUE(search.isRunning()) << "with --find it is a search: the Find bar shows Stop";
  auto outcome{search.onStartResolved(catcher.wait())};
  ASSERT_TRUE(outcome.has_value());
  EXPECT_EQ(30U, outcome->start);
  ASSERT_TRUE(outcome->match.has_value());
  EXPECT_EQ(42U, outcome->match->lineOffset);
  EXPECT_FALSE(search.isRunning());
  EXPECT_EQ("LINE7", search.query());
  ASSERT_TRUE(search.activeMatch().has_value());
  EXPECT_EQ(widen<TypeParam>("Found"), search.getStatus());

  // Past the end: the view stays at the top and the status line says why, in fviewcli's words.
  range = {};
  range.line = 99;
  search.resolveStart(catcher, file, "text", {}, range);
  outcome = search.onStartResolved(catcher.wait());
  ASSERT_TRUE(outcome.has_value());
  EXPECT_EQ(0U, outcome->start);
  EXPECT_EQ(widen<TypeParam>("line 99 is past the end (10 lines)"), search.getStatus());

  // A cancel -- a file opened meanwhile -- makes the result stale, even one already posted.
  range = {};
  range.line = 2;
  search.resolveStart(catcher, file, "text", {}, range);
  fview::StartOutcome* posted{catcher.wait()};
  search.cancel();
  EXPECT_FALSE(search.onStartResolved(posted).has_value());

  std::filesystem::remove(path);
}
