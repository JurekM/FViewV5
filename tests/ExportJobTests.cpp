#include <gtest/gtest.h>
#include <algorithm>
#include <atomic>
#include <filesystem>
#include <fstream>
#include <string>
#include <thread>
#include <chrono>
#include <vector>

#include "DiskChunkReader.h"
#include "ExportJob.h"
#include "FaultInjectingChunkReader.h"
#include "Manager.h"

// ExportJob lives in namespace fview.
using namespace fview;

// ---------------------------------------------------------------------------
// Helpers
// ---------------------------------------------------------------------------

namespace
{
/// Count non-empty lines in a file by reading it line-by-line.
size_t countLinesInFile(const std::string& path)
{
  std::ifstream file{path};
  size_t count{0};
  std::string line;
  while (std::getline(file, line))
  {
    ++count;
  }
  return count;
}

/// Read all lines from a file into a vector.
std::vector<std::string> readLines(const std::string& path)
{
  std::ifstream file{path};
  std::vector<std::string> lines;
  std::string line;
  while (std::getline(file, line))
  {
    lines.push_back(line);
  }
  return lines;
}
}  // namespace

// ---------------------------------------------------------------------------
// Fixture
// ---------------------------------------------------------------------------

namespace
{

class ExportJobTests : public ::testing::Test
{
protected:
  void SetUp() override
  {
    // Small file â€” fits in a single debug chunk (< 4 KB)
    _smallFile = "exportjob_small.txt";
    {
      std::ofstream file{_smallFile, std::ios::binary};
      for (int i{1}; i <= 10; ++i)
      {
        file << "SmallLine " << i << "\n";
      }
    }

    // Multi-chunk file â€” written until > 2 Ã— DEFAULT_CHUNK_SIZE
    _multiFile = "exportjob_multi.txt";
    {
      std::ofstream file{_multiFile, std::ios::binary};
      _multiFileLines = 0;
      while (static_cast<uint64_t>(file.tellp()) <= 2 * fview::Manager::DEFAULT_CHUNK_SIZE)
      {
        file << "MultiLine " << ++_multiFileLines << "\n";
      }
    }

    _outputFile = "exportjob_out.txt";
  }

  void TearDown() override
  {
    for (const auto& path : {_smallFile, _multiFile, _outputFile})
    {
      std::error_code ec;
      std::filesystem::remove(path, ec);
    }
  }

  /// Run an ExportJob and wait for it to complete naturally (not via cancel).
  /// The destructor calls cancel() before join(), so we must wait for
  /// isRunning() to go false before the ExportJob goes out of scope â€”
  /// otherwise the destructor cancels the still-running worker and deletes
  /// the partial output file.
  /// Output written to _outputFile; returns line count from the output file.
  size_t runExport(ExportConfig config)
  {
    config.outputPath = _outputFile;
    config.notifier = nullptr;     // no notifier needed in tests

    ExportJob job{std::move(config)};
    job.start();

    // Spin until the worker finishes naturally.
    // _running goes false inside postDone(), before the worker function returns.
    constexpr int TIMEOUT_MS{10000};
    int elapsed{0};
    while (job.isRunning() && elapsed < TIMEOUT_MS)
    {
      std::this_thread::sleep_for(std::chrono::milliseconds(10));
      elapsed += 10;
    }
    EXPECT_FALSE(job.isRunning()) << "ExportJob did not finish within timeout";

    // Job has finished; destructor cancel() is a no-op on an already-done worker.
    return countLinesInFile(_outputFile);
  }

  std::string _smallFile{};
  std::string _multiFile{};
  std::string _outputFile{};
  size_t      _multiFileLines{0};
};

}  // namespace

// ---------------------------------------------------------------------------
// Tests
// ---------------------------------------------------------------------------

// Basic: small file is exported completely.
TEST_F(ExportJobTests, SmallFile_WritesAllLines)
{
  ExportConfig config;
  config.inputPath     = _smallFile;
  config.formatterName = "text";

  const size_t written{runExport(std::move(config))};

  EXPECT_EQ(written, 10U);
}

// Core regression: a file spanning multiple chunks must be exported completely
// when no byte/line limits are set.  This is the bug that was introduced when
// enablePrefetch() was not called on the Manager.
TEST_F(ExportJobTests, MultiChunkFile_WithNoLimits_WritesAllLines)
{
  ExportConfig config;
  config.inputPath     = _multiFile;
  config.formatterName = "text";

  const size_t written{runExport(std::move(config))};

  // Allow for the EOF sentinel line that some formatters append.
  EXPECT_GE(written, _multiFileLines)
    << "ExportJob must drain ALL chunks, not just the first one";
}

// Export from a non-zero start offset: output starts at the correct line.
TEST_F(ExportJobTests, WithStartOffset_OutputStartsAtCorrectLine)
{
  // "SmallLine 1\n" is 12 bytes; skip it by setting startOffset = 12.
  ExportConfig config;
  config.inputPath     = _smallFile;
  config.formatterName = "text";
  config.startOffset   = 12;  // byte offset of "SmallLine 2"

  runExport(std::move(config));

  const auto lines{readLines(_outputFile)};
  ASSERT_FALSE(lines.empty());
  EXPECT_EQ(lines.front(), "SmallLine 2")
    << "Export from offset 12 should start at the second line";
}

// Export > Bookmarked lines: only the marked lines, and the range fields are not read.
TEST_F(ExportJobTests, Bookmarks_WriteOnlyTheMarkedLines)
{
  ExportConfig config;
  config.inputPath     = _smallFile;
  config.formatterName = "text";
  config.startOffset   = 1000;  // ignored: the marks say where
  config.bookmarks     = Bookmarks{};
  (void)config.bookmarks->set(12);  // "SmallLine 2"
  (void)config.bookmarks->set(36);  // "SmallLine 4"

  EXPECT_EQ(runExport(std::move(config)), 2U);
  const auto lines{readLines(_outputFile)};
  ASSERT_EQ(lines.size(), 2U);
  EXPECT_EQ(lines[0], "SmallLine 2");
  EXPECT_EQ(lines[1], "SmallLine 4");
}

// bytesToProcess on a multi-chunk file: the output must be shorter than the
// full file.  bytesToProcess is enforced at the chunk-read level â€” the manager
// stops reading new chunks once the byte budget is consumed â€” so a limit of
// one chunk size produces less output than the full multi-chunk file.
TEST_F(ExportJobTests, WithByteLimit_ProducesFewerLinesThanFullFile)
{
  // Full export for reference
  size_t fullLines{0};
  {
    ExportConfig cfg;
    cfg.inputPath     = _multiFile;
    cfg.formatterName = "text";
    fullLines = runExport(std::move(cfg));
    std::filesystem::remove(_outputFile);
  }

  // Limited export: stop after one chunk worth of bytes
  ExportConfig config;
  config.inputPath      = _multiFile;
  config.formatterName  = "text";
  config.bytesToProcess = fview::Manager::DEFAULT_CHUNK_SIZE;

  const size_t limitedLines{runExport(std::move(config))};

  EXPECT_LT(limitedLines, fullLines)
    << "bytesToProcess limit should produce fewer lines than the full file";
  EXPECT_GT(limitedLines, 0U)
    << "bytesToProcess limit should still produce some output";
}

// A byte budget must bound the OUTPUT, not just the reading.
//
// Manager's quota rule is "keep reading while under the limit", so the chunk that
// crosses the budget comes back whole -- by design, it cannot know where a caller
// wants to stop. The export loop wrote every line it was handed, so a 200-byte
// selection produced a whole 4 KB debug chunk: a Selection export that started
// right and ended too far. It is the long-standing
// "Export --bytes overshoots" item; shared code, so Windows had it too.
//
// WithByteLimit_ProducesFewerLinesThanFullFile above cannot catch this: against a
// 2-chunk file, stopping one chunk in is genuinely "fewer lines than the full file".
// Measuring the overshoot is the point.
TEST_F(ExportJobTests, ByteLimit_DoesNotOvershootToTheChunkBoundary)
{
  // Far smaller than a chunk, so an overshoot is unmistakable.
  constexpr uint64_t BUDGET{200};

  ExportConfig config;
  config.inputPath      = _multiFile;
  config.formatterName  = "text";
  config.bytesToProcess = BUDGET;
  (void)runExport(std::move(config));

  const auto written{static_cast<uint64_t>(std::filesystem::file_size(_outputFile))};

  // Whole lines are the unit: the line straddling the budget is written complete
  // rather than cut mid-text, so allow one line of slack -- but only one.
  constexpr uint64_t MAX_LINE{80};
  EXPECT_LE(written, BUDGET + MAX_LINE)
    << "asked for " << BUDGET << " bytes, wrote " << written
    << " -- the export is running to the end of the chunk instead of the budget";
  EXPECT_LT(0U, written) << "a byte budget must still produce output";
}

// The same bound for a line budget: it overshoots by the same mechanism.
TEST_F(ExportJobTests, LineLimit_DoesNotOvershootToTheChunkBoundary)
{
  constexpr size_t BUDGET{5};

  ExportConfig config;
  config.inputPath      = _multiFile;
  config.formatterName  = "text";
  config.linesToProcess = BUDGET;

  EXPECT_EQ(BUDGET, runExport(std::move(config)))
    << "a line budget must bound the output exactly -- whole lines are the unit, "
       "so there is no straddling case to allow for";
}

// Cancel: partial output file must be deleted.
TEST_F(ExportJobTests, Cancel_RemovesPartialOutputFile)
{
  ExportConfig config;
  config.inputPath     = _multiFile;
  config.formatterName = "text";
  config.outputPath    = _outputFile;
  config.notifier      = nullptr;

  ExportJob job{std::move(config)};
  job.start();
  job.cancel();

  // Wait for the worker to finish (it will see the cancel flag and exit).
  constexpr int TIMEOUT_MS{10000};
  int elapsed{0};
  while (job.isRunning() && elapsed < TIMEOUT_MS)
  {
    std::this_thread::sleep_for(std::chrono::milliseconds(10));
    elapsed += 10;
  }
  EXPECT_FALSE(job.isRunning()) << "ExportJob did not finish within timeout";

  EXPECT_FALSE(std::filesystem::exists(_outputFile))
    << "Cancelled export must delete the partial output file";
}

// Non-existent input: job finishes with error, no output file created.
TEST_F(ExportJobTests, NonExistentInput_NoOutputFileCreated)
{
  ExportConfig config;
  config.inputPath     = "does_not_exist.txt";
  config.formatterName = "text";
  config.outputPath    = _outputFile;
  config.notifier      = nullptr;

  ExportJob job{std::move(config)};
  job.start();

  constexpr int TIMEOUT_MS{5000};
  int elapsed{0};
  while (job.isRunning() && elapsed < TIMEOUT_MS)
  {
    std::this_thread::sleep_for(std::chrono::milliseconds(10));
    elapsed += 10;
  }

  EXPECT_FALSE(std::filesystem::exists(_outputFile))
    << "Failed export should not leave an output file";
}

// ---------------------------------------------------------------------------
// Read errors: each failed
// read is written as one "ERROR: " line in its place, the export carries on to the end of
// the file, and the job completes -- with a tally of what failed.
// ---------------------------------------------------------------------------

namespace
{
/// Records the ExportDone outcome; a == 1 is success.
struct DoneRecorder : WorkerNotifier
{
  std::atomic<int> done{-1};
  void notify(NotifyEvent event, uint64_t first, uint64_t /*second*/, void* /*payload*/) override
  {
    if (event == NotifyEvent::ExportDone)
    {
      done = static_cast<int>(first);
    }
  }
};

Manager makeFaultingManager(const std::vector<uint64_t>& faults)
{
  return Manager{[faults](const std::string&) -> std::unique_ptr<ChunkReader>
                 {
                   return std::make_unique<FaultInjectingChunkReader>(
                     std::make_unique<DiskChunkReader>(), faults);
                 }};
}

class ExportReadErrorTests : public ExportJobTests
{
protected:
  /// Export the multi-chunk file through a reader failing at @p faults; waits for the end.
  std::vector<std::string> exportWithFaults(const std::vector<uint64_t>& faults, ReadErrorTally& errors,
                                            int& done)
  {
    DoneRecorder recorder{};
    ExportConfig config;
    config.inputPath = _multiFile;
    config.outputPath = _outputFile;
    config.notifier = &recorder;

    ExportJob job{std::move(config), makeFaultingManager(std::move(faults))};
    job.start();
    for (int elapsed{0}; job.isRunning() && elapsed < 10000; elapsed += 10)
    {
      std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    EXPECT_FALSE(job.isRunning()) << "ExportJob did not finish within timeout";
    errors = job.readErrors();
    done = recorder.done;
    return readLines(_outputFile);
  }

  static size_t countErrorLines(const std::vector<std::string>& lines)
  {
    return static_cast<size_t>(std::count_if(lines.begin(), lines.end(), [](const std::string& line)
                                             { return line.rfind("ERROR: Read error at ", 0) == 0; }));
  }
};

}  // namespace

TEST_F(ExportReadErrorTests, MidFileError_OneErrorLine_ExportCarriesOnAndCompletes)
{
  ReadErrorTally errors{};
  int done{-1};
  const auto lines{exportWithFaults({Manager::DEFAULT_CHUNK_SIZE + Manager::DEFAULT_CHUNK_SIZE / 2},
                                    errors, done)};

  EXPECT_EQ(1, done) << "completed with errors, not failed";
  EXPECT_EQ(1U, countErrorLines(lines));
  ASSERT_FALSE(lines.empty());
  // The file is barely two chunks, so what follows the failed read may be only the tail of
  // the last line -- a read after an error starts wherever the failed range ended.
  const std::string lastLine{"MultiLine " + std::to_string(_multiFileLines)};
  EXPECT_FALSE(lines.back().empty());
  EXPECT_TRUE(lastLine.ends_with(lines.back()))
    << "the export must reach the end of the file; last line was '" << lines.back() << "'";
  EXPECT_EQ(1U, errors.count);
  EXPECT_EQ(Manager::DEFAULT_CHUNK_SIZE, errors.bytes);
}

TEST_F(ExportReadErrorTests, TwoErrors_TwoErrorLines_TallyFirstIsTheLowest)
{
  const uint64_t chunk{Manager::DEFAULT_CHUNK_SIZE};
  ReadErrorTally errors{};
  int done{-1};
  const auto lines{exportWithFaults({3 * chunk / 2, chunk / 2}, errors, done)};

  EXPECT_EQ(1, done);
  EXPECT_EQ(2U, countErrorLines(lines));
  EXPECT_EQ(2U, errors.count);
  EXPECT_LE(errors.first.start, chunk / 2);
  EXPECT_LT(chunk / 2, errors.first.next);
}

TEST_F(ExportReadErrorTests, NoError_EmptyTally)
{
  ReadErrorTally errors{};
  int done{-1};
  const auto lines{exportWithFaults({}, errors, done)};
  EXPECT_EQ(1, done);
  EXPECT_EQ(0U, countErrorLines(lines));
  EXPECT_FALSE(errors.any());
  EXPECT_EQ(_multiFileLines, lines.size());
}
