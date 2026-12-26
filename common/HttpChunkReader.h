#pragma once

#include <utility>

#include "ChunkReader.h"
#include "FileInfo.h"

namespace fview
{
class HttpChunkReader: public ChunkReader
{
public:
  HttpChunkReader() = default;
  ~HttpChunkReader() override
  {
    close();
  }

  /// @brief HttpChunkReader is moveable but not copyable.
  HttpChunkReader(const HttpChunkReader&) = delete;
  HttpChunkReader& operator=(const HttpChunkReader&) = delete;
  HttpChunkReader(HttpChunkReader&&) = default;
  HttpChunkReader& operator=(HttpChunkReader&&) = default;

  /// @brief Opens a URL and prepares for reading from the specified position.
  /// @param url The URL to open.
  /// @param position The position in the file to start reading from.
  /// @return A FileInfo object representing the opened URL.
  FileInfo open(const std::string& url, uint64_t position) override;

  /// @brief Reads additional data in chunks of the specified size.
  /// @param chunkSize The number of bytes to read in this operation.
  /// @return A chunk of data from the input URL.
  ChunkPtr read(size_t chunkSize) override;

  /// @brief Reads additional data in chunks of the specified size.
  /// @param chunkSize The number of bytes to read in this operation.
  /// @return A chunk of data from the input URL.
  ChunkPtr read(size_t chunkSize, uint64_t position, bool readBackward) override;

  /// @brief Returns the latest file information.
  /// @return A FileInfo object representing the opened file.
  FileInfo info() override;

  /// @brief Closes the currently opened URL and releases associated resources.
  void close() override;

  // File information retrieval via HTTP HEAD request (static helper)
  static FileInfo getFileInfo(const std::string& url);

  /// @brief Compute the byte range for a backward read: chunkSize bytes ending at
  /// (not starting at) position, clamped so the range never starts before byte 0 or
  /// past the end of the file.
  /// @return {startOffset, actualChunkSize}
  [[nodiscard]] static std::pair<uint64_t, size_t> computeBackwardRange(
    uint64_t fileSize, uint64_t position, size_t chunkSize);

private:
  // Stateful members
  std::string _url{};
  uint64_t _fileSize{0};
  uint64_t _currentOffset{0};
  bool _isOpen{false};

  // Helper for stateful HTTP read
  ChunkPtr readMoreSync(size_t chunkSize);

  // The request itself; read() adds the error extent to whatever it returns.
  ChunkPtr readAtCurrentOffset(size_t chunkSize);
};
}