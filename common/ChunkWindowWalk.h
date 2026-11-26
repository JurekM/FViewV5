#pragma once

#include <cstdint>
#include <functional>

#include "FormattedData.h"
#include "Manager.h"

namespace fview
{

/// @brief How a walkChunkWindows() call ended.
enum class WalkEnd
{
  Completed,  ///< Reached end of file, or there was nothing further to read.
  Stopped,    ///< shouldStop() cut the walk short.
};

/// @brief Walk formatted lines across a file one chunk-window at a time, calling
/// @p onLine for every line that actually belongs to the file (not a re-read overlap
/// or a chunk-boundary fragment), until end of file or @p shouldStop() says to give up.
/// @details Mirrors SearchEngine::findAll()'s walk (common/SearchEngine.cpp): prefetch
/// stays off (the caller is responsible for that — this function never touches it), so
/// memory is O(one chunk), not O(file), as in findAll.
/// A line whose chunk was cut mid-line (isIncomplete, not EOF, past the window start)
/// is not handed to @p onLine at all — the next window re-reads it whole from its own
/// start, so no line is ever split across two calls the way a naive nextOffset() restart
/// would split it.
///
/// A read error does not end the walk. A failed read arrives as one error line covering
/// the range that read asked for (see setErrorExtent() in Chunk.h); it is handed to
/// @p onLine like any other line — a print or export puts it on the page, a count counts
/// it, a caller tallying errors sees isErrorMessage — and the walk carries on from the end
/// of that range. Each chunk is tried once; nothing is retried. Stopping instead turned
/// one bad spot into the loss of everything after it.
/// @returns how the walk ended; see WalkEnd.
template <typename OnLine>
[[nodiscard]] WalkEnd walkChunkWindows(Manager& manager, uint64_t startOffset,
                                       const std::function<bool()>& shouldStop, OnLine&& onLine)
{
  uint64_t windowStart{startOffset};

  while (true)
  {
    const FormattedBlockList blocks{manager.getNext()};
    if (blocks.empty())
    {
      return WalkEnd::Completed;
    }

    uint64_t nextOffset{windowStart};
    bool reachedEndOfFile{false};
    bool rereadCutLine{false};
    bool stopped{false};
    bool failed{false};  // this window's read failed; carry on past its range

    for (const auto& block : blocks)
    {
      if (!block)
      {
        continue;
      }
      for (size_t i{0}; i < block->lines.size(); ++i)
      {
        if (shouldStop && shouldStop())
        {
          stopped = true;
          break;
        }

        const auto line{block->getLine(i)};

        // First, so no other rule can drop it: the caller must always see the error.
        // Manager reads nothing after a failed chunk, so it is this window's last line.
        if (line.information.isErrorMessage)
        {
          onLine(line);
          nextOffset = line.information.nextOffset();
          reachedEndOfFile = reachedEndOfFile || line.information.isEndOfFile;
          failed = true;
          break;
        }

        // Skip lines that belong to the re-formatted overlap before windowStart.
        if (line.information.fileOffset < windowStart)
        {
          continue;
        }

        // A line cut short by the chunk boundary: re-read it whole from its own
        // start next window, rather than splitting it via nextOffset(). When the
        // fragment already fills the entire window (fileOffset == windowStart, a
        // line longer than a chunk), fall through and consume it as-is — advancing
        // is better than never terminating.
        if (line.information.isIncomplete && !line.information.isEndOfFile
            && windowStart < line.information.fileOffset)
        {
          nextOffset = line.information.fileOffset;
          rereadCutLine = true;
          break;
        }

        onLine(line);

        nextOffset = line.information.nextOffset();
        reachedEndOfFile = reachedEndOfFile || line.information.isEndOfFile;
      }
      if (stopped || rereadCutLine || failed)
      {
        break;
      }
    }

    if (stopped)
    {
      return WalkEnd::Stopped;
    }
    if (reachedEndOfFile || nextOffset <= windowStart)
    {
      return WalkEnd::Completed;
    }

    windowStart = nextOffset;
    manager.restart(windowStart, 0, 0);
  }
}

}  // namespace fview
