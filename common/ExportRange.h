#pragma once
// ExportRange.h -- the export walk, shared by fviewcli and the GUIs' Export.
// Start (with find and before),
// filter and limit, in that order,
// written to a std::ostream, so the two programs cannot write different bytes.

#include <cstdint>
#include <functional>
#include <optional>
#include <ostream>
#include <string>

#include "Bookmarks.h"
#include "Manager.h"
#include "ReadErrorTally.h"

namespace fview
{

class CommandLine;

/// What to export, in the order it is applied. Empty or 0 means "not asked for".
struct ExportRange
{
  // 1. Start: the line containing `position`, or formatted line `line` (from 1) -- each
  //    counted back from the end when asked. Then on to the first line containing `find`,
  //    then `before` lines up, from whichever start it is.
  uint64_t position{0};
  bool positionFromEnd{false};  ///< `position` counts back from the end
  uint64_t line{0};             ///< 0 = not asked for: `position` says where
  bool lineFromEnd{false};      ///< `line` counts back from the end: the last `line` lines
  std::string find{};
  size_t before{0};

  // 2. Filter: write only the lines containing `matching`, after formatting. Error lines are
  //    always written: they stand for bytes that could not be read.
  std::string matching{};
  bool matchCase{false};  ///< for both find and matching

  // 3. Limit: stop after this many lines written, or once a line starts this many bytes past
  //    the output's first line. Only these limit: a start never does.
  size_t count{0};
  uint64_t bytes{0};

  // 4. Bookmarks (the GUIs' Export > Bookmarked lines): when set, write only the lines that
  //    hold a bookmark, and an error line only when its range holds one -- the bookmarked
  //    line could not be read. Unlike `matching`, where nothing says which error lines
  //    mattered, here we know. bookmarkedRange() also bounds the walk to the marks.
  std::optional<Bookmarks> bookmarks{};
};

/// @brief The range that exports exactly the lines @p bookmarks marks, reading only from the
///        first mark's line through the last's.
[[nodiscard]] ExportRange bookmarkedRange(const Bookmarks& bookmarks);

struct ExportResult
{
  uint64_t start{0};      ///< the offset of the first line written: where the start steps ended
  std::optional<uint64_t> foundAt{};  ///< the line `find` found, when it was asked for and did
  size_t linesWritten{0};
  bool found{true};       ///< false when `find` found nothing, `matching` matched nothing, or the
                          ///< start asked for is past the end
  bool startPastEnd{false};  ///< `line` or `position` is past the end: nothing to write
  uint64_t linesInFile{0};   ///< with startPastEnd from `line`: how many lines there are
  bool stopped{false};    ///< shouldStop() ended it
  ReadErrorTally readErrors{};
  std::string error{};    ///< a write failure; empty otherwise
};

/// Where a start landed: fviewcli writes from it, the viewer opens at it --
/// one resolution, so the two cannot land on different lines.
struct StartResult
{
  uint64_t start{0};                  ///< the first line: after the find and `before`, if asked
  std::optional<uint64_t> foundAt{};  ///< the line `find` found
  bool found{true};                   ///< false: `find` found nothing, or the start is past the end
  bool startPastEnd{false};           ///< `line` or `position` is past the end
  uint64_t linesInFile{0};            ///< with startPastEnd from `line`: how many lines there are
  bool stopped{false};                ///< shouldStop() ended it
  ReadErrorTally readErrors{};        ///< what the find skipped
};

/// @brief Resolve the start @p range asks for -- `line` or `position`, then `find`, then
///        `before` -- with @p manager already started on the input. Without `find` and when it
///        finds nothing, `start` is where the find would have begun.
[[nodiscard]] StartResult findStart(Manager& manager, const ExportRange& range,
                                    const std::function<bool()>& shouldStop = {});

/// @brief What the command line asks for: its start, find, filter and limit options -- read
///        by fviewcli for all of them and by the viewer for the start.
[[nodiscard]] ExportRange rangeFrom(const CommandLine& commandLine);

/// @brief Whether @p range asks for a start other than the top: --line, --position, --find
///        or --before. The viewer resolves one only then.
[[nodiscard]] bool asksForStart(const ExportRange& range);

/// @brief The start as it was asked for: "line 123", "line -20", "position 9663676416",
///        "position -4096"; empty when neither was.
[[nodiscard]] std::string describeStart(const ExportRange& range);

/// @brief "line 1235 is past the end (533 lines)" -- fviewcli's stderr and the viewer's
///        status line say it in the same words.
[[nodiscard]] std::string startPastEndText(const ExportRange& range, const StartResult& start,
                                           uint64_t fileSize);

/// @brief Write the formatted lines @p range asks for to @p out, each as its text and "\n",
///        a failed read as "ERROR: <text>\n" in its place.
/// @param manager already started on the input (Manager::start()), so the caller has found
///        out it opens before it opens the output; this walk positions it as it needs.
/// @param shouldStop polled between lines: the GUI's Stop. Empty = never.
/// @param progress told bytes done of bytes to process, as the walk goes. Empty = not told.
[[nodiscard]] ExportResult exportRange(Manager& manager, const ExportRange& range, std::ostream& out,
                                       const std::function<bool()>& shouldStop = {},
                                       const std::function<void(uint64_t done, uint64_t total)>& progress = {});

}  // namespace fview
