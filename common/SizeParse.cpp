#include "SizeParse.h"

#include <cctype>
#include <charconv>
#include <limits>
#include <string>

namespace fview
{

namespace
{
std::string_view trim(std::string_view text)
{
  while (!text.empty() && std::isspace(static_cast<unsigned char>(text.front())) != 0)
  {
    text.remove_prefix(1);
  }
  while (!text.empty() && std::isspace(static_cast<unsigned char>(text.back())) != 0)
  {
    text.remove_suffix(1);
  }
  return text;
}

/// The multiplier a unit stands for, or 0 for no unit we know.
uint64_t unitMultiplier(std::string_view unit)
{
  std::string lower{};
  for (const char ch : unit)
  {
    lower.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(ch))));
  }
  if (lower.empty() || lower == "b")    { return 1; }
  if (lower == "k" || lower == "kb")    { return 1ULL << 10U; }
  if (lower == "m" || lower == "mb")    { return 1ULL << 20U; }
  if (lower == "g" || lower == "gb")    { return 1ULL << 30U; }
  if (lower == "t" || lower == "tb")    { return 1ULL << 40U; }
  return 0;
}
}  // namespace

std::optional<ParsedSize> parseSize(std::string_view text, bool allowFromEnd)
{
  ParsedSize result{};
  text = trim(text);
  if (!text.empty() && text.front() == '-')
  {
    if (!allowFromEnd)
    {
      return std::nullopt;
    }
    result.fromEnd = true;
    text.remove_prefix(1);
  }

  // Hex: "0x" and digits, nothing else.
  if (2 < text.size() && text[0] == '0' && (text[1] == 'x' || text[1] == 'X'))
  {
    const std::string_view digits{text.substr(2)};
    const auto [end, error]{std::from_chars(digits.data(), digits.data() + digits.size(), result.bytes, 16)};
    if (error != std::errc{} || end != digits.data() + digits.size())
    {
      return std::nullopt;
    }
    return result;
  }

  // Decimal: whole part, an optional fraction, an optional unit.
  uint64_t whole{0};
  const auto [wholeEnd, wholeError]{std::from_chars(text.data(), text.data() + text.size(), whole)};
  if (wholeError != std::errc{} || wholeEnd == text.data())
  {
    return std::nullopt;
  }
  text.remove_prefix(static_cast<size_t>(wholeEnd - text.data()));

  double fraction{0.0};
  if (!text.empty() && text.front() == '.')
  {
    text.remove_prefix(1);
    double scale{0.1};
    size_t digits{0};
    while (!text.empty() && std::isdigit(static_cast<unsigned char>(text.front())) != 0)
    {
      fraction += (text.front() - '0') * scale;
      scale /= 10;
      text.remove_prefix(1);
      ++digits;
    }
    if (digits == 0)
    {
      return std::nullopt;  // "9." is not a number
    }
  }

  const uint64_t multiplier{unitMultiplier(trim(text))};
  if (multiplier == 0 || (whole != 0 && std::numeric_limits<uint64_t>::max() / multiplier < whole))
  {
    return std::nullopt;
  }
  // The fraction is below one unit, so it adds less than the multiplier: no overflow past
  // what the whole part already allowed, short of the very top, which is checked.
  const auto fractionBytes{static_cast<uint64_t>(fraction * static_cast<double>(multiplier))};
  if (std::numeric_limits<uint64_t>::max() - whole * multiplier < fractionBytes)
  {
    return std::nullopt;
  }
  result.bytes = whole * multiplier + fractionBytes;
  return result;
}

uint64_t resolveOffset(const ParsedSize& size, uint64_t fileSize)
{
  if (!size.fromEnd)
  {
    return size.bytes;
  }
  return size.bytes < fileSize ? fileSize - size.bytes : 0;
}

}  // namespace fview
