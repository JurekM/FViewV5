// TextConvertTests.cpp
// Portable UTF-8 ↔ wide-string converters (common/TextConvert.h). These back
// ContentSearchController on all platforms; on Windows the results must agree
// with the Win32 codepage API that guiwin32/Helpers.cpp (w2m/m2w) uses, which the
// _WIN32-only tests at the bottom assert directly.

#include <gtest/gtest.h>
#include "TextConvert.h"

#ifdef _WIN32
#include <windows.h>
#endif

namespace
{

const std::string ASCII_UTF8{"Hello, FView!"};
const std::wstring ASCII_WIDE{L"Hello, FView!"};

// 你好 — BMP CJK, 3-byte UTF-8 sequences
const std::string CJK_UTF8{"\xE4\xBD\xA0\xE5\xA5\xBD"};
const std::wstring CJK_WIDE{L"你好"};

// 😀 U+1F600 — supplementary plane, 4-byte UTF-8, surrogate pair in UTF-16
const std::string EMOJI_UTF8{"\xF0\x9F\x98\x80"};
const std::wstring EMOJI_WIDE{L"\U0001F600"};

const std::string MIXED_UTF8{"log: \xE4\xBD\xA0\xE5\xA5\xBD \xF0\x9F\x98\x80 end"};
const std::wstring MIXED_WIDE{L"log: 你好 \U0001F600 end"};

}  // namespace

TEST(TextConvertTests, Utf8ToWide_Ascii)
{
  EXPECT_EQ(fview::utf8ToWide(ASCII_UTF8), ASCII_WIDE);
}

TEST(TextConvertTests, WideToUtf8_Ascii)
{
  EXPECT_EQ(fview::wideToUtf8(ASCII_WIDE), ASCII_UTF8);
}

TEST(TextConvertTests, Utf8ToWide_Cjk)
{
  EXPECT_EQ(fview::utf8ToWide(CJK_UTF8), CJK_WIDE);
}

TEST(TextConvertTests, WideToUtf8_Cjk)
{
  EXPECT_EQ(fview::wideToUtf8(CJK_WIDE), CJK_UTF8);
}

TEST(TextConvertTests, Utf8ToWide_SupplementaryPlane)
{
  EXPECT_EQ(fview::utf8ToWide(EMOJI_UTF8), EMOJI_WIDE);
}

TEST(TextConvertTests, WideToUtf8_SupplementaryPlane)
{
  EXPECT_EQ(fview::wideToUtf8(EMOJI_WIDE), EMOJI_UTF8);
}

TEST(TextConvertTests, Empty_BothDirections)
{
  EXPECT_EQ(fview::utf8ToWide(""), L"");
  EXPECT_EQ(fview::wideToUtf8(L""), "");
}

TEST(TextConvertTests, Mixed_RoundTrip)
{
  EXPECT_EQ(fview::utf8ToWide(MIXED_UTF8), MIXED_WIDE);
  EXPECT_EQ(fview::wideToUtf8(fview::utf8ToWide(MIXED_UTF8)), MIXED_UTF8);
}

TEST(TextConvertTests, InvalidUtf8_ReplacementCharacter)
{
  // A stray continuation byte and a truncated lead byte both become U+FFFD
  EXPECT_EQ(fview::utf8ToWide("a\x80z"), L"a�z");
  EXPECT_EQ(fview::utf8ToWide("a\xE4"), L"a�");
}

#ifdef _WIN32

namespace
{

// Direct Win32 conversions — the same API guiwin32/Helpers.cpp w2m/m2w uses.
std::wstring winUtf8ToWide(const std::string& utf8)
{
  if (utf8.empty())
  {
    return {};
  }
  const int count{MultiByteToWideChar(CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()), nullptr, 0)};
  std::wstring result(static_cast<size_t>(count), L'\0');
  MultiByteToWideChar(CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()), result.data(), count);
  return result;
}

std::string winWideToUtf8(const std::wstring& wide)
{
  if (wide.empty())
  {
    return {};
  }
  const int count{WideCharToMultiByte(CP_UTF8, 0, wide.data(), static_cast<int>(wide.size()),
                                      nullptr, 0, nullptr, nullptr)};
  std::string result(static_cast<size_t>(count), '\0');
  WideCharToMultiByte(CP_UTF8, 0, wide.data(), static_cast<int>(wide.size()),
                      result.data(), count, nullptr, nullptr);
  return result;
}

}  // namespace

TEST(TextConvertTests, MatchesWin32Api_Utf8ToWide)
{
  for (const auto& utf8 : {ASCII_UTF8, CJK_UTF8, EMOJI_UTF8, MIXED_UTF8})
  {
    EXPECT_EQ(fview::utf8ToWide(utf8), winUtf8ToWide(utf8)) << "input: " << utf8;
  }
}

TEST(TextConvertTests, MatchesWin32Api_WideToUtf8)
{
  for (const auto& wide : {ASCII_WIDE, CJK_WIDE, EMOJI_WIDE, MIXED_WIDE})
  {
    EXPECT_EQ(fview::wideToUtf8(wide), winWideToUtf8(wide));
  }
}

#endif  // _WIN32
