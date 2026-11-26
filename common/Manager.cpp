#include <algorithm>
#include <cstdint>
#include <exception>
#include <memory>
#include <string>
#include <vector>

#include "DiskChunkReader.h"
#include "HexDumpFormatter.h"
#include "HttpChunkReader.h"
#include "Manager.h"
#include "PlainTextFormatter.h"
#include "StringsFormatter.h"
#include <spdlog/spdlog.h>

namespace fview
{
FileInfo Manager::start(const std::string& filePath,
                        const std::string& inputType,
                        const std::string& formatType,
                        const FormatterOptions& options,
                        uint64_t startOffset,
                        uint64_t bytesToProcess,
                        size_t linesToProcess)
{
  // Must wait for any previous read to complete
  if (_readFuture.valid())
  {
    _readFuture.get();
  }

  // Clean up any previous session
  _reader.reset();
  _readFuture = ChunkFuture{};
  _requestedBytes = bytesToProcess;
  _requestedLines = linesToProcess;
  _bytesProcessed = 0;
  _stopRequested = false;

  // Create formatter and set options.
  setFormatter(formatType, options);

  SPDLOG_DEBUG("Manager::start: file='{}' reader='{}', {} formatter='{}'",
              filePath, inputType,
              (!_formatter ? "failed" : formatType.empty() ? "reused" : "created"),
              _formatType);

  if (!_formatter)
  {
    return FileInfo(0, false, "Failed to create formatter for type: " + formatType);
  }

  // Create reader
  const std::string actualInputType{(inputType == "auto") ? detectInputType(filePath)
                                                          : inputType};
  _inputType = actualInputType;
  // An empty factory is only a moved-from Manager's; fall back rather than throw.
  _reader = _readerFactory ? _readerFactory(actualInputType) : createChunkReader(actualInputType);
  if (!_reader)
  {
    return FileInfo(0, false, "Failed to create reader for type: " + actualInputType);
  }

  // Open file
  _fileInfo = _reader->open(filePath);
  if (_fileInfo.exists)
  {
    _readFuture = startRead(DEFAULT_CHUNK_SIZE, startOffset);
  }

  return _fileInfo;
}

// Restart reading at the given position
void Manager::restart(uint64_t position, uint64_t bytesToProcess, size_t linesToProcess, ReadDirection direction)
{
  // Must wait for any previous read to complete
  if (_readFuture.valid())
  {
    _readFuture.get();
  }

  // No session: start() failed before creating a formatter or a reader (an unknown
  // formatter name does both). Starting a read anyway handed getNext() a chunk to format
  // with neither, and it dereferenced the missing reader -- the `-f <unknown>` crash in both
  // GUIs. Leaving _readFuture invalid makes hasMore() false and getNext() empty.
  if (!_reader || !_formatter)
  {
    _readFuture = ChunkFuture{};
    return;
  }

  _requestedBytes = bytesToProcess;
  _requestedLines = linesToProcess;
  _bytesProcessed = 0;
  _linesProcessed = 0;
  _stopRequested = false;
  _readDirection = direction;

  const bool readBackward{direction == ReadDirection::Backward ||
                          direction == ReadDirection::BackThenForward};
  _readFuture = startRead(DEFAULT_CHUNK_SIZE, position, readBackward);
}

bool Manager::setFormatter(const std::string& name, const FormatterOptions& options)
{
  if (!name.empty())
  {
    _formatType = name;
    _formatter = createFormatter(_formatType);
  }

  if (_formatter)
  {
    _formatter->setOptions(options);
    _formatterOptions = _formatter->getOptions();
  }

  return _formatter != nullptr;
}

bool Manager::hasMore() const
{
  return _readFuture.valid();
}

void Manager::stop()
{
  _stopRequested = true;
}

FileInfo Manager::info() const
{
  return _fileInfo;
}

std::vector<FormattedBlockPtr> Manager::getNext()
{
  FormattedBlockList result{};

  while (_readFuture.valid())
  {
    uint64_t newLines{0};
    uint64_t newBytes{0};
    uint64_t firstByte{0};

    // Collected once per chunk (not recomputed per block): forward/BackThenForward
    // continuation only needs the last line; backward continuation only needs the first.
    std::optional<LineDescriptor> firstLine{};
    std::optional<LineDescriptor> lastLine{};

    // This will block if file data not yet ready
    if (auto chunk{_readFuture.get()}; chunk)
    {
      if (!_stopRequested)
      {
        // Reader may update file details, like size.
        _fileInfo = _reader->info();

        // Every failed read, once, wherever it came from (display, search, print, export):
        // the exact range is here, the error line shows it rounded.
        if (const auto& descriptor{chunk->descriptor}; descriptor.isError)
        {
          SPDLOG_ERROR("Read error at [{:#x}, {:#x}) = [{}, {}), {} bytes, {} read: {}",
                       descriptor.errorStart, descriptor.errorEnd, descriptor.errorStart,
                       descriptor.errorEnd, descriptor.errorEnd - descriptor.errorStart,
                       descriptor.readBackward ? "backward" : "forward", descriptor.errorMessage);
        }

        firstByte = newBytes != 0 ? firstByte : chunk->descriptor.fileOffset;
        newBytes += chunk->descriptor.byteCount;
        _bytesProcessed += chunk->descriptor.byteCount;
        for (auto& block : _formatter->format(chunk))
        {
          if (block && !block->lines.empty())
          {
            if (!firstLine)
            {
              firstLine = block->lines.front();
            }
            lastLine = block->lines.back();

            newLines += block->lines.size();
            _linesProcessed += block->lines.size();
            result.emplace_back(std::move(block));
          }
        }

        // A trailing incomplete line is not a line the caller gets to keep: either the
        // next read rewinds to its offset and re-emits it whole (see startNextRead), or
        // it continues past it and LineCache stitches the two fragments into one line.
        // Counting it would promise the caller a line that no cache ever holds, and a
        // caller that waits for _requestedLines to appear would wait forever. Undercounting
        // is the safe direction here: at worst it costs one more chunk read, whereas
        // overcounting can stall a viewport one line short of full. `newLines` stays raw
        // because it reports what this call actually returned.
        if (lastLine && lastLine->isIncomplete && 0 < _linesProcessed)
        {
          --_linesProcessed;
        }

        // Decides whether to continue based on the request and this chunk's descriptor/
        // first/last line, and starts the next read itself if so (see startNextRead()).
        startNextRead(chunk->descriptor, firstLine, lastLine);
      }
    }
    SPDLOG_DEBUG("Manager::getNext: lines={}, bytes={} TOTAL: blocks={}, lines={}, bytes={}, first={}, size={} continue={}",
                newLines, newBytes, result.size(), _linesProcessed, _bytesProcessed, firstByte, _fileInfo.fileSize, _readFuture.valid());
  }

  return result;
}

ChunkFuture Manager::startRead(size_t readBytes, uint64_t position, bool readBackward)
{
  if (!_reader)
  {
    auto chunk{std::make_shared<Chunk>()};
    chunk->descriptor.isError = true;
    chunk->descriptor.errorMessage = "Reader not initialized";
    std::promise<ChunkPtr> promise{};
    promise.set_value(chunk);
    return promise.get_future();
  }

  return std::async(std::launch::async, [this, readBytes, position, readBackward]() -> ChunkPtr
                    {
                      return position == CONTINUE_AT_CURRENT ?
                        _reader->read(readBytes) :
                        _reader->read(readBytes, position, readBackward);
                    });
}

/// Decides whether to continue reading, and if so, starts the next read.
///
/// Read continuation rules:
/// - Forward reads:
///   - prefetch=false, lines=N>0: Read chunks until N lines (GUI use case)
///   - prefetch=false, lines=0:   Single chunk only (edge case)
///   - prefetch=true,  lines=N>0: Stream until N lines limit reached (CLI with limit)
///   - prefetch=true,  lines=0:   Stream until EOF (CLI streaming entire file)
///   - If the last line is incomplete (no newline in this chunk), the next read restarts
///     at that line's offset so it can be completely (re)formatted.
/// - BackThenForward reads: one backward chunk for context, then a one-time phase
///   transition resets the line/byte counters and continues forward. If the backward
///   chunk's last line was truncated at the target offset, the forward phase restarts at
///   that line's offset (same "incomplete last line" handling as forward reads).
/// - Pure Backward reads: continue reading further back until either the line/byte quota
///   is met or the start of the file is reached. The next read is anchored on the first
///   line's own offset, NOT the chunk's raw start: the formatter may have trimmed an
///   ambiguous leading fragment (its 3-newline heuristic), so the raw chunk start can sit
///   before the first trustworthy line. Anchoring on the raw start would skip re-fetching
///   that trimmed fragment entirely - a permanent gap in the file's content, not just an
///   inefficiency. Anchoring on the first line's offset re-includes it in the next chunk,
///   where it gets properly resolved (no shipped
///   formatter reports the first line itself as incomplete, so this anchor is correct
///   whether or not that flag is set).
///
/// The prefetch flag only matters for forward reads when lines=0 (unlimited mode) - it has
/// no equivalent for backward reads, which only ever chase an explicit line/byte quota.
bool Manager::startNextRead(const ChunkDescriptor& descriptor,
                            const std::optional<LineDescriptor>& firstLine,
                            const std::optional<LineDescriptor>& lastLine)
{
  // Stop conditions: user requested stop, or a read error occurred.
  if (_stopRequested || descriptor.isError)
  {
    return false;
  }

  if (descriptor.readBackward)
  {
    if (_readDirection == ReadDirection::BackThenForward)
    {
      // One-time phase transition: backward context collected, reset counters, and
      // continue forward. If the backward chunk's last line was truncated at the target
      // offset, restart forward reading at that line's start so it is fully reformatted.
      uint64_t nextReadPosition{CONTINUE_AT_CURRENT};
      if (lastLine && lastLine->isIncomplete && descriptor.fileOffset < lastLine->fileOffset)
      {
        nextReadPosition = lastLine->fileOffset;
      }

      _linesProcessed = 0;
      _bytesProcessed = 0;
      _readFuture = startRead(DEFAULT_CHUNK_SIZE, nextReadPosition);
      return true;
    }

    // Pure backward read: reached the start of the file - no more data to fetch.
    if (descriptor.fileOffset == 0)
    {
      return false;
    }

    // Otherwise chase the requested line/byte quota further back, exactly mirroring the
    // forward continuation policy below. Anchor on the first line's offset (falling back
    // to the chunk's raw start if the chunk produced no lines at all) - see the doc
    // comment above for why the raw start would create a gap.
    if (_linesProcessed < _requestedLines || _bytesProcessed < _requestedBytes)
    {
      const uint64_t nextReadPosition{firstLine ? firstLine->fileOffset
                                                : descriptor.fileOffset};
      _readFuture = startRead(DEFAULT_CHUNK_SIZE, nextReadPosition, /*readBackward=*/true);
      return true;
    }

    return false;
  }

  // Forward read: reaching end of file is a hard stop.
  if (descriptor.isLastChunk)
  {
    return false;
  }

  // If the last line is incomplete, restart at its offset so it can be completed.
  // We must not go back to the start of the line if this was the only line in this
  // chunk because that would cause an infinite loop.
  uint64_t nextReadPosition{CONTINUE_AT_CURRENT};
  if (lastLine && lastLine->isIncomplete)
  {
    nextReadPosition = descriptor.fileOffset < lastLine->fileOffset ? lastLine->fileOffset : CONTINUE_AT_CURRENT;
  }

  // If a line limit or size limit was requested, continue until we have enough lines/bytes.
  // Otherwise if no limits were requested, only continue if prefetch is enabled (CLI streaming mode).
  if (_linesProcessed < _requestedLines ||
      _bytesProcessed < _requestedBytes ||
      (_requestedLines == 0 && _requestedBytes == 0 && _isPrefetchEnabled))
  {
    _readFuture = startRead(DEFAULT_CHUNK_SIZE, nextReadPosition);
    return true;
  }

  return false;
}

// === HELPER FUNCTIONS ===

std::string Manager::detectInputType(const std::string& filePath)
{
  // Simple URL detection
  return filePath.starts_with("http://") || filePath.starts_with("https://") ? "http" : "file";
}

std::unique_ptr<ChunkReader> Manager::createChunkReader(const std::string& inputType)
{
  std::unique_ptr<ChunkReader> reader{};
  if (inputType == "file")
  {
    reader = std::make_unique<DiskChunkReader>();
  }
  else if (inputType == "http")
  {
    reader = std::make_unique<HttpChunkReader>();
  }

#ifndef NDEBUG
  if (const auto& wrapper{debugReaderWrapper()}; reader && wrapper)
  {
    reader = wrapper(std::move(reader));
  }
#endif

  return reader;
}

#ifndef NDEBUG
Manager::ReaderWrapper& Manager::debugReaderWrapper()
{
  static ReaderWrapper wrapper{};
  return wrapper;
}

void Manager::installDebugReaderWrapper(ReaderWrapper wrapper)
{
  debugReaderWrapper() = std::move(wrapper);
}
#endif

std::unique_ptr<Formatter> Manager::createFormatter(const std::string& formatType)
{
  if (formatType == "text")
  {
    return std::make_unique<PlainTextFormatter>();
  }
  if (formatType == "hex")
  {
    return std::make_unique<HexDumpFormatter>();
  }
  if (formatType == "strings")
  {
    return std::make_unique<StringsFormatter>();
  }
  return nullptr;
}

FileInfo Manager::getFileInfo(const std::string& filePath, const std::string& inputType)
{
  // "auto" is resolved here, exactly as start() resolves it. Without this the two
  // entry points accept different input-type vocabularies: start("auto") opens the
  // file happily while getFileInfo("auto") reports "Unknown input type", and a caller
  // that passes its config through to both — as the Qt print job does — silently gets
  // exists=false from one of them, and the print footer loses its page count.
  // guiwin32/jobs/PrintJob.cpp still hand-resolves "auto" before calling here, which is
  // redundant but harmless.
  const std::string resolved{inputType == "auto" ? detectInputType(filePath) : inputType};

  if (resolved == "file")
  {
    return DiskChunkReader::getFileInfo(filePath);
  }
  if (resolved == "http")
  {
    return HttpChunkReader::getFileInfo(filePath);
  }

  FileInfo info;
  info.exists = false;
  info.errorMessage = "Unknown input type: " + inputType;
  return info;
}

}
