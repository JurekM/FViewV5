#pragma once

#include <string>
#include <type_traits>

#include <nlohmann/json.hpp>

namespace fview::detail
{

/// @brief Overlay one field from @p jsn onto @p target, if present and of a usable type.
/// @details The settings loader's rule is "a value this build cannot use is ignored, never
///          fatal". nlohmann's `value()` and `get<T>()` throw on a type mismatch instead, and
///          SettingsManager::load() turns any exception into "use the defaults" -- so one
///          wrong-typed leaf ("size": "big") would discard the whole file.
///
///          Scalars are type-checked up front (a JSON number where a bool belongs is
///          rejected, not converted). Anything else -- a nested struct, a container -- is
///          decoded into a copy seeded from @p target and assigned only if decoding
///          succeeds, so a malformed block falls back alone and cannot half-apply.
///          A missing key, or a @p jsn that is not an object, leaves @p target untouched.
template <typename T>
void readIfValid(const nlohmann::json& jsn, const char* key, T& target)
{
  if (!jsn.is_object())
  {
    return;
  }
  const auto iter{jsn.find(key)};
  if (iter == jsn.end())
  {
    return;
  }

  if constexpr (std::is_same_v<T, bool>)
  {
    if (iter->is_boolean())
    {
      target = iter->template get<bool>();
    }
  }
  else if constexpr (std::is_arithmetic_v<T>)
  {
    if (iter->is_number())
    {
      target = iter->template get<T>();
    }
  }
  else if constexpr (std::is_same_v<T, std::string>)
  {
    if (iter->is_string())
    {
      target = iter->template get<std::string>();
    }
  }
  else
  {
    T candidate{target};
    try
    {
      iter->get_to(candidate);
      target = std::move(candidate);
    }
    catch (const nlohmann::json::exception&)  // NOLINT(bugprone-empty-catch): see below
    {
      // Malformed block: keep what target had. Deliberately silent -- the loader's
      // contract is "ignored, never rejected".
    }
  }
}

}  // namespace fview::detail
