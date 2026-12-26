#pragma once

#include <algorithm>
#include <cstdint>
#include <future>
#include <memory>
#include <string>
#include <vector>

namespace fview
{
struct ChunkDescriptor
{
  uint64_t fileOffset{0};         // Byte offset in source file
  size_t byteCount{0};            // Number of bytes in chunk
  bool isLastChunk{false};        // End-of-file indicator
  bool isError{false};            // Error indicator
  bool readBackward{false};       // True if this chunk was read backward
  std::string errorMessage{};       // Empty or an error message

  // On a failed read, the bytes the error stands for, [errorStart, errorEnd): the range
  // the read asked for. Not the bytes delivered -- byteCount says that, and it is 0. The
  // error line covers this range. See setErrorExtent().
  uint64_t errorStart{0};
  uint64_t errorEnd{0};
};

/// @brief Record which bytes a failed read stands for, so its error line can take that
/// place in the file like any other line.
/// @details Exactly the range the read asked for, in either direction, and no more. A
/// failure says nothing about the bytes beside it: a bad sector or a dropped HTTP range
/// costs one chunk, and the next read — the only evidence there will be, as nothing
/// retries — decides whether its neighbours are readable. An earlier rule stretched a
/// failure to the end of the file (forward) or the start (backward); that hid readable
/// data, and which data depended on how the user had reached the failure.
///
/// It also sets isLastChunk to whether the range reaches the end of the file, which is
/// what makes the error line the file's last line. Without that a view at the end of the
/// file asked for more, got an empty error the cache rightly discarded, and asked again
/// every few milliseconds, indefinitely.
/// @param start First byte the read asked for.
/// @param bytes How many it asked for. Clamped to the file.
inline void setErrorExtent(ChunkDescriptor& descriptor, uint64_t start, uint64_t bytes,
                           uint64_t fileSize)
{
  // Parenthesized: some including translation units get windows.h's min/max macros.
  descriptor.errorStart = (std::min)(start, fileSize);
  descriptor.errorEnd = (std::min)(descriptor.errorStart + bytes, fileSize);
  descriptor.isLastChunk = fileSize <= descriptor.errorEnd;
}

struct Chunk
{
  ChunkDescriptor descriptor{};
  std::vector<uint8_t> data{};   // Binary chunk data
};

using ChunkPtr = std::shared_ptr<Chunk>;
using ChunkFuture = std::future<ChunkPtr>;
}
