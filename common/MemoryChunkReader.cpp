#include "MemoryChunkReader.h"

#include <algorithm>
#include <cstring>

namespace fview
{
MemoryChunkReader::MemoryChunkReader(std::shared_ptr<const std::string> buffer)
  : _buffer{buffer ? std::move(buffer) : std::make_shared<const std::string>()}
{}

FileInfo MemoryChunkReader::open(const std::string& /*filePath*/, uint64_t position)
{
  _isOpen = true;
  _position = std::min<uint64_t>(position, _buffer->size());
  return info();
}

FileInfo MemoryChunkReader::info()
{
  return FileInfo{_buffer->size(), _isOpen, _isOpen ? "" : "Not open"};
}

void MemoryChunkReader::close()
{
  _isOpen = false;
  _position = 0;
}

// The same position rules as DiskChunkReader::read(chunkSize, position, readBackward): a
// backward read ends at position and is shortened at the start of the buffer; a forward read
// starts at position, or ends at the end when position is at or past it.
ChunkPtr MemoryChunkReader::read(size_t chunkSize, uint64_t position, bool readBackward)
{
  const uint64_t size{_buffer->size()};
  if (readBackward)
  {
    position = std::min(position, size);
    chunkSize = static_cast<size_t>(std::min<uint64_t>(chunkSize, position));
    position -= chunkSize;
  }
  else
  {
    chunkSize = static_cast<size_t>(std::min<uint64_t>(chunkSize, size));
    position = size <= position ? size - chunkSize : position;
  }
  _position = position;

  auto chunk{read(chunkSize)};
  chunk->descriptor.readBackward = readBackward;
  return chunk;
}

ChunkPtr MemoryChunkReader::read(size_t chunkSize)
{
  auto chunk{std::make_shared<Chunk>()};
  auto& descriptor{chunk->descriptor};
  const uint64_t size{_buffer->size()};

  if (!_isOpen)
  {
    descriptor.isError = true;
    descriptor.errorMessage = "ERROR: Not open";
    setErrorExtent(descriptor, _position, chunkSize, size);
    return chunk;
  }

  descriptor.fileOffset = _position;
  descriptor.byteCount = static_cast<size_t>(std::min<uint64_t>(chunkSize, size - _position));
  chunk->data.resize(descriptor.byteCount);
  if (0 < descriptor.byteCount)
  {
    std::memcpy(chunk->data.data(), _buffer->data() + _position, descriptor.byteCount);
  }
  _position += descriptor.byteCount;
  descriptor.isLastChunk = size <= _position;
  return chunk;
}
}  // namespace fview
