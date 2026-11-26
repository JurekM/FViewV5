// guiwin32/CmdArgs.h: splitting a Windows command line into UTF-8 arguments. What the
// arguments mean is tested portably in CommandLineTests.cpp.

#include <gtest/gtest.h>
#include <string>

#include "CmdArgs.h"

TEST(CmdArgsTests, ProgramNameSkipped_QuotedPathKeptWhole)
{
  const auto args{fview::commandLineArguments(LR"("C:\Program Files\FView\fview.exe" "C:\data\a b.txt" -f hex)")};
  ASSERT_EQ(3U, args.size());
  EXPECT_EQ(R"(C:\data\a b.txt)", args[0]);
  EXPECT_EQ("-f", args[1]);
  EXPECT_EQ("hex", args[2]);
}

// The first argument follows the ordinary rules: lpCmdLine handed to CommandLineToArgvW
// parsed it by program-name rules, where \" does not escape.
TEST(CmdArgsTests, FirstArgument_ParsedByOrdinaryRules)
{
  const auto args{fview::commandLineArguments(LR"(fview.exe "say \"hi\".txt")")};
  ASSERT_EQ(1U, args.size());
  EXPECT_EQ(R"(say "hi".txt)", args[0]);
}

// Each argument is converted to UTF-8 whole, not narrowed character by character.
TEST(CmdArgsTests, NonAscii_ArrivesAsUtf8)
{
  const auto args{fview::commandLineArguments(L"fview.exe szko\u0142a-ta\u0144ca.txt")};
  ASSERT_EQ(1U, args.size());
  EXPECT_EQ("szko\xC5\x82" "a-ta\xC5\x84" "ca.txt", args[0]);
}

TEST(CmdArgsTests, NoArguments_IsEmpty)
{
  EXPECT_TRUE(fview::commandLineArguments(L"fview.exe").empty());
}
