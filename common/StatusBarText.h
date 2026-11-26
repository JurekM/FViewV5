// StatusBarText.h
// What the status bar says, for both GUIs: the parts in display order, each part's text, the
// widest text each part can show (its fixed width is measured from that), and the messages.
// A GUI only creates the parts,
// measures text and draws; nothing here knows a window system, so the two platforms cannot
// drift apart in what they show.

#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>

#include "Formatter.h"       // FormatterOptions
#include "ReadErrorTally.h"

namespace fview
{

/// The status bar's parts, left to right. Both GUIs build their parts by walking this.
enum class StatusPart : size_t
{
  Message,     ///< The latest message; takes what is left and stretches with the window
  Job,         ///< "Print: 42%" while a background job runs, otherwise empty
  OffsetSize,  ///< "1.2 MB / 1.4 MB"
  Percent,     ///< "42%"
  Wrap,        ///< "Wrap: auto" / "Wrap: 100" / "Wrap: on" / "Wrap: off"
  Marks,       ///< "Mark: 3"
  Format,      ///< "Text" / "Hex" / "Strings"
  Encoding,    ///< "UTF-8"
  Count
};

inline constexpr size_t STATUS_PART_COUNT{static_cast<size_t>(StatusPart::Count)};

/// Everything the fixed parts are made from.
struct StatusData
{
  bool hasFile{false};
  uint64_t topOffset{0};
  uint64_t totalSize{0};
  bool autowrap{false};                ///< View > Wrap
  FormatterOptions formatterOptions{}; ///< the current formatter's stored options (fixed wrap)
  size_t bookmarkCount{0};
  std::string formatterName{};
  std::string job{};                   ///< the job part's text, already formatted; empty when idle
};

using StatusTexts = std::array<std::string, STATUS_PART_COUNT>;

/// @brief Every fixed part's text. The message part is left empty: messages are set apart.
/// @details With no file open every part is empty except the encoding, which is a constant.
[[nodiscard]] StatusTexts statusTexts(const StatusData& data);

/// Width of a UTF-8 string in the caller's font and units -- pixels, logical or device.
using TextWidth = std::function<int(const std::string&)>;

/// @brief The width of the widest text @p part can show, measured with @p width -- what a
///        fixed part is sized from, before the platform adds its frame. 0 for the message.
[[nodiscard]] int statusPartTextWidth(StatusPart part, const TextWidth& width);

/// @brief The message when no file is open: at startup and after File > Close.
[[nodiscard]] std::string readyMessage();

/// @brief The message when a Find or Mark All starts, so the status line does not go on
///        showing something unrelated while it runs.
[[nodiscard]] std::string searchingMessage();

/// @brief The message when Bookmarks > Next or Previous wraps.
[[nodiscard]] std::string bookmarkSearchWrappedMessage();

/// @brief The message when Edit > Next Error or Previous Error wraps within the cache.
[[nodiscard]] std::string errorSearchWrappedMessage();

/// @brief Shorten @p path from the middle to fit @p maxWidth, keeping its root and its file
///        name: "D:\GIT\…\file.txt". Whole directories are dropped, nearest the root first,
///        and the path's own separator is kept. Returned whole when it fits or when
///        @p maxWidth is not positive (nothing measured yet); "root…file" when even that
///        does not fit, which the part then clips.
[[nodiscard]] std::string shortenPath(const std::string& path, int maxWidth,
                                      const TextWidth& width);

/// @brief `Unknown formatter "bogus", using "text"` -- the command line named a formatter
///        that does not exist. Said alone with no file, and after "Opened ..." with one.
[[nodiscard]] std::string unknownFormatterMessage(const std::string& requested,
                                                  const std::string& used);

/// @brief "Opened <path>, 42.1 KB", then " — <note>" when @p note is not empty. The path is
///        what gives way to fit @p maxWidth, so the size and the note always show whole.
[[nodiscard]] std::string openedMessage(const std::string& path, uint64_t size,
                                        const std::string& note, int maxWidth,
                                        const TextWidth& width);

// --- The background job -----------------------------
// One job at a time, a print or an export. Everything it says, in the job part, the message
// part, the File menu and the exit prompt, is worded here, once.

enum class JobKind
{
  Print,
  Export,
};

/// @brief The message part when a job starts: "Printing..." / "Exporting...".
[[nodiscard]] std::string jobStartedMessage(JobKind kind);

/// @brief The job part while it runs: "Print: 42%", from @p done of @p total bytes.
[[nodiscard]] std::string jobProgressText(JobKind kind, uint64_t done, uint64_t total);

/// @brief The message part once a print's pages are rendered and it is being handed over.
[[nodiscard]] std::string printFinishingMessage();

/// @brief How a print ended: "Printed 40 pages", "Nothing to print", "Print cancelled" or
///        "Print failed: <error>", with any read errors after an em dash.
/// @param error empty when it did not fail; a job fails without one only when stopped
[[nodiscard]] std::string printDoneMessage(bool success, size_t pages, const std::string& error,
                                           const ReadErrorTally& readErrors);

/// @brief How an export ended: "Exported 1,234 lines", "Export cancelled" or
///        "Export failed: <error>", with any read errors after an em dash.
[[nodiscard]] std::string exportDoneMessage(bool success, size_t lines, const std::string& error,
                                            const ReadErrorTally& readErrors);

/// @brief File > Stop's text: "Stop Print" / "Stop Export" while a job runs.
[[nodiscard]] std::string stopMenuText(JobKind kind);

/// @brief File > Stop's text when no job runs: "Stop", disabled.
[[nodiscard]] std::string idleStopMenuText();

/// @brief Asked on exit while a job runs: `Print of "<path>" is running. Stop it and exit?`
[[nodiscard]] std::string jobRunningPrompt(JobKind kind, const std::string& path);

}  // namespace fview
