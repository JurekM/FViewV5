#pragma once

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <limits>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "ChunkReader.h"
#include "Manager.h"

namespace fview
{

/// @brief How far a fault reaches.
enum class FaultReach
{
  /// Only a read whose range covers a fault fails. A bad sector: the reads beside it
  /// succeed, which is what lets a caller try the next chunk and get text back.
  Covering,
  /// A read covering a fault fails, and so does every read starting after the first fault.
  /// A device that has died: nothing past the failure can be read.
  FromFirstFault,
};

/// @brief A ChunkReader that forwards to a real one and turns reads touching chosen byte
/// offsets into read errors.
/// @details The read-error paths — a disk going away mid-file, a bad sector — cannot be
/// reached on demand with a real file, so without this nothing tests them. It is handed to
/// Manager through its ReaderFactory constructor.
///
/// A read covers a fault when `fileOffset <= fault < fileOffset + byteCount`; reads are
/// half-open, so a 1000-byte read at 7000 does not touch a fault at 8000. FaultReach says
/// whether the reads after a fault fail too.
///
/// The failed chunk keeps its fileOffset, reports no bytes and `isError`, and gets the
/// error extent every reader gives a failure (setErrorExtent(), which also decides
/// `isLastChunk`) — the shape of DiskChunkReader's I/O-error branch.
///
/// setHealed(true) turns every fault off for the whole process until it is turned back on,
/// so a person can watch Refresh read a failed range again (Help > Heal Read Faults in a
/// Debug GUI). It is process-wide because each Manager builds its own reader.
///
/// Header-only on purpose: tests include it in every configuration, and the only shipping
/// code that uses it is each GUI's entry point and Help menu, in Debug (see
/// injectReadFaultsAt()), so a Release binary never contains it.
class FaultInjectingChunkReader : public ChunkReader
{
public:
  FaultInjectingChunkReader(std::unique_ptr<ChunkReader> inner, std::vector<uint64_t> faults,
                            FaultReach reach = FaultReach::Covering)
    : _inner{std::move(inner)}
    , _faults{std::move(faults)}
    , _reach{reach}
  {
    std::sort(_faults.begin(), _faults.end());
  }

  FaultInjectingChunkReader(std::unique_ptr<ChunkReader> inner, uint64_t fault,
                            FaultReach reach = FaultReach::Covering)
    : FaultInjectingChunkReader{std::move(inner), std::vector<uint64_t>{fault}, reach}
  {}

  FileInfo open(const std::string& filePath, uint64_t position = 0) override
  {
    return _inner->open(filePath, position);
  }

  ChunkPtr read(size_t chunkSize) override
  {
    return inject(_inner->read(chunkSize));
  }

  ChunkPtr read(size_t chunkSize, uint64_t position, bool readBackward = false) override
  {
    return inject(_inner->read(chunkSize, position, readBackward));
  }

  FileInfo info() override
  {
    return _inner->info();
  }

  void close() override
  {
    _inner->close();
  }

  /// @returns how many reads were turned into errors so far — lets a test prove the
  /// fault actually fired, rather than passing because the walk never got that far.
  [[nodiscard]] size_t faultsInjected() const
  {
    return _faultsInjected;
  }

  /// @brief Turn every fault in the process off (true) or back on (false).
  static void setHealed(bool healed)
  {
    healedFlag().store(healed);
  }

  [[nodiscard]] static bool isHealed()
  {
    return healedFlag().load();
  }

private:
  static std::atomic<bool>& healedFlag()
  {
    static std::atomic<bool> healed{false};
    return healed;
  }

  /// @returns the fault the range [start, end) touches, if any.
  [[nodiscard]] std::optional<uint64_t> faultTouching(uint64_t start, uint64_t end) const
  {
    for (const uint64_t fault : _faults)
    {
      if (start <= fault && fault < end)
      {
        return fault;
      }
    }
    if (_reach == FaultReach::FromFirstFault && !_faults.empty() && _faults.front() <= start)
    {
      return _faults.front();
    }
    return std::nullopt;
  }

  ChunkPtr inject(ChunkPtr chunk)
  {
    if (!chunk || chunk->descriptor.isError || isHealed())
    {
      return chunk;
    }

    auto& descriptor{chunk->descriptor};
    if (const auto fault{faultTouching(descriptor.fileOffset,
                                       descriptor.fileOffset + descriptor.byteCount)})
    {
      ++_faultsInjected;
      // The range the inner reader actually read, captured before it is discarded.
      setErrorExtent(descriptor, descriptor.fileOffset, descriptor.byteCount, _inner->info().fileSize);
      chunk->data.clear();
      descriptor.byteCount = 0;
      descriptor.isError = true;
      descriptor.errorMessage = "Injected read error at offset " + std::to_string(*fault);
    }
    return chunk;
  }

  std::unique_ptr<ChunkReader> _inner{};
  std::vector<uint64_t> _faults{};
  FaultReach _reach{FaultReach::Covering};
  size_t _faultsInjected{0};
};

/// @brief Parse a `--fault-at` value: decimal byte offsets separated by commas, e.g.
/// "8000,50000". @returns nullopt when any item is empty or not a plain decimal number.
/// @details Outside the Debug guard so tests can reach it; only Debug GUIs call it.
[[nodiscard]] inline std::optional<std::vector<uint64_t>> parseFaultOffsets(std::string_view text)
{
  std::vector<uint64_t> offsets{};
  while (true)
  {
    const size_t comma{text.find(',')};
    const std::string_view item{text.substr(0, comma)};
    if (item.empty())
    {
      return std::nullopt;
    }
    uint64_t value{0};
    for (const char digit : item)
    {
      if (digit < '0' || '9' < digit)
      {
        return std::nullopt;
      }
      const auto units{static_cast<uint64_t>(digit - '0')};
      if (((std::numeric_limits<uint64_t>::max)() - units) / 10 < value)
      {
        return std::nullopt;  // would overflow
      }
      value = value * 10 + units;
    }
    offsets.push_back(value);
    if (comma == std::string_view::npos)
    {
      return offsets;
    }
    text.remove_prefix(comma + 1);
  }
}

#ifndef NDEBUG
/// @brief Debug builds only: make every read in this process that covers one of @p offsets
/// fail.
/// @details Lets a person see what a running GUI does with a read error, which the unit
/// tests cannot show. Called from each GUI's entry point for its `--fault-at` flag and from
/// nowhere else: a flag reaches only the process it was given to, where an environment
/// variable reached every test run started from the same shell.
inline void injectReadFaultsAt(std::vector<uint64_t> offsets)
{
  Manager::installDebugReaderWrapper(
    [offsets = std::move(offsets)](std::unique_ptr<ChunkReader> reader) -> std::unique_ptr<ChunkReader>
    {
      return std::make_unique<FaultInjectingChunkReader>(std::move(reader), offsets);
    });
}
#endif
}  // namespace fview
