#pragma once

#include <fstream>
#include "ChunkReader.h"
#include "FileInfo.h"

namespace fview
{
class DiskChunkReader: public ChunkReader
{
public:
  DiskChunkReader() = default;
  // Closing a stream throws only when its exceptions() mask is set, and this one's never is.
  ~DiskChunkReader() override  // NOLINT(bugprone-exception-escape)
  {
    close();
  }

  /// @brief Reader is moveable but not copyable.
  DiskChunkReader(const DiskChunkReader&) = delete;
  DiskChunkReader& operator=(const DiskChunkReader&) = delete;
  DiskChunkReader(DiskChunkReader&&) noexcept = default;
  DiskChunkReader& operator=(DiskChunkReader&&) noexcept = default;

  /// @brief Opens a file at the specified path and seeks to the given position.
  /// @param filePath The path to the file to open.
  /// @param position The position in the file to seek to after opening.
  /// @return A FileInfo object representing the opened file.
  FileInfo open(const std::string& filePath, uint64_t position) override;

  /// @brief Reads additional data in chunks of the specified size.
  /// @param chunkSize The number of bytes to read in this operation.
  /// @return chunk of data from the input file.
  ChunkPtr read(size_t chunkSize) override;

  /// @brief Reads additional data in chunks of the specified size.
  /// @param chunkSize The number of bytes to read in this operation.
  /// @return chunk of data from the input file.
  ChunkPtr read(size_t chunkSize, uint64_t position, bool readBackward) override;

  /// @brief Returns the latest file information.
  /// @return A FileInfo object representing the opened file.
  FileInfo info() override;

  /// @brief Closes the currently opened file and releases associated resources.
  void close() override;

  /// @brief Retrieves information about a file specified by its path.
  /// @param filePath The path to the file for which information is to be retrieved.
  /// @return A FileInfo object containing details about the specified file.
  static FileInfo getFileInfo(const std::string& filePath);

private:
  // Stateful members
  std::ifstream _file{};
  std::string _filePath{};
  uint64_t _fileSize{0};
  bool _isOpen{false};
};
}