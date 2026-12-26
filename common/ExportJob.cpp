#include "ExportJob.h"
#include "ExportRange.h"
#include "ProgressThrottle.h"

#include <algorithm>

#include <chrono>
#include <filesystem>
#include <fstream>
#include <spdlog/spdlog.h>

using namespace std::chrono;

namespace fview
{

ExportJob::ExportJob(ExportConfig config)
  : _config{std::move(config)}
{}

ExportJob::ExportJob(ExportConfig config, Manager manager)
  : _config{std::move(config)}
  , _manager{std::move(manager)}
{}

ExportJob::~ExportJob()
{
  cancel();
  joinThread();
}

void ExportJob::start()
{
  startThread([this]{ workerThread(); });
}

void ExportJob::cancel()
{
  requestStop();
}

size_t ExportJob::getLinesWritten() const
{
  return _linesWritten;
}

void ExportJob::workerThread()
{
  auto done{[this](bool success) { postDone(_config.notifier, NotifyEvent::ExportDone, success); }};

  // Step 1: start manager
  // Prefetch off: the chunk-window walk below reads one chunk per window, so memory stays
  // one chunk. With prefetch on, one getNext() drained the whole file into memory first
  // (a 400 MB export peaked at 566 MB), as findAll once did.
  _manager.enablePrefetch(false);

  // No byte or line quota here: the walk bounds the output itself, and a read quota would
  // overshoot by a chunk (Manager keeps reading while still under it).
  const auto fileInfo{_manager.start(_config.inputPath,
                                     _config.inputType,
                                     _config.formatterName,
                                     _config.options,
                                     _config.startOffset,
                                     0,
                                     0)};

  if (!fileInfo.exists)
  {
    _error = fileInfo.errorMessage;
    SPDLOG_ERROR("ExportJob: failed to open input {}: {}", _config.inputPath, _error);
    done(false);
    return;
  }

  // Step 2: open output file
  try
  {
    const std::filesystem::path outputFile{_config.outputPath};
    if (outputFile.has_parent_path())
    {
      std::filesystem::create_directories(outputFile.parent_path());
    }
  }
  catch (const std::exception& e)
  {
    _error = std::string{"Failed to create output directory: "} + e.what();
    SPDLOG_ERROR("ExportJob: {}", _error);
    done(false);
    return;
  }

  // NOLINTNEXTLINE(hicpp-signed-bitwise): the standard library declares openmode signed
  std::ofstream outFile{_config.outputPath, std::ios::binary | std::ios::trunc};
  if (!outFile.is_open())
  {
    _error = "Failed to open output file: " + _config.outputPath;
    SPDLOG_ERROR("ExportJob: {}", _error);
    done(false);
    return;
  }

  // Step 3: the walk -- the one fviewcli uses too (common/ExportRange.h), so the GUI's
  // Export and the CLI cannot write different bytes. A read error is written as its
  // "ERROR: " line and walked past: one bad spot is one marked hole in the output.
  ExportRange range{};
  if (_config.bookmarks)
  {
    range = bookmarkedRange(*_config.bookmarks);
  }
  else
  {
    range.position = _config.startOffset;
    range.bytes = _config.bytesToProcess;
    range.count = _config.linesToProcess;
  }

  ProgressThrottle progressThrottle{_config.progressIntervalMs};
  const ExportResult result{exportRange(
    _manager, range, outFile, [this] { return _cancelRequested.load(); },
    [this, &progressThrottle](uint64_t done, uint64_t total)
    {
      if (_config.notifier && progressThrottle.shouldFire(steady_clock::now()))
      {
        _config.notifier->notify(NotifyEvent::ExportProgress, done, total);
      }
    })};
  _linesWritten = result.linesWritten;
  _readErrors = result.readErrors;
  const bool writeError{!result.error.empty()};
  if (writeError)
  {
    _error = "Write error while writing to: " + _config.outputPath;
  }
  outFile.close();

  if (_cancelRequested)
  {
    // Remove partial output on cancel
    std::error_code ec;
    std::filesystem::remove(_config.outputPath, ec);
    SPDLOG_INFO("ExportJob: cancelled after {} lines, partial file removed", _linesWritten);
    done(false);
    return;
  }

  if (writeError)
  {
    SPDLOG_ERROR("ExportJob: write error after {} lines", _linesWritten);
    done(false);
    return;
  }

  if (_readErrors.any())
  {
    SPDLOG_WARN("ExportJob: completed {} lines written to {} with {} read errors ({} bytes), first at [{}, {})",
                _linesWritten, _config.outputPath, _readErrors.count, _readErrors.bytes,
                _readErrors.first.start, _readErrors.first.next);
  }
  else
  {
    SPDLOG_INFO("ExportJob: completed {} lines written to {}", _linesWritten, _config.outputPath);
  }
  done(true);
}

}  // namespace fview
