#include <gtest/gtest.h>

#include "StatusBarText.h"

using namespace fview;

namespace
{
// One unit per byte: readable expectations, and every path here is ASCII.
const TextWidth CHARS{[](const std::string& text) { return static_cast<int>(text.size()); }};

const std::string& text(const StatusTexts& texts, StatusPart part)
{
  return texts[static_cast<size_t>(part)];
}

StatusData openFile()
{
  StatusData data{};
  data.hasFile = true;
  data.topOffset = 1258291;   // 1.2 MB
  data.totalSize = 2936013;   // 2.8 MB
  data.bookmarkCount = 3;
  data.formatterName = "text";
  return data;
}
}  // namespace

// The parts both GUIs show: Windows' wording with
// "Mark:" for "BK:" and lower-case wrap values.
TEST(StatusBarTextTests, Parts_ReadAsTheDesignSays)
{
  const StatusTexts texts{statusTexts(openFile())};
  EXPECT_EQ("", text(texts, StatusPart::Message));
  EXPECT_EQ("", text(texts, StatusPart::Job));
  EXPECT_EQ("1.2 MB / 2.8 MB", text(texts, StatusPart::OffsetSize));
  EXPECT_EQ("42%", text(texts, StatusPart::Percent));
  EXPECT_EQ("Wrap: off", text(texts, StatusPart::Wrap));
  EXPECT_EQ("Mark: 3", text(texts, StatusPart::Marks));
  EXPECT_EQ("Text", text(texts, StatusPart::Format));
  EXPECT_EQ("UTF-8", text(texts, StatusPart::Encoding));
}

TEST(StatusBarTextTests, NoFile_LeavesOnlyTheEncoding)
{
  const StatusTexts texts{statusTexts(StatusData{})};
  for (size_t i{0}; i < STATUS_PART_COUNT; ++i)
  {
    if (static_cast<StatusPart>(i) != StatusPart::Encoding)
    {
      EXPECT_EQ("", texts[i]) << "part " << i;
    }
  }
  EXPECT_EQ("UTF-8", text(texts, StatusPart::Encoding));
}

// View > Wrap wins; otherwise the formatter's own fixed wrap, with its width when it has one.
TEST(StatusBarTextTests, Wrap_AutoThenFixedWidthThenOnThenOff)
{
  StatusData data{openFile()};
  data.formatterOptions["wrap:bool"] = "true";
  data.formatterOptions["width:int"] = "100";
  EXPECT_EQ("Wrap: 100", text(statusTexts(data), StatusPart::Wrap));

  data.formatterOptions.erase("width:int");
  EXPECT_EQ("Wrap: on", text(statusTexts(data), StatusPart::Wrap));

  data.autowrap = true;
  EXPECT_EQ("Wrap: auto", text(statusTexts(data), StatusPart::Wrap));
}

TEST(StatusBarTextTests, PercentAndSize_FollowTheFile)
{
  StatusData data{openFile()};
  data.totalSize = 0;
  EXPECT_EQ("0%", text(statusTexts(data), StatusPart::Percent));

  data.topOffset = 13392521400ULL;  // a 13.4 GB file at its end
  data.totalSize = 13392521400ULL;
  EXPECT_EQ("100%", text(statusTexts(data), StatusPart::Percent));
  EXPECT_EQ("12.5 GB / 12.5 GB", text(statusTexts(data), StatusPart::OffsetSize));
}

// A fixed part is measured from the widest text it can show, so nothing shown is wider.
TEST(StatusBarTextTests, PartWidth_CoversEveryTextThePartShows)
{
  StatusData data{openFile()};
  data.topOffset = 1073636966;   // 1023.9 MB
  data.totalSize = 1073636966;
  data.bookmarkCount = 99999;
  data.formatterName = "strings";
  data.autowrap = true;
  const StatusTexts texts{statusTexts(data)};
  for (size_t i{1}; i < STATUS_PART_COUNT; ++i)
  {
    EXPECT_LE(CHARS(texts[i]), statusPartTextWidth(static_cast<StatusPart>(i), CHARS))
      << "part " << i << ": " << texts[i];
  }
  EXPECT_EQ(0, statusPartTextWidth(StatusPart::Message, CHARS));
}

TEST(StatusBarTextTests, ShortenPath_KeepsRootAndFileName_DropsFromTheRootEnd)
{
  const std::string path{"D:\\GIT\\FViewV5\\docs\\designs\\file.md"};
  EXPECT_EQ(path, shortenPath(path, 100, CHARS)) << "fits: whole";
  EXPECT_EQ(path, shortenPath(path, 0, CHARS)) << "nothing measured yet: whole";

  // "D:\…\docs\designs\file.md" is 25 characters (the ellipsis is 3 UTF-8 bytes).
  EXPECT_EQ("D:\\\xE2\x80\xA6\\docs\\designs\\file.md", shortenPath(path, 27, CHARS));
  EXPECT_EQ("D:\\\xE2\x80\xA6\\file.md", shortenPath(path, 13, CHARS));
  EXPECT_EQ("D:\\\xE2\x80\xA6\\file.md", shortenPath(path, 5, CHARS)) << "too narrow: clipped by the part";
}

TEST(StatusBarTextTests, ShortenPath_KeepsTheSeparatorAndAnEmptyRoot)
{
  EXPECT_EQ("/\xE2\x80\xA6/FViewV5/file.txt",
            shortenPath("/mnt/d/GIT/FViewV5/file.txt", 22, CHARS));
  EXPECT_EQ("C:\\file.txt", shortenPath("C:\\file.txt", 3, CHARS)) << "nothing in the middle";
}

// The path gives way; the size and the note always show whole.
TEST(StatusBarTextTests, OpenedMessage_ShortensOnlyThePath)
{
  const std::string path{"D:\\GIT\\FViewV5\\docs\\designs\\file.md"};
  EXPECT_EQ("Opened " + path + ", 42.1 KB", openedMessage(path, 43110, "", 0, CHARS));
  EXPECT_EQ("Opened D:\\\xE2\x80\xA6\\file.md, 42.1 KB", openedMessage(path, 43110, "", 33, CHARS));

  const std::string note{"unknown formatter \"bogus\", opened as text"};
  const std::string message{openedMessage(path, 43110, note, 40, CHARS)};
  EXPECT_NE(std::string::npos, message.find(", 42.1 KB \xE2\x80\x94 " + note)) << message;
}

// The name asked for and the formatter actually used.
TEST(StatusBarTextTests, UnknownFormatter_NamesWhatWasAskedAndWhatIsUsed)
{
  EXPECT_EQ("Unknown formatter \"bogus\", using \"text\"", unknownFormatterMessage("bogus", "text"));
}

TEST(StatusBarTextTests, Ready_IsTheIdleMessage)
{
  EXPECT_EQ("Ready", readyMessage());
}

// The background job's words, the same on both platforms.
TEST(StatusBarTextTests, Job_PartMenuAndPrompt)
{
  EXPECT_EQ("Printing...", jobStartedMessage(JobKind::Print));
  EXPECT_EQ("Exporting...", jobStartedMessage(JobKind::Export));
  EXPECT_EQ("Print: 42%", jobProgressText(JobKind::Print, 42, 100));
  EXPECT_EQ("Export: 100%", jobProgressText(JobKind::Export, 120, 100)) << "a grown file stops at 100%";
  EXPECT_EQ("Export: 0%", jobProgressText(JobKind::Export, 0, 0));
  EXPECT_EQ("Stop Print", stopMenuText(JobKind::Print));
  EXPECT_EQ("Stop", idleStopMenuText());
  EXPECT_EQ("Print of \"D:\\data\\a.txt\" is running. Stop it and exit?",
            jobRunningPrompt(JobKind::Print, "D:\\data\\a.txt"));

  StatusData data{openFile()};
  data.job = jobProgressText(JobKind::Print, 1, 2);
  EXPECT_EQ("Print: 50%", text(statusTexts(data), StatusPart::Job));
}

TEST(StatusBarTextTests, Job_Outcomes)
{
  const ReadErrorTally none{};
  EXPECT_EQ("Printed 1 page", printDoneMessage(true, 1, "", none));
  EXPECT_EQ("Printed 1,040 pages", printDoneMessage(true, 1040, "", none));
  EXPECT_EQ("Nothing to print", printDoneMessage(true, 0, "", none));
  EXPECT_EQ("Print cancelled", printDoneMessage(false, 12, "", none)) << "stopped: no error";
  EXPECT_EQ("Print failed: no printer", printDoneMessage(false, 0, "no printer", none));

  EXPECT_EQ("Exported 12,345 lines", exportDoneMessage(true, 12345, "", none));
  EXPECT_EQ("Export cancelled", exportDoneMessage(false, 10, "", none));

  ReadErrorTally errors{};
  errors.add({.start = 4096, .next = 8192});
  const std::string withErrors{exportDoneMessage(true, 2, "", errors)};
  EXPECT_EQ(0U, withErrors.find("Exported 2 lines \xE2\x80\x94 1 read error")) << withErrors;
}
