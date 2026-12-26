#pragma once

#include <cctype>
#include <cstdint>
#include <iomanip>
#include <locale>
#include <optional>
#include <string>
#include <string_view>
#include <sstream>
#include <concepts>
#include <ranges>
#include <tuple>
#include <utility>
#include <vector>

namespace fview
{

/// @brief RGB color components parsed from a "#RRGGBB" string
struct RgbColor
{
  unsigned char red{0};
  unsigned char green{0};
  unsigned char blue{0};
};

/// @brief Parse a "#RRGGBB" hex color string.
/// @return The components, or nullopt unless the string is exactly 7 characters,
/// starts with '#', and the remaining six are hex digits. Callers pick their own
/// fallback for invalid input (the display/print paths use red so a malformed
/// color in the settings file is visible rather than silently black).
/// @details Shared by DisplayStyle (D2D1_COLOR_F), PrintElements and DisplayTab
/// (COLORREF) — previously three hand-maintained copies of this parser.
inline std::optional<RgbColor> parseHexColor(std::string_view hexColor)
{
  // The caller must make sure lo and hi are in '0-9A-Fa-f'
  auto byte{[](char hi, char lo) -> unsigned char
    {
      // '5' = 0x35 = 0011 0101
      // '5' & 0x0F = 0x05 = 0000 0101 (binary 5, good)
      // 'A' & 0x0F = 'a' & 0x0F = 0x01 = 0000 0001 (binary 1, must add 9)
      auto hib{(static_cast<unsigned>(hi) & 0x0FU) + ('9' < hi ? 9U : 0U)};
      auto lob{(static_cast<unsigned>(lo) & 0x0FU) + ('9' < lo ? 9U : 0U)};
      return static_cast<unsigned char>(hib * 16 + lob);
    }};

  // If string is 7 chars, starts with '#' and only contains allowed characters...
  constexpr std::string_view ALLOWED{"0123456789ABCDEFabcdef"};
  if (hexColor.length() != 7 || hexColor[0] != '#' ||
      hexColor.find_first_not_of(ALLOWED, 1) != std::string_view::npos)
  {
    return std::nullopt;
  }

  return RgbColor{.red = byte(hexColor[1], hexColor[2]),
                  .green = byte(hexColor[3], hexColor[4]),
                  .blue = byte(hexColor[5], hexColor[6])};
}

/// @brief Concept for pair-like types (std::pair, std::tuple<T,U>, or any type with 2-element tuple interface)
template<typename T>
concept PairLike = requires {
  typename std::tuple_element<0, std::remove_cvref_t<T>>::type;
  typename std::tuple_element<1, std::remove_cvref_t<T>>::type;
  requires std::tuple_size<std::remove_cvref_t<T>>::value == 2;
};

/// @brief Concept for ranges whose elements are pair-like (can be destructured into [key, value])
template<typename T>
concept KeyValueRange = std::ranges::range<T>
  && PairLike<std::ranges::range_reference_t<T>>;

/// @brief Convert range of key-value pairs to string representation
/// @param map Range of pairs (std::map, std::vector<std::pair>, etc.)
/// @param kvSeparator Character between key and value (default '=')
/// @param itemSeparator Character between items (default ' ')
/// @return String like "key1=value1 key2=value2"
template<KeyValueRange MapT>
std::string asString(const MapT& map, char kvSeparator = '=', char itemSeparator = ' ')
{
  std::ostringstream oss;
  bool empty{true};
  for (const auto& [key, value] : map)
  {
    oss << key << kvSeparator << value << itemSeparator;
    empty = false;
  }

  if (!empty)
  {
    oss.str().pop_back(); // Remove trailing separator
  }

  return oss.str();
}

/// @brief Returns true if the Unicode code point is a letter or digit.
///        Uses an internal locale — does not depend on the process locale.
///        Code points above U+FFFF (supplementary plane) always return false.
inline bool isUnicodeAlnum(char32_t codePoint)
{
  if (0xFFFFU < codePoint)
  {
    return false;
  }
  static const std::locale LOCALE{[]() -> std::locale
                               {
                                 for (const char *name : {"C.UTF-8", ".UTF-8", ""})
                                 {
                                   try
                                   {
                                     return std::locale(name);
                                   }
                                   catch (...)
                                   {
                                     continue;
                                   }
                                 }
                                 return std::locale::classic();
                               }()};
  return std::isalnum(static_cast<wchar_t>(codePoint), LOCALE);
}

/// @brief charInfo for wordAt — ASCII narrow strings.
///        Every byte is one code unit; classification is locale-independent.
inline std::pair<bool, size_t> asciiWordChar(std::string_view text, size_t pos)
{
  const unsigned char byte{static_cast<unsigned char>(text[pos])};
  return {::isalnum(byte) != 0 || byte == '_', 1U};
}

/// @brief charInfo for wordAt — UTF-8 narrow strings.
///        Decodes 1–4 byte sequences and classifies the resulting code point.
inline std::pair<bool, size_t> utf8WordChar(std::string_view text, size_t pos)
{
  auto leadByte{static_cast<unsigned int>(static_cast<unsigned char>(text[pos]))};
  const size_t width{leadByte < 0x80U   ? 1U
                     : leadByte < 0xE0U ? 2U
                     : leadByte < 0xF0U ? 3U
                                        : 4U};
  auto contByte{[text, pos](size_t offset) -> unsigned int {
    return static_cast<unsigned int>(static_cast<unsigned char>(text[pos + offset]));
  }};
  char32_t codePoint{};
  switch (width)
  {
    case 1:
      codePoint = leadByte;
      break;
    case 2:
      codePoint = (char32_t(leadByte & 0x1FU) << 6U)
               | char32_t(contByte(1) & 0x3FU);
      break;
    case 3:
      codePoint = (char32_t(leadByte & 0x0FU) << 12U)
               | (char32_t(contByte(1) & 0x3FU) << 6U)
               | char32_t(contByte(2) & 0x3FU);
      break;
    default:
      codePoint = (char32_t(leadByte & 0x07U) << 18U)
               | (char32_t(contByte(1) & 0x3FU) << 12U)
               | (char32_t(contByte(2) & 0x3FU) << 6U)
               | char32_t(contByte(3) & 0x3FU);
      break;
  }
  return {isUnicodeAlnum(codePoint) || codePoint == U'_', width};
}

/// @brief charInfo for wordAt — UTF-16 wide strings.
///        High surrogates have width 2 and are treated as non-word chars.
inline std::pair<bool, size_t> utf16WordChar(std::wstring_view text, size_t pos)
{
  const wchar_t unit{text[pos]};
  const bool isHigh{0xD800 <= unit && unit <= 0xDBFF};
  return {!isHigh && (isUnicodeAlnum(static_cast<char32_t>(unit)) || unit == L'_'), isHigh ? 2U : 1U};
}

/// @brief Return the [start, end) code-unit range of the word containing the displayed
///        character at charIndex, or a single code-point span for a delimiter.
/// @param text       Line text (any char type — caller owns encoding semantics).
/// @param charIndex  0-based ordinal of the displayed character (code-point count from
///                   string start), not a raw code-unit offset.
/// @param charInfo   Called with (text, pos) where pos is the lead code unit of each
///                   code point. Returns {isWordChar, codeUnitWidth} (width >= 1).
///                   Never called on continuation bytes or low surrogates.
/// @return {wordStart, wordEnd} — code-unit offsets suitable for substr(); or
///         {pos, pos+width} if charIndex is on a delimiter; or
///         {charIndex, charIndex} if charIndex is out of range.
template<typename CharT, typename CharInfo>
std::pair<size_t, size_t> wordAt(std::basic_string_view<CharT> text,
                                  size_t charIndex,
                                  CharInfo charInfo)
{
  size_t wordStart{0};
  bool inWord{false};
  size_t pos{0};
  size_t displayed{0};

  while (pos < text.length())
  {
    auto [isWord, width]{charInfo(text, pos)};

    if (isWord && !inWord)
    {
      wordStart = pos;
      inWord = true;
    }
    else if (!isWord)
    {
      inWord = false;
    }

    if (displayed == charIndex)
    {
      if (!inWord)
      {
        return {pos, pos + width};
      }

      pos += width;
      while (pos < text.length())
      {
        auto [isWord2, width2]{charInfo(text, pos)};
        if (!isWord2)
        {
          break;
        }
        pos += width2;
      }
      return {wordStart, pos};
    }

    pos += width;
    ++displayed;
  }

  return {charIndex, charIndex};
}

/// @brief Determine the length of the UTF-8 sequence starting at position pos.
/// @param data  The data buffer
/// @param pos   Position of the lead byte
/// @return      Sequence length (1–4), or 1 for continuation bytes, ASCII, or
///              invalid lead bytes. Returns 0 if pos is at or beyond end of data.
///              Truncated sequences (lead byte present but not enough bytes remain)
///              return the largest valid length that fits, falling back to 1.
///              Only RFC 3629 valid lead bytes are recognised (0xC2–0xDF,
///              0xE0–0xEF, 0xF0–0xF4); 0xC0–0xC1 and 0xF5–0xF7 return 1.
inline size_t utf8Length(const std::vector<uint8_t>& data, size_t pos)
{
  const size_t haveSize{pos < data.size() ? data.size() - pos : 0};
  const uint8_t byte{0 < haveSize ? data[pos] : uint8_t{0}};
  return 4 <= haveSize && 0xF0U <= byte && byte <= 0xF4U ? 4 :
         3 <= haveSize && 0xE0U <= byte && byte <= 0xEFU ? 3 :
         2 <= haveSize && 0xC2U <= byte && byte <= 0xDFU ? 2 :
         1 <= haveSize ? 1 :
         0;
}

/// @brief Returns true if b is a UTF-8 continuation byte (0x80–0xBF).
inline bool isUtf8Continuation(uint8_t byte)
{
  return (byte & 0xC0U) == 0x80U;
}

/// @brief Count UTF-16 code units for the first byteCount bytes of a UTF-8 string.
/// @details 4-byte sequences map to surrogate pairs (2 code units); all others map
///          to 1. Clamps to utf8.size() rather than reading past it, so byteCount
///          may safely exceed the string's actual length (e.g. a match offset
///          captured before the text was reflowed to a different length).
inline size_t utf8ToWcharCount(std::string_view utf8, size_t byteCount)
{
  size_t wchars{0};
  size_t index{0};
  while (index < byteCount && index < utf8.size())
  {
    const unsigned char lead{static_cast<unsigned char>(utf8[index])};
    size_t seqLen;
    if      ((lead & 0x80U) == 0x00U) { seqLen = 1; wchars += 1; }
    else if ((lead & 0xE0U) == 0xC0U) { seqLen = 2; wchars += 1; }
    else if ((lead & 0xF0U) == 0xE0U) { seqLen = 3; wchars += 1; }
    else                          { seqLen = 4; wchars += 2; }
    index += seqLen;
  }
  return wchars;
}

/// @brief Map a single byte to its display character.
///        Printable ASCII (0x20–0x7E) is returned as-is; everything else,
///        including control characters such as tab (0x09), maps to '.'.
inline char toDisplayChar(uint8_t byte)
{
  return (0x20U <= byte && byte <= 0x7EU) ? static_cast<char>(byte) : '.';
}

/// @brief A count with commas between thousands, "101,100": the same on every platform and
///        in every locale, which std::format's {:L} is not.
inline std::string formatCount(uint64_t count)
{
  std::string digits{std::to_string(count)};
  for (size_t i{digits.size()}; 3 < i; i -= 3)
  {
    digits.insert(i - 3, 1, ',');
  }
  return digits;
}

/// @brief A byte count for the status bar: whole bytes below 1 KB, otherwise KB / MB / GB
///        (binary multiples) to one decimal, e.g. "1.3 GB". Both GUIs show sizes and
///        offsets through this, so they read the same.
inline std::string formatBytes(uint64_t bytes)
{
  constexpr uint64_t KB{1024};
  constexpr uint64_t MB{KB * 1024};
  constexpr uint64_t GB{MB * 1024};

  std::ostringstream oss;
  oss.imbue(std::locale::classic());
  oss << std::fixed << std::setprecision(1);

  if (bytes < KB)
  {
    oss << bytes << " B";
  }
  else if (bytes < MB)
  {
    oss << (static_cast<double>(bytes) / KB) << " KB";
  }
  else if (bytes < GB)
  {
    oss << (static_cast<double>(bytes) / MB) << " MB";
  }
  else
  {
    oss << (static_cast<double>(bytes) / GB) << " GB";
  }

  return oss.str();
}

} // namespace fview
