// DataProviderTests.cpp
// Portable tests for fview::DataProviderT<char> (common/DataProviderT.h) — the
// worker-thread request/session core both GUIs share. Uses the identity block converter and a recording
// notifier; no Windows message pump involved.
//
// Coverage assertions check byte-range contiguity of the returned lines, not
// line counts — a truncated line keeps the count right but leaves a gap.
//
// Each provider lives in an inner scope: its Manager keeps the file open, and
// on Windows the temp file cannot be removed until the provider is destroyed.

#include <gtest/gtest.h>
#include <DataProviderT.h>

#include <chrono>
#include <condition_variable>
#include <filesystem>
#include <format>
#include <fstream>
#include <mutex>
#include <thread>
#include <vector>

using fview::DataProviderT;
using fview::NotifyEvent;
using CharProvider = DataProviderT<char>;

namespace
{

class RecordingNotifier : public fview::WorkerNotifier
{
public:
  void notify(NotifyEvent event, uint64_t /*first*/, uint64_t /*second*/,
              void* /*payload*/) override
  {
    const std::lock_guard lock(_mutex);
    _events.push_back(event);
    _cv.notify_all();
  }

  /// Wait until `event` has been seen at least `count` times.
  bool waitFor(NotifyEvent event, size_t count = 1,
               std::chrono::milliseconds timeout = std::chrono::milliseconds{5000})
  {
    std::unique_lock lock(_mutex);
    return _cv.wait_for(lock, timeout, [&] { return count <= countLocked(event); });
  }

private:
  [[nodiscard]] size_t countLocked(NotifyEvent event) const
  {
    size_t count{0};
    for (const auto& seen : _events)
    {
      if (seen == event)
      {
        ++count;
      }
    }
    return count;
  }

  mutable std::mutex _mutex{};
  std::condition_variable _cv{};
  std::vector<NotifyEvent> _events{};
};

CharProvider::BlockConverter identity()
{
  return [](const fview::FormattedBlockPtr& block) { return block; };
}

std::filesystem::path writeTempFile(const std::string& name, const std::string& content)
{
  auto path{std::filesystem::temp_directory_path() / name};
  std::ofstream out{path, std::ios::binary};
  out << content;
  return path;
}

/// 40 fixed-width lines "line 000\n" ... — 9 bytes each, 360 bytes total.
std::string fixedWidthContent()
{
  std::string content;
  for (int i{0}; i < 40; ++i)
  {
    content += std::format("line {:03}\n", i);
  }
  return content;
}

/// Drain all queued results into one block list.
std::vector<CharProvider::BlockPtrT> drainBlocks(CharProvider& provider)
{
  std::vector<CharProvider::BlockPtrT> blocks;
  for (auto result{provider.getData()}; !result.blocks.empty(); result = provider.getData())
  {
    blocks.insert(blocks.end(), result.blocks.begin(), result.blocks.end());
  }
  return blocks;
}

/// Assert the union of all lines' [fileOffset, fileOffset+fileBytes) ranges is
/// one contiguous run [expectedStart, expectedEnd) with no gaps or overlaps.
void expectContiguousCoverage(const std::vector<CharProvider::BlockPtrT>& blocks,
                              uint64_t expectedStart, uint64_t expectedEnd)
{
  std::vector<std::pair<uint64_t, uint64_t>> ranges;
  for (const auto& block : blocks)
  {
    ASSERT_TRUE(block);
    for (const auto& line : block->lines)
    {
      if (!line.isErrorMessage && 0 < line.fileBytes)
      {
        ranges.emplace_back(line.fileOffset, line.fileOffset + line.fileBytes);
      }
    }
  }
  ASSERT_FALSE(ranges.empty());
  std::sort(ranges.begin(), ranges.end());

  EXPECT_EQ(ranges.front().first, expectedStart);
  uint64_t cursor{ranges.front().first};
  for (const auto& [start, end] : ranges)
  {
    EXPECT_EQ(start, cursor) << "gap or overlap at offset " << cursor;
    cursor = end;
  }
  EXPECT_EQ(cursor, expectedEnd);
}

}  // namespace

TEST(DataProviderTests, OpenFile_PostsFileOpenedThenDataReady)
{
  const auto path{writeTempFile("dp_open.txt", fixedWidthContent())};
  {
    RecordingNotifier notifier;
    CharProvider provider{identity()};
    provider.setNotifier(&notifier);

    provider.openFile(path.string(), {.position = 0, .lines = 20, .bytes = 0, .direction = fview::ReadDirection::Forward});

    ASSERT_TRUE(notifier.waitFor(NotifyEvent::FileOpened));
    const auto metadata{provider.getFileMetadata()};
    EXPECT_TRUE(metadata.isValid);
    EXPECT_EQ(metadata.fileSize, 360U);
    EXPECT_EQ(metadata.filePath, path.string());

    ASSERT_TRUE(notifier.waitFor(NotifyEvent::DataReady));
    const auto blocks{drainBlocks(provider)};
    expectContiguousCoverage(blocks, 0, 360);
  }
  std::filesystem::remove(path);
}

TEST(DataProviderTests, RequestData_AtOffset_CoversFromThatOffset)
{
  const auto path{writeTempFile("dp_offset.txt", fixedWidthContent())};
  {
    RecordingNotifier notifier;
    CharProvider provider{identity()};
    provider.setNotifier(&notifier);

    provider.openFile(path.string(), {.position = 0, .lines = 5, .bytes = 0, .direction = fview::ReadDirection::Forward});
    ASSERT_TRUE(notifier.waitFor(NotifyEvent::DataReady));
    (void)drainBlocks(provider);

    // Line 10 starts at byte 90 (9 bytes per line)
    provider.requestData({.position = 90, .lines = 10, .bytes = 0, .direction = fview::ReadDirection::Forward});
    ASSERT_TRUE(notifier.waitFor(NotifyEvent::DataReady, 2));

    const auto blocks{drainBlocks(provider)};
    ASSERT_FALSE(blocks.empty());
    EXPECT_EQ(blocks.front()->lines.front().fileOffset, 90U);
    const std::string_view firstText{blocks.front()->getLine(0).text};
    EXPECT_EQ(firstText, "line 010");
  }
  std::filesystem::remove(path);
}

// A request identical to one already waiting in the queue must be dropped, not
// queued again. Without this, a starved backward walk re-issuing its request on
// every DataReady floods the queue with duplicates faster than a slow worker
// can drain it (observed as multi-second input lag in the Debug-build Qt GUI,
// with 150+ copies of the same request queued).
TEST(DataProviderTests, RequestData_IdenticalQueuedRequests_AreCoalesced)
{
  const auto path{writeTempFile("dp_dedup.txt", fixedWidthContent())};
  {
    RecordingNotifier notifier;
    CharProvider provider{identity()};
    provider.setNotifier(&notifier);

    provider.openFile(path.string(), {.position = 0, .lines = 5, .bytes = 0, .direction = fview::ReadDirection::Forward});
    ASSERT_TRUE(notifier.waitFor(NotifyEvent::DataReady));

    // Burst of identical requests, far faster than the worker drains them
    constexpr size_t BURST{100};
    for (size_t i{0}; i < BURST; ++i)
    {
      provider.requestData({.position = 90, .lines = 5, .bytes = 0, .direction = fview::ReadDirection::Forward});
    }

    // Coalescing keeps at most one waiting copy at any moment, so the queue
    // right after the burst must be nowhere near BURST deep. (The worker may
    // pop a copy mid-burst and let the next push re-queue one — hence a small
    // bound, not exactly 1.)
    EXPECT_LT(provider.queuedRequestCount(), 5U)
      << "duplicate queued requests were queued instead of coalesced";

    // And the surviving copy must still be served.
    EXPECT_TRUE(notifier.waitFor(NotifyEvent::DataReady, 2));
  }
  std::filesystem::remove(path);
}

// A request identical to the one that produced a still-unconsumed result must
// also be coalesced: the GUI hasn't pulled that data yet, so re-reading it
// only produces blocks the cache will discard as already-covered. Once the
// result is consumed with getData(), an identical request is honored again
// (the GUI has the data in hand; a re-request now means something real).
TEST(DataProviderTests, RequestData_IdenticalToUnconsumedResult_IsCoalesced)
{
  const auto path{writeTempFile("dp_unconsumed.txt", fixedWidthContent())};
  {
    RecordingNotifier notifier;
    CharProvider provider{identity()};
    provider.setNotifier(&notifier);

    provider.openFile(path.string(), {.position = 0, .lines = 20, .bytes = 0, .direction = fview::ReadDirection::Forward});
    ASSERT_TRUE(notifier.waitFor(NotifyEvent::DataReady));

    // Result not consumed yet — the identical request must be dropped, so a
    // second DataReady can never arrive (deterministic: no timing involved).
    provider.requestData({.position = 0, .lines = 20, .bytes = 0, .direction = fview::ReadDirection::Forward});
    EXPECT_FALSE(notifier.waitFor(NotifyEvent::DataReady, 2,
                                  std::chrono::milliseconds{300}))
      << "request identical to an unconsumed result was re-read";

    // After the result is consumed, the same request must be served again.
    (void)drainBlocks(provider);
    provider.requestData({.position = 0, .lines = 20, .bytes = 0, .direction = fview::ReadDirection::Forward});
    EXPECT_TRUE(notifier.waitFor(NotifyEvent::DataReady, 2))
      << "coalescing must release once the result has been delivered";
  }
  std::filesystem::remove(path);
}

// A request asking for no more than one already in hand is coalesced too, not only an
// identical one. Without it, the open read 68 lines from offset 0,
// the first paint found the cache empty and asked for 34 from offset 0, and the whole first
// 4 MB chunk was read twice, the second copy arriving only to be discarded as stale.
TEST(DataProviderTests, RequestData_CoveredByAnUnconsumedResult_IsCoalesced)
{
  const auto path{writeTempFile("dp_covered.txt", fixedWidthContent())};
  {
    RecordingNotifier notifier;
    CharProvider provider{identity()};
    provider.setNotifier(&notifier);

    provider.openFile(path.string(), {.position = 0, .lines = 20, .bytes = 0, .direction = fview::ReadDirection::Forward});
    ASSERT_TRUE(notifier.waitFor(NotifyEvent::DataReady));

    provider.requestData({.position = 0, .lines = 10, .bytes = 0, .direction = fview::ReadDirection::Forward});
    EXPECT_FALSE(notifier.waitFor(NotifyEvent::DataReady, 2, std::chrono::milliseconds{300}))
      << "a request for fewer lines from the same place was read again";

    // Asking for more is not covered, and is read.
    provider.requestData({.position = 0, .lines = 30, .bytes = 0, .direction = fview::ReadDirection::Forward});
    EXPECT_TRUE(notifier.waitFor(NotifyEvent::DataReady, 2))
      << "a request for more lines must be read";
  }
  std::filesystem::remove(path);
}

// A jump reads back for context, then forward from its target; the paint that follows it
// asks for the same lines forward from the same place. Without this, every far Find
// result read its 4 MB chunk twice. The forward request is covered -- but not
// the other way round: a forward read has no context above the target.
TEST(DataProviderTests, RequestData_ForwardCoveredByBackThenForward_IsCoalesced)
{
  using fview::ReadDirection;
  const CharProvider::DataRequest jump{.position = 90, .lines = 5, .bytes = 0, .direction = ReadDirection::BackThenForward};
  const CharProvider::DataRequest paint{.position = 90, .lines = 5, .bytes = 0, .direction = ReadDirection::Forward};
  EXPECT_TRUE(jump.covers(paint));
  EXPECT_FALSE(paint.covers(jump));
  EXPECT_FALSE(jump.covers({.position = 90, .lines = 5, .bytes = 0, .direction = ReadDirection::Backward}));
  EXPECT_FALSE(jump.covers({.position = 99, .lines = 5, .bytes = 0, .direction = ReadDirection::Forward}));
}

// Requests that queue while the worker is busy must all be served, without anything else
// waking it. The worker waited only for its wakeup flag and took one request per wake, so a
// burst set the flag once and left the rest queued; each later request then woke it to serve
// the oldest one. Holding F2 in the Linux GUI did that: from then on every read
// answered a request made seconds earlier, each stale result started the cache over
// somewhere else, and the window went empty.
TEST(DataProviderTests, RequestData_ABurstQueuedWhileBusy_IsAllServed)
{
  const auto path{writeTempFile("dp_burst.txt", fixedWidthContent())};
  {
    RecordingNotifier notifier;
    CharProvider provider{identity()};
    provider.setNotifier(&notifier);

    provider.openFile(path.string(), {.position = 0, .lines = 5, .bytes = 0, .direction = fview::ReadDirection::Forward});
    ASSERT_TRUE(notifier.waitFor(NotifyEvent::DataReady));
    (void)drainBlocks(provider);

    // Ten different requests, far faster than the worker reads: most of them queue.
    // None at offset 0: the open's read stays in flight until just AFTER its DataReady is
    // posted, so a request there could be coalesced as covered by it and never read --
    // 10 DataReady for 11 awaited, an intermittent failure.
    constexpr size_t BURST{10};
    for (size_t i{0}; i < BURST; ++i)
    {
      provider.requestData({.position = (i + 1) * 27, .lines = 3, .bytes = 0, .direction = fview::ReadDirection::Forward});
    }

    // Nothing else is requested: every one of them must still be read.
    EXPECT_TRUE(notifier.waitFor(NotifyEvent::DataReady, 1 + BURST))
      << "requests queued during a burst were left waiting for a wakeup that never came";
    EXPECT_EQ(0U, provider.queuedRequestCount());
  }
  std::filesystem::remove(path);
}

// A jump makes every older read obsolete. Holding F2 queues a jump per key repeat; without
// this rule each one's result arrives after the view has moved on and starts the cache over
// there, so the screen goes blank and catches up. After a jump, the only result delivered is
// the jump's own -- nothing queued before it, and not the read that was in flight.
TEST(DataProviderTests, Jump_DropsOlderRequestsAndResults)
{
  const auto path{writeTempFile("dp_jump.txt", fixedWidthContent())};
  {
    RecordingNotifier notifier;
    CharProvider provider{identity()};
    provider.setNotifier(&notifier);

    provider.openFile(path.string(), {.position = 0, .lines = 5, .bytes = 0, .direction = fview::ReadDirection::Forward});
    ASSERT_TRUE(notifier.waitFor(NotifyEvent::DataReady));
    (void)drainBlocks(provider);

    for (const uint64_t position : {27, 54, 81, 108, 135})
    {
      provider.requestData({.position = position, .lines = 3, .bytes = 0, .direction = fview::ReadDirection::Forward});
    }
    const CharProvider::DataRequest jump{.position = 270, .lines = 3, .bytes = 0, .direction = fview::ReadDirection::BackThenForward};
    provider.requestData(jump);
    EXPECT_LE(provider.queuedRequestCount(), 1U) << "the jump must replace what was waiting";

    // Collect everything delivered until the provider is idle.
    std::vector<CharProvider::DataRequest> delivered{};
    const auto deadline{std::chrono::steady_clock::now() + std::chrono::seconds{5}};
    while (std::chrono::steady_clock::now() < deadline)
    {
      for (auto result{provider.getData()}; !result.blocks.empty(); result = provider.getData())
      {
        delivered.push_back(result.request);
      }
      if (!delivered.empty() && provider.queuedRequestCount() == 0)
      {
        std::this_thread::sleep_for(std::chrono::milliseconds{200});
        for (auto result{provider.getData()}; !result.blocks.empty(); result = provider.getData())
        {
          delivered.push_back(result.request);
        }
        break;
      }
      std::this_thread::sleep_for(std::chrono::milliseconds{5});
    }

    ASSERT_EQ(1U, delivered.size()) << "only the jump's own result may be delivered";
    EXPECT_EQ(jump, delivered.front());
  }
  std::filesystem::remove(path);
}

TEST(DataProviderTests, OpenFile_Missing_InvalidMetadataButStillNotifies)
{
  RecordingNotifier notifier;
  CharProvider provider{identity()};
  provider.setNotifier(&notifier);

  provider.openFile((std::filesystem::temp_directory_path() / "dp_missing_no_such_file.txt").string(),
                    {.position = 0, .lines = 10, .bytes = 0, .direction = fview::ReadDirection::Forward});

  ASSERT_TRUE(notifier.waitFor(NotifyEvent::FileOpened));
  const auto metadata{provider.getFileMetadata()};
  EXPECT_FALSE(metadata.isValid);
}

TEST(DataProviderTests, OpenFile_EmptyPath_ResetsMetadata)
{
  const auto path{writeTempFile("dp_close.txt", fixedWidthContent())};
  {
    RecordingNotifier notifier;
    CharProvider provider{identity()};
    provider.setNotifier(&notifier);

    provider.openFile(path.string(), {.position = 0, .lines = 10, .bytes = 0, .direction = fview::ReadDirection::Forward});
    ASSERT_TRUE(notifier.waitFor(NotifyEvent::FileOpened));
    EXPECT_TRUE(provider.getFileMetadata().isValid);

    provider.openFile("", {});
    ASSERT_TRUE(notifier.waitFor(NotifyEvent::FileOpened, 2));
    const auto metadata{provider.getFileMetadata()};
    EXPECT_FALSE(metadata.isValid);
    EXPECT_TRUE(metadata.filePath.empty());
  }
  std::filesystem::remove(path);
}

TEST(DataProviderTests, NewOpen_DiscardsPendingResultsFromPreviousFile)
{
  const auto pathA{writeTempFile("dp_a.txt", "AAAA first\nAAAA second\nAAAA third\n")};
  const auto pathB{writeTempFile("dp_b.txt", "BBBB first\nBBBB second\nBBBB third\n")};
  {
    RecordingNotifier notifier;
    CharProvider provider{identity()};
    provider.setNotifier(&notifier);

    provider.openFile(pathA.string(), {.position = 0, .lines = 10, .bytes = 0, .direction = fview::ReadDirection::Forward});
    ASSERT_TRUE(notifier.waitFor(NotifyEvent::DataReady));
    // Do NOT consume A's result — it must be erased by the next open.

    provider.openFile(pathB.string(), {.position = 0, .lines = 10, .bytes = 0, .direction = fview::ReadDirection::Forward});
    ASSERT_TRUE(notifier.waitFor(NotifyEvent::DataReady, 2));

    const auto blocks{drainBlocks(provider)};
    ASSERT_FALSE(blocks.empty());
    for (const auto& block : blocks)
    {
      for (size_t i{0}; i < block->lines.size(); ++i)
      {
        const std::string_view text{block->getLine(i).text};
        EXPECT_EQ(text.find("AAAA"), std::string_view::npos)
          << "stale block from previous file survived the open";
      }
    }
  }
  std::filesystem::remove(pathA);
  std::filesystem::remove(pathB);
}

TEST(DataProviderTests, Shutdown_WithQueuedRequests_DoesNotHang)
{
  const auto path{writeTempFile("dp_shutdown.txt", fixedWidthContent())};
  {
    RecordingNotifier notifier;
    CharProvider provider{identity()};
    provider.setNotifier(&notifier);

    provider.openFile(path.string(), {.position = 0, .lines = 10, .bytes = 0, .direction = fview::ReadDirection::Forward});
    for (int i{0}; i < 20; ++i)
    {
      provider.requestData({.position = 0, .lines = 10, .bytes = 0, .direction = fview::ReadDirection::Forward});
    }
    provider.shutdown();
  }
  // Reaching this point without a hang is the assertion.
  SUCCEED();
  std::filesystem::remove(path);
}

TEST(DataProviderTests, SetFormatter_AppliesOnNextRequest)
{
  const auto path{writeTempFile("dp_formatter.txt", fixedWidthContent())};
  {
    RecordingNotifier notifier;
    CharProvider provider{identity()};
    provider.setNotifier(&notifier);

    provider.openFile(path.string(), {.position = 0, .lines = 5, .bytes = 0, .direction = fview::ReadDirection::Forward});
    ASSERT_TRUE(notifier.waitFor(NotifyEvent::DataReady));
    (void)drainBlocks(provider);

    provider.setFormatter("hex", {});
    provider.requestData({.position = 0, .lines = 5, .bytes = 0, .direction = fview::ReadDirection::Forward});
    ASSERT_TRUE(notifier.waitFor(NotifyEvent::DataReady, 2));

    const auto blocks{drainBlocks(provider)};
    ASSERT_FALSE(blocks.empty());
    const std::string_view firstText{blocks.front()->getLine(0).text};
    // Hex dump lines start with the offset column ("00000000:")
    EXPECT_NE(firstText.find("00000000:"), std::string_view::npos);
  }
  std::filesystem::remove(path);
}

// An options-only update (empty formatter name) is partial: it changes the keys it names
// and leaves the rest. Found in the GUI's new log: with autowrap on, every resize sends
// only *autowrap and *autowidth, the provider REPLACED its options with those two, and
// the next file opened built its formatter from them — tab width 4 (the default) where
// the settings said 2, until a formatter switch sent the full set again. The running
// formatter merged the update itself, so the screen looked right until the next open.
namespace
{
std::string firstLineText(CharProvider& provider)
{
  const auto blocks{drainBlocks(provider)};
  return blocks.empty() ? std::string{} : std::string{blocks.front()->getLine(0).text};
}
}  // namespace

TEST(DataProviderTests, OptionsOnlyUpdate_KeepsTheOtherOptionsForTheNextFileOpened)
{
  const auto path{writeTempFile("dp_partial_options.txt", "a\tb\n")};
  {
    RecordingNotifier notifier;
    CharProvider provider{identity()};
    provider.setNotifier(&notifier);

    provider.setFormatter("text", {{"tab-width:int", "2"}});
    provider.openFile(path.string(), {.position = 0, .lines = 5, .bytes = 0, .direction = fview::ReadDirection::Forward});
    ASSERT_TRUE(notifier.waitFor(NotifyEvent::DataReady));
    ASSERT_EQ("a b", firstLineText(provider)) << "tab width 2 to begin with";

    // What a resize with autowrap on sends, picked up by the worker on its own...
    provider.setFormatter("", {{"*autowrap:bool", "false"}, {"*autowidth:int", "80"}});
    provider.requestData({.position = 0, .lines = 5, .bytes = 0, .direction = fview::ReadDirection::Forward});
    ASSERT_TRUE(notifier.waitFor(NotifyEvent::DataReady, 2));
    (void)drainBlocks(provider);

    // ...then the next file: its formatter must still have tab width 2.
    provider.openFile(path.string(), {.position = 0, .lines = 5, .bytes = 0, .direction = fview::ReadDirection::Forward});
    ASSERT_TRUE(notifier.waitFor(NotifyEvent::DataReady, 3));
    EXPECT_EQ("a b", firstLineText(provider)) << "the options-only update replaced the others";
  }
  std::filesystem::remove(path);
}

// The same, when both updates arrive before the worker wakes: the second must not replace
// the first's pending options either.
TEST(DataProviderTests, OptionsOnlyUpdate_BeforeTheWorkerWakes_KeepsTheOtherOptions)
{
  const auto path{writeTempFile("dp_partial_options_pending.txt", "a\tb\n")};
  {
    RecordingNotifier notifier;
    CharProvider provider{identity()};
    provider.setNotifier(&notifier);

    provider.setFormatter("text", {{"tab-width:int", "2"}});
    provider.setFormatter("", {{"*autowrap:bool", "false"}, {"*autowidth:int", "80"}});
    provider.openFile(path.string(), {.position = 0, .lines = 5, .bytes = 0, .direction = fview::ReadDirection::Forward});
    ASSERT_TRUE(notifier.waitFor(NotifyEvent::DataReady));
    EXPECT_EQ("a b", firstLineText(provider));
  }
  std::filesystem::remove(path);
}

// A formatter change invalidates every coalescing anchor: the same DataRequest
// now means different content, so requestData() must not drop it as "already
// covered". This is the deterministic door to that bug — the caller has not
// drained the previous result, so it sits in _resultQueue where the coalescing
// check finds it. The other door is racy and cannot be tested reliably:
// _activeRequest is cleared only after DataReady is posted (deliberately, see
// DataProviderT.cpp), so a caller that switches formatter the instant it is
// notified can hit the same drop. Both close on the same fix.
TEST(DataProviderTests, SetFormatter_AppliesWhenPriorResultUndelivered)
{
  const auto path{writeTempFile("dp_formatter_undrained.txt", fixedWidthContent())};
  {
    RecordingNotifier notifier;
    CharProvider provider{identity()};
    provider.setNotifier(&notifier);

    const CharProvider::DataRequest request{
      .position = 0, .lines = 5, .bytes = 0, .direction = fview::ReadDirection::Forward};

    provider.openFile(path.string(), request);
    ASSERT_TRUE(notifier.waitFor(NotifyEvent::DataReady));
    // Deliberately NOT drained: the text-formatter result stays in the queue.

    provider.setFormatter("hex", {});
    provider.requestData(request);
    ASSERT_TRUE(notifier.waitFor(NotifyEvent::DataReady, 2));

    const auto blocks{drainBlocks(provider)};
    ASSERT_FALSE(blocks.empty());
    const std::string_view firstText{blocks.front()->getLine(0).text};
    EXPECT_NE(firstText.find("00000000:"), std::string_view::npos);
  }
  std::filesystem::remove(path);
}
