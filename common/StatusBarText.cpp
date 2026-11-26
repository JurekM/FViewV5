#include "StatusBarText.h"

#include <algorithm>
#include <cctype>
#include <initializer_list>
#include <vector>

#include "FormatterOptionsImpl.h"
#include "Utilities.h"  // formatBytes

namespace fview
{

namespace
{
// UTF-8 bytes: the build sets no source character set (see Formatter::readErrorText()).
constexpr const char* ELLIPSIS{"\xE2\x80\xA6"};
constexpr const char* EM_DASH_SPACED{" \xE2\x80\x94 "};

std::string& part(StatusTexts& texts, StatusPart which)
{
  return texts[static_cast<size_t>(which)];
}

std::string wrapText(const StatusData& data)
{
  using namespace optionNames;
  if (data.autowrap)
  {
    return "Wrap: auto";
  }
  const auto& options{data.formatterOptions};
  if (const auto wrap{options.find(WRAP)}; wrap != options.end() && wrap->second == "true")
  {
    const auto width{options.find(WIDTH)};
    return width != options.end() && !width->second.empty() ? "Wrap: " + width->second
                                                            : std::string{"Wrap: on"};
  }
  return "Wrap: off";
}

std::string formatText(const std::string& name)
{
  std::string text{name};
  if (!text.empty())
  {
    text[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(text[0])));
  }
  return text;
}

int widest(std::initializer_list<const char*> candidates, const TextWidth& width)
{
  int result{0};
  for (const char* candidate : candidates)
  {
    result = std::max(result, width(candidate));
  }
  return result;
}
}  // namespace

StatusTexts statusTexts(const StatusData& data)
{
  StatusTexts texts{};
  part(texts, StatusPart::Encoding) = "UTF-8";
  if (!data.hasFile)
  {
    return texts;
  }

  part(texts, StatusPart::Job) = data.job;
  part(texts, StatusPart::OffsetSize) = formatBytes(data.topOffset) + " / " + formatBytes(data.totalSize);
  const uint64_t percent{0 < data.totalSize ? data.topOffset * 100 / data.totalSize : 0};
  part(texts, StatusPart::Percent) = std::to_string(percent) + "%";
  part(texts, StatusPart::Wrap) = wrapText(data);
  part(texts, StatusPart::Marks) = "Mark: " + std::to_string(data.bookmarkCount);
  part(texts, StatusPart::Format) = formatText(data.formatterName);
  return texts;
}

int statusPartTextWidth(StatusPart which, const TextWidth& width)
{
  // The widest each part can show. Sizes run to four digits before the point (1023.9 MB
  // rolls over to 1.0 GB), so that is the widest number; a terabyte file reads "1024.0 GB".
  switch (which)
  {
  case StatusPart::Message:    return 0;
  case StatusPart::Job:        return widest({"Print: 100%", "Export: 100%"}, width);
  case StatusPart::OffsetSize: return widest({"1023.9 MB / 1023.9 MB", "1023.9 GB / 1023.9 GB"}, width);
  case StatusPart::Percent:    return widest({"100%"}, width);
  case StatusPart::Wrap:       return widest({"Wrap: auto", "Wrap: 9999", "Wrap: off"}, width);
  case StatusPart::Marks:      return widest({"Mark: 99999"}, width);
  case StatusPart::Format:     return widest({"Text", "Hex", "Strings"}, width);
  // A space more: every other part is sized for text wider than it usually shows, so this,
  // sized for exactly what it shows, looked tight beside them.
  case StatusPart::Encoding:   return widest({"UTF-8 "}, width);
  case StatusPart::Count:      break;
  }
  return 0;
}

std::string readyMessage()
{
  return "Ready";
}

std::string searchingMessage()
{
  return "Searching...";
}

std::string bookmarkSearchWrappedMessage()
{
  return "Bookmark search wrapped";
}

std::string errorSearchWrappedMessage()
{
  return "Error search wrapped";
}

std::string unknownFormatterMessage(const std::string& requested, const std::string& used)
{
  return "Unknown formatter \"" + requested + "\", using \"" + used + "\"";
}

std::string shortenPath(const std::string& path, int maxWidth, const TextWidth& width)
{
  if (maxWidth <= 0 || width(path) <= maxWidth)
  {
    return path;
  }

  // Split on either separator, keeping the one the path uses.
  const char separator{path.find('\\') != std::string::npos ? '\\' : '/'};
  std::vector<std::string> pieces{};
  size_t start{0};
  for (size_t pos{path.find_first_of("\\/")}; pos != std::string::npos;
       pos = path.find_first_of("\\/", start))
  {
    pieces.push_back(path.substr(start, pos - start));
    start = pos + 1;
  }
  pieces.push_back(path.substr(start));
  if (pieces.size() < 3)
  {
    return path;  // root and file name only: nothing in the middle to drop
  }

  // Keep the root (empty for "/mnt/...") and as many trailing pieces as fit, most first.
  const std::string root{pieces.front() + separator + ELLIPSIS};
  std::string candidate{};
  for (size_t keep{pieces.size() - 2}; 1 <= keep; --keep)
  {
    candidate = root;
    for (size_t i{pieces.size() - keep}; i < pieces.size(); ++i)
    {
      candidate += separator + pieces[i];
    }
    if (width(candidate) <= maxWidth)
    {
      return candidate;
    }
  }
  return candidate;  // "root…\file", which the part clips
}

std::string openedMessage(const std::string& path, uint64_t size, const std::string& note,
                          int maxWidth, const TextWidth& width)
{
  const std::string tail{", " + formatBytes(size) + (note.empty() ? "" : EM_DASH_SPACED + note)};
  const std::string head{"Opened "};
  const int room{0 < maxWidth ? maxWidth - width(head) - width(tail) : 0};
  // No room at all still shortens as far as it can, rather than showing the whole path.
  return head + shortenPath(path, 0 < maxWidth ? std::max(room, 1) : 0, width) + tail;
}

namespace
{
std::string jobNoun(JobKind kind)
{
  return kind == JobKind::Print ? "Print" : "Export";
}

std::string withReadErrors(std::string message, const ReadErrorTally& readErrors)
{
  if (const std::string errors{summarizeReadErrors(readErrors)}; !errors.empty())
  {
    message += EM_DASH_SPACED + errors;
  }
  return message;
}

std::string failedMessage(JobKind kind, const std::string& error)
{
  // A job fails without an error message only when it was stopped.
  return error.empty() ? jobNoun(kind) + " cancelled" : jobNoun(kind) + " failed: " + error;
}
}  // namespace

std::string jobStartedMessage(JobKind kind)
{
  return kind == JobKind::Print ? "Printing..." : "Exporting...";
}

std::string jobProgressText(JobKind kind, uint64_t done, uint64_t total)
{
  const uint64_t percent{0 < total ? std::min(done, total) * 100 / total : 0};
  return jobNoun(kind) + ": " + std::to_string(percent) + "%";
}

std::string printFinishingMessage()
{
  return "Finishing print job...";
}

std::string printDoneMessage(bool success, size_t pages, const std::string& error,
                             const ReadErrorTally& readErrors)
{
  if (!success)
  {
    return failedMessage(JobKind::Print, error);
  }
  if (pages == 0)
  {
    return withReadErrors("Nothing to print", readErrors);
  }
  return withReadErrors("Printed " + formatCount(pages) + (pages == 1 ? " page" : " pages"), readErrors);
}

std::string exportDoneMessage(bool success, size_t lines, const std::string& error,
                              const ReadErrorTally& readErrors)
{
  if (!success)
  {
    return failedMessage(JobKind::Export, error);
  }
  return withReadErrors("Exported " + formatCount(lines) + (lines == 1 ? " line" : " lines"), readErrors);
}

std::string stopMenuText(JobKind kind)
{
  return "Stop " + jobNoun(kind);
}

std::string idleStopMenuText()
{
  return "Stop";
}

std::string jobRunningPrompt(JobKind kind, const std::string& path)
{
  return jobNoun(kind) + " of \"" + path + "\" is running. Stop it and exit?";
}

}  // namespace fview
