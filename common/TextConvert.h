// TextConvert.h
// Portable UTF-8 ↔ wide-string conversion, correct for both 2-byte wchar_t
// (Windows: UTF-16 with surrogate pairs) and 4-byte wchar_t (Linux: UTF-32).
// Invalid input sequences convert to U+FFFD, matching what the Win32
// MultiByteToWideChar(CP_UTF8, 0, ...) path produces — so on Windows these
// functions agree with guiwin32/Helpers.cpp w2m/m2w (asserted in TextConvertTests).

#pragma once

#include <cstdint>
#include <string>
#include <string_view>

namespace fview
{

namespace detail
{

inline constexpr uint32_t REPLACEMENT_CHARACTER{0xFFFD};

// Decode one UTF-8 code point starting at utf8[index]; advances index past the
// consumed bytes (always at least one, so malformed input cannot stall).
inline uint32_t decodeUtf8(std::string_view utf8, size_t& index)
{
  const auto byteAt{[&utf8](size_t index) { return static_cast<unsigned char>(utf8[index]); }};
  const unsigned char lead{byteAt(index)};

  size_t continuationCount{0};
  uint32_t codepoint{0};
  if (lead < 0x80)
  {
    ++index;
    return lead;
  }
  else if ((lead & 0xE0U) == 0xC0U)
  {
    continuationCount = 1;
    codepoint = lead & 0x1FU;
  }
  else if ((lead & 0xF0U) == 0xE0U)
  {
    continuationCount = 2;
    codepoint = lead & 0x0FU;
  }
  else if ((lead & 0xF8U) == 0xF0U)
  {
    continuationCount = 3;
    codepoint = lead & 0x07U;
  }
  else
  {
    ++index;  // stray continuation byte or invalid lead
    return REPLACEMENT_CHARACTER;
  }

  if (utf8.size() - index <= continuationCount)
  {
    ++index;  // truncated sequence
    return REPLACEMENT_CHARACTER;
  }

  for (size_t i{1}; i <= continuationCount; ++i)
  {
    const unsigned char continuation{byteAt(index + i)};
    if ((continuation & 0xC0U) != 0x80U)
    {
      ++index;  // broken sequence: consume the lead byte only
      return REPLACEMENT_CHARACTER;
    }
    codepoint = (codepoint << 6U) | (continuation & 0x3FU);
  }
  index += continuationCount + 1;

  const bool overlong{(continuationCount == 1 && codepoint < 0x80) ||
                      (continuationCount == 2 && codepoint < 0x800) ||
                      (continuationCount == 3 && codepoint < 0x10000)};
  const bool surrogate{0xD800 <= codepoint && codepoint <= 0xDFFF};
  if (overlong || surrogate || 0x10FFFF < codepoint)
  {
    return REPLACEMENT_CHARACTER;
  }
  return codepoint;
}

inline void appendUtf8(std::string& out, uint32_t codepoint)
{
  if (codepoint < 0x80)
  {
    out.push_back(static_cast<char>(codepoint));
  }
  else if (codepoint < 0x800)
  {
    out.push_back(static_cast<char>(0xC0U | (codepoint >> 6U)));
    out.push_back(static_cast<char>(0x80U | (codepoint & 0x3FU)));
  }
  else if (codepoint < 0x10000)
  {
    out.push_back(static_cast<char>(0xE0U | (codepoint >> 12U)));
    out.push_back(static_cast<char>(0x80U | ((codepoint >> 6U) & 0x3FU)));
    out.push_back(static_cast<char>(0x80U | (codepoint & 0x3FU)));
  }
  else
  {
    out.push_back(static_cast<char>(0xF0U | (codepoint >> 18U)));
    out.push_back(static_cast<char>(0x80U | ((codepoint >> 12U) & 0x3FU)));
    out.push_back(static_cast<char>(0x80U | ((codepoint >> 6U) & 0x3FU)));
    out.push_back(static_cast<char>(0x80U | (codepoint & 0x3FU)));
  }
}

}  // namespace detail

[[nodiscard]] inline std::wstring utf8ToWide(std::string_view utf8)
{
  std::wstring result;
  result.reserve(utf8.size());

  size_t index{0};
  while (index < utf8.size())
  {
    const uint32_t codepoint{detail::decodeUtf8(utf8, index)};
    if constexpr (sizeof(wchar_t) == 2)
    {
      if (codepoint < 0x10000)
      {
        result.push_back(static_cast<wchar_t>(codepoint));
      }
      else
      {
        const uint32_t offset{codepoint - 0x10000};
        result.push_back(static_cast<wchar_t>(0xD800U | (offset >> 10U)));
        result.push_back(static_cast<wchar_t>(0xDC00U | (offset & 0x3FFU)));
      }
    }
    else
    {
      result.push_back(static_cast<wchar_t>(codepoint));
    }
  }
  return result;
}

[[nodiscard]] inline std::string wideToUtf8(std::wstring_view wide)
{
  std::string result;
  result.reserve(wide.size() * 3);

  size_t index{0};
  while (index < wide.size())
  {
    uint32_t codepoint{static_cast<uint32_t>(wide[index])};
    ++index;

    if constexpr (sizeof(wchar_t) == 2)
    {
      const bool isHighSurrogate{0xD800 <= codepoint && codepoint <= 0xDBFF};
      if (isHighSurrogate && index < wide.size())
      {
        const uint32_t next{static_cast<uint32_t>(wide[index])};
        if (0xDC00 <= next && next <= 0xDFFF)
        {
          codepoint = 0x10000U + ((codepoint - 0xD800U) << 10U) + (next - 0xDC00U);
          ++index;
        }
        else
        {
          codepoint = detail::REPLACEMENT_CHARACTER;  // unpaired high surrogate
        }
      }
      else if (0xD800 <= codepoint && codepoint <= 0xDFFF)
      {
        codepoint = detail::REPLACEMENT_CHARACTER;  // lone surrogate
      }
    }
    else if ((0xD800 <= codepoint && codepoint <= 0xDFFF) || 0x10FFFF < codepoint)
    {
      codepoint = detail::REPLACEMENT_CHARACTER;
    }

    detail::appendUtf8(result, codepoint);
  }
  return result;
}

}  // namespace fview
