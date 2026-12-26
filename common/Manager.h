#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <limits>
#include <memory>
#include <optional>
#include <queue>
#include <string>
#include <utility>
#include <vector>

#include "ChunkReader.h"
#include "FileInfo.h"
#include "Formatter.h"
#include "ReadDirection.h"

namespace fview
{
class Manager
{
public:
  /// @brief Makes the reader for a resolved input type ("file", "http"); nullptr for an
  /// unknown type.
  using ReaderFactory = std::function<std::unique_ptr<ChunkReader>(const std::string& inputType)>;

  /// @brief Manager is moveable but not copyable.
  Manager() = default;

  /// @brief A Manager whose readers come from @p readerFactory instead of the built-in
  /// file/http choice.
  /// @details The seam for fault injection: a test wraps the real reader in one that
  /// fails on demand (FaultInjectingChunkReader.h), which is the only way to reach
  /// the read-error paths of everything that consumes a Manager.
  explicit Manager(ReaderFactory readerFactory)
    : _readerFactory{std::move(readerFactory)}
  {}

#ifndef NDEBUG
  /// @brief Wraps a freshly made reader in another one.
  using ReaderWrapper = std::function<std::unique_ptr<ChunkReader>(std::unique_ptr<ChunkReader>)>;

  /// @brief Debug builds only: wrap every reader that every default-constructed Manager
  /// in this process makes — display, search, print and export each build their own, so
  /// a per-instance factory cannot reach them all.
  /// @details For a GUI's entry point and nothing else: set once, before any Manager
  /// exists (there is no locking), from a command-line flag, so that it is on only for
  /// the one process that was asked for it. It was an environment variable read in here
  /// first, and every Debug test run started from that shell inherited the fault.
  /// Release has no such function, so a call to it cannot compile there.
  static void installDebugReaderWrapper(ReaderWrapper wrapper);
#endif

  Manager(const Manager&) = delete;
  Manager& operator=(const Manager&) = delete;
  Manager(Manager&&) noexcept = default;
  Manager& operator=(Manager&&) noexcept = default;

  // wait() throws only for a future with no shared state, and valid() rules that out.
  ~Manager()  // NOLINT(bugprone-exception-escape)
  {
    if (_readFuture.valid())
    {
      _readFuture.wait();
      _readFuture = ChunkFuture{};
    }
    if (_reader)
    {
      _reader->close();
      _reader.reset();
    }
  }

  /// Manager class wraps file reading and formatting into a simple API.
  /// It manages the pipelining of reading and formatting in the background.
  /// The caller can repeatedly call getNext() to retrieve formatted data
  /// as it becomes available.
  /// This class is not thread-safe by design. It is intended to be used
  /// from a single thread which may be a worker thread in the application.
  /// To handle multiple files concurrently, create multiple Manager instances.

  /// @brief Start processing a file/URL with specified reader and formatter types
  /// @details
  /// This method open the file and starts reading in the background.
  /// To retrieve formatted data, call getNext() repeatedly until it returns an empty vector.
  /// @param filePath Path or URL to process
  /// @param inputType Reader type ("auto", "file", "http", etc.)
  /// @param formatType Formatter type ("text", "hex", etc.), or empty to reuse current formatter
  /// @param options Formatter options, may be empty to use defaults.
  /// @param startOffset File position to start reading at
  /// @param bytesToProcess Number of bytes to process, 0 = entire file
  /// @param linesToProcess Number of lines to format, 0 = no minimum
  /// @return FileInfo structure with metadata, empty on error
  /// @note Calling start() with empty formatter name is a way to set options but keep the same formatter.
  ///       A use pattern is: call setFormatterOptions() to set desired options, then call start() with
  ///       empty formatter type to apply the new options to the existing formatter and start processing.
  FileInfo start(const std::string& filePath,
                 const std::string& inputType = "auto",
                 const std::string& formatType = "text",
                 const FormatterOptions& options = FormatterOptions{},
                 uint64_t startOffset = 0,
                 uint64_t bytesToProcess = 0,
                 size_t linesToProcess = 0);

  /// @brief Restart reading at the given position
  /// @details This is used for scrolling or re-formating of incomplete lines
  /// @param position The position to start reading at
  /// @param bytesToProcess Number of bytes to process, 0 = no minimum
  /// @param linesToProcess Number of lines to format, 0 = no minimum
  /// @note This will block until the previous read completes, if a read is underway.
  /// @note lines and bytes requests are minimums. Normally reads are done in chunks
  /// and as chunks are formatted more lines/bytes may be produced.
  void restart(uint64_t position, uint64_t bytesToProcess, size_t linesToProcess, ReadDirection direction = ReadDirection::Forward);

  /// @brief Set formatter name and options.
  /// @details If the name is not empty, we delete the current formatter and create a new one.
  ///          We always set the options on the formatter (new or existing).
  /// @param name The name of the new formatter or empty to keep the current formatter.
  /// @param options Options to set on the formatter.
  /// @return true if the call was successful. The call fails when formatter name is not empty and the
  /// requested formatter cannot be creted of when the formatter name is empty but no formatter exists.
  /// @note If this call fails no formatting can be done until a valid formatter is set.
  bool setFormatter(const std::string& name, const FormatterOptions& options);

  /// @brief Checks if there is more data to retrieve.
  /// @details The caller can call start() then repeatedly call hasMore() and getNext()
  /// @return true if the caller should call getNext() to retrieve more data
  /// @note getNext() may return an empty vector even if hasMore() is true, just call getNext() again
  [[nodiscard]] bool hasMore() const;

  /// @brief Stop processing the current file
  /// @details This will prevent further reading and formatting during getNext() calls.
  /// The caller must still call getNext() until it returns an empty vector to drain any remaining data.
  void stop();

  /// @brief Get the latest file information
  /// @return FileInfo updated with the latesr informatio, like the file size.
  [[nodiscard]] FileInfo info() const;

  /// @brief The reader start() chose, after resolving "auto": "file" or "http".
  [[nodiscard]] const std::string& inputType() const
  {
    return _inputType;
  }

  /// @brief The current formatter's options with its defaults filled in — what it
  /// actually formats with, which a caller's request may not say. Runtime ('*') keys
  /// are not included; see Formatter::getOptions().
  [[nodiscard]] const FormatterOptions& formatterOptions() const
  {
    return _formatterOptions;
  }

  /// @brief Get the next batch of formatted blocks
  /// @details
  /// This method manages the pipelining of reading and formatting.
  /// For best results, call this method in a tight loop on a worker thread.
  /// It will block until data is available or processing is complete.
  /// @return Vector of formatted blocks, empty when processing is complete.
  FormattedBlockList getNext();

  /// @brief  Get file information without starting processing
  /// @param filePath File path or URL
  /// @param inputType Input type ("auto", "file", "http", etc.)
  /// @return FileInfo structure with metadata, empty on error
  static FileInfo getFileInfo(const std::string& filePath, const std::string& inputType);

  /// @brief Turn prefetch on or off.
  /// @param enable 'true' automatically reads the next chunk
  void enablePrefetch(bool enable)
  {
    _isPrefetchEnabled = enable;
  }

  /// @brief Check if prefertch is enabled
  /// @returns 'true' if enabled
  [[nodiscard]] bool isPrefetchEnabled() const
  {
    return _isPrefetchEnabled;
  }

#ifndef NDEBUG
  // In debug mode use a smaller block to force more reads and formatting cycles.
  // This is a deliberate bug-surfacing device, not merely a development-sized default:
  // chunk boundaries are where continuation, stitching and quota logic go wrong, and
  // 4 KB crosses hundreds of them where 4 MB crosses none. A defect that reproduces
  // only in Debug is therefore a real Release defect that Release is too coarse to
  // reach — treat "Debug only" as "caught early", never as "low severity". Do not
  // raise this value to make a symptom go away.
  static constexpr size_t DEFAULT_CHUNK_SIZE{4ULL * 1024ULL};
#else
  // In release mode use larger block for better performance
  static constexpr size_t DEFAULT_CHUNK_SIZE{4ULL * 1024ULL * 1024ULL};
#endif

  /// @brief The one place that maps a formatter name to an instance.
  /// @param formatType "text", "hex" or "strings"
  /// @returns the formatter, or nullptr for an unknown name
  ///
  /// Public because a settings dialog needs a formatter purely to ask it
  /// `getOptions()` — the only way to show the real option set with defaults,
  /// rather than whatever a previous save happened to write. It is a pure static
  /// factory with no Manager state behind it. Anything needing a formatter by
  /// name should call this rather than growing another if-chain.
  static std::unique_ptr<Formatter> createFormatter(const std::string& formatType);

private:
  // Read operations happen asynchronously
  ChunkFuture _readFuture{};

  // Core components
  ReaderFactory _readerFactory{&Manager::createChunkReader};
  std::unique_ptr<ChunkReader> _reader{};
  std::unique_ptr<Formatter> _formatter{};

  // "false" reads just the requested chunk.
  // "true" automatically reads the next, higher offset, chunk.
  // Note "true" probably makes no sense for backward read, caller's responsibility.
  bool _isPrefetchEnabled{false};

  // The reader start() chose, "auto" resolved
  std::string _inputType{};

  // Options to be appliet to the next newly created formatter
  std::string _formatType{"text"};
  FormatterOptions _formatterOptions{};

  // Processing parameters
  uint64_t _requestedBytes{0};
  size_t _requestedLines{0};
  uint64_t _bytesProcessed{0};
  size_t _linesProcessed{0};
  bool _stopRequested{false};
  ReadDirection _readDirection{ReadDirection::Forward};

  FileInfo _fileInfo{};

  static constexpr uint64_t CONTINUE_AT_CURRENT{0xffffffffffffffffULL};

  /// @brief Start reading at the current position or a requested new position
  /// @param readBytes How many bytes to read
  /// @param position At what position to start reading
  /// @return A future which will return the requested data chunk
  /// @note the default position is kinda ugly but the std limits max() clashes with macro
  ChunkFuture startRead(size_t readBytes = DEFAULT_CHUNK_SIZE, uint64_t position = CONTINUE_AT_CURRENT, bool readBackward = false);

  /// @brief Decide whether to continue reading, and if so, start the next read.
  /// @details
  /// Encapsulates the continuation policy for forward, backward, and BackThenForward reads.
  /// `firstLine`/`lastLine` are collected once per chunk (not per formatted block) by the
  /// caller: backward continuation only needs `firstLine` (the first line of the first
  /// block); forward/BackThenForward continuation only needs `lastLine` (the last line of
  /// the last block). When this returns true it has already started the next read
  /// (`_readFuture` is set) - the caller does not need to call startRead() itself.
  /// @param descriptor The just-completed chunk's descriptor.
  /// @param firstLine The first line produced across all blocks for this chunk, if any.
  /// @param lastLine The last line produced across all blocks for this chunk, if any.
  /// @return true if a new read was started (mirrors the resulting _readFuture.valid()).
  bool startNextRead(const ChunkDescriptor& descriptor,
                      const std::optional<LineDescriptor>& firstLine,
                      const std::optional<LineDescriptor>& lastLine);

  // Helper functions
  static std::string detectInputType(const std::string& filePath);
  static std::unique_ptr<ChunkReader> createChunkReader(const std::string& inputType);

#ifndef NDEBUG
  static ReaderWrapper& debugReaderWrapper();
#endif
};

}