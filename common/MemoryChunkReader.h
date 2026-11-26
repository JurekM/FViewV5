#pragma once
// MemoryChunkReader.h -- a ChunkReader over bytes already in memory.
// The walk's tests read
// through it, and it is the reader clipboard data would use. Plugged in through Manager's
// ReaderFactory constructor.

#include <memory>
#include <string>

#include "ChunkReader.h"
#include "FileInfo.h"

namespace fview
{
/// @brief Reads a shared, read-only buffer, with the position rules DiskChunkReader follows.
/// @details Over a buffer, not a stream: the view, a Find, an export and a print each build
/// their own Manager, so their own reader, on their own threads. A std::stringstream has one
/// read position that concurrent readers would move under each other; a read-only buffer,
/// each reader keeping its own offset, needs no lock and no copy. The path given to open()
/// is not used: the buffer is the content.
class MemoryChunkReader : public ChunkReader
{
public:
  explicit MemoryChunkReader(std::shared_ptr<const std::string> buffer);

  FileInfo open(const std::string& filePath, uint64_t position = 0) override;
  ChunkPtr read(size_t chunkSize) override;
  ChunkPtr read(size_t chunkSize, uint64_t position, bool readBackward = false) override;
  FileInfo info() override;
  void close() override;

private:
  std::shared_ptr<const std::string> _buffer{};
  uint64_t _position{0};
  bool _isOpen{false};
};
}  // namespace fview
