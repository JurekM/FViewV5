#pragma once

#include "Chunk.h"
#include "FileInfo.h"

namespace fview
{
class ChunkReader
{
public:
  virtual ~ChunkReader() = default;

  /// @brief Reader is moveable but not copyable.
  ChunkReader(const ChunkReader&) = delete;
  ChunkReader& operator=(const ChunkReader&) = delete;
  ChunkReader(ChunkReader&&) = default;
  ChunkReader& operator=(ChunkReader&&) = default;

  /// @brief Opens a file at the specified path and position for later reading.
  /// @param filePath The path to the file to open.
  /// @param position The position within the file to start from. Defaults to 0.
  /// @return A FileInfo object representing the opened file.
  virtual FileInfo open(const std::string& filePath, uint64_t position = 0) = 0;

  /// @brief Read next chunk from current position.
  /// @details Advances internal position automatically
  /// @param chunkSize The size of the chunk to read, in bytes.
  /// @return A chunk of data from the input file.
  /// @note It is the caller's responsibility to avoid overlapping reads.
  virtual ChunkPtr read(size_t chunkSize) = 0;

  /// @brief Read next chunk from new position.
  /// @details Advances internal position automatically
  /// @param chunkSize The size of the chunk to read, in bytes.
  /// @param position The position within the file to read from.
  /// @param readBackward If true, read data ending at 'position' instead of starting at 'position'.
  /// @return A chunk of data from the input file.
  /// @note It is the caller's responsibility to avoid overlapping reads.
  /// @note The implementation is expected to try to actually read data.
  /// If the position at the end of the file or beyond, the read should
  /// start earlier. However, if 'position' is inside the file, the read
  /// should start exactly at 'position'.
  /// @note For reading backward the implementation must not read beyond position.
  /// If necessary the actual buffer read should be smaller. This is symmetric to reading
  /// forward, where the implementation must start at position and not read beyond the
  /// end of the file. Here the implementation must pay attention to the start of the file
  /// and must include the last byte before position.
  virtual ChunkPtr read(size_t chunkSize, uint64_t position, bool readBackward = false) = 0;

  /// @brief Return the latest file information.
  /// @return A FileInfo object representing the opened file.
  /// @note Reader may internally update file information, this will return the latest.
  virtual FileInfo info() = 0;

  /// @brief Close the file/connection amd release resources.
  virtual void close() = 0;

protected:
  // Default constructor for derived classes
  ChunkReader() = default;
};
}