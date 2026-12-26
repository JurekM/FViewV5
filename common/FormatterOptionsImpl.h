#pragma once

#include <map>
#include <set>
#include <string>
#include <string_view>
#include <utility>

namespace fview
{

/// @brief The formatter option key vocabulary, and the parsing of keys.
/// @details Keys have the form "name:type"; a leading '*' marks a key as runtime-injected
///          and never persisted. The constants, the splitter and the runtime-key filter all
///          reason about that shape, so they share a scope. Value parsing (fview::convert)
///          deliberately stays outside: it is a generic string-to-number utility that knows
///          nothing about options.
namespace optionNames
{
// Common options (host-provided, may be supported by formatters)
inline constexpr const char* WRAP{"wrap:bool"};
inline constexpr const char* WIDTH{"width:int"};

inline constexpr const char* AUTOWRAP{"*autowrap:bool"};   // Runtime-injected, not saved
inline constexpr const char* AUTOWIDTH{"*autowidth:int"};  // Runtime-injected, not saved

// PlainText-specific
inline constexpr const char* TAB_WIDTH{"tab-width:int"};
inline constexpr const char* ENCODING{"encoding:str"};

// HexDump-specific
inline constexpr const char* BYTES_PER_LINE{"bytes-per-line:int"};
inline constexpr const char* UPPERCASE{"uppercase:bool"};
inline constexpr const char* GROUP_BY{"group-by:int"};

// StringsFormatter-specific
inline constexpr const char* STRINGS_MIN_LENGTH{"min-length:int"};



/// @brief Remove runtime-injected options from the given options map
/// @param options Map of option names to values
inline void removeRuntimeOptions(std::map<std::string, std::string>& options)
{
    for (auto iter{options.begin()}; iter != options.end(); )
    {
      const std::string& key{iter->first};
      if (key.empty() || key[0] == '*')
      {
        // Skip runtime-injected options (starting with '*')
        iter = options.erase(iter);
      }
      else
      {
        ++iter;
      }
    }
}

/// @brief Split option name into name and type parts
/// @param optionName Full option name like "wrap:bool" or "*autowidth:int"
/// @return Pair of (name, type) like ("wrap", "bool") or ("*autowidth", "int")
[[nodiscard]] inline std::pair<std::string_view, std::string_view>
splitOptionName(std::string_view optionName)
{
  auto colonPos{optionName.find(':')};
  if (colonPos == std::string_view::npos)
  {
    return {optionName, ""};
  }
  return {optionName.substr(0, colonPos), optionName.substr(colonPos + 1)};
}

} // namespace optionNames

template<typename StringType, typename NumericType>
NumericType convert(const StringType& value, NumericType defaultValue)
{
  try
  {
    if constexpr (std::is_same_v<NumericType, unsigned long long>)
    {
      return std::stoull(value);
    }
    if constexpr (std::is_same_v<NumericType, unsigned long>)
    {
      return std::stoul(value);
    }
    if constexpr (std::is_same_v<NumericType, unsigned>)
    {
      return static_cast<unsigned>(std::stoul(value));
    }
    if constexpr (std::is_same_v<NumericType, long long>)
    {
      return std::stoll(value);
    }
    if constexpr (std::is_same_v<NumericType, long>)
    {
      return std::stol(value);
    }
    if constexpr (std::is_same_v<NumericType, int>)
    {
      return std::stoi(value);
    }
    if constexpr (std::is_same_v<NumericType, double>)
    {
      return std::stod(value);
    }
    if constexpr (std::is_same_v<NumericType, float>)
    {
      return std::stof(value);
    }
    if constexpr (std::is_same_v<NumericType, bool>)
    {
      if constexpr (std::is_same_v<StringType, std::wstring>)
      {
        const std::wstring trueValues{L"yYtT1"};
        const std::wstring falseValues{L"nNfF0"};
        return value.empty() ? defaultValue :
          (trueValues.find(value[0]) != std::wstring::npos) ? true :
          (falseValues.find(value[0]) != std::wstring::npos) ? false :
          defaultValue;
      }
      else
      {
        const std::string trueValues{"yYtT1"};
        const std::string falseValues{"nNfF0"};
        return value.empty() ? defaultValue :
          (trueValues.find(value[0]) != std::string::npos) ? true :
          (falseValues.find(value[0]) != std::string::npos) ? false :
          defaultValue;
      }
    }

    throw std::invalid_argument("Unsupported numeric type");
  }
  catch (...)
  {
    return defaultValue;
  }
}

template<typename NumericType>
NumericType convert(const std::string& value, NumericType defaultValue)
{
  return convert<std::string, NumericType>(value, defaultValue);
}

template<typename NumericType>
NumericType convert(const std::wstring& value, NumericType defaultValue)
{
  return convert<std::wstring, NumericType>(value, defaultValue);
}

} // namespace fview
