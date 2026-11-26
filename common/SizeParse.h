#pragma once
// SizeParse.h -- a size or offset as people write it, for every place that takes one: both
// programs' command lines and both Go To dialogs.

#include <cstdint>
#include <optional>
#include <string_view>

namespace fview
{

struct ParsedSize
{
  uint64_t bytes{0};
  bool fromEnd{false};  ///< written with a leading '-': counted back from the end
};

/// @brief Parse "9G", "1.5MB", "500kb", "12.5 GB", "4096", "0x1F40", or with a leading '-'
///        when @p allowFromEnd: "-4K" (4 KB before the end).
/// @details A number, optionally with a fraction (rounded down to a whole byte), then
///          optionally a unit in any case -- K, KB, M, MB, G, GB, T, TB or B (binary
///          multiples: K is 1024). "Gb" means gigabytes: reading it as bits would surprise
///          more people than it helps. Space around the number and before the unit is
///          allowed, as the status bar writes "12.5 GB". Hex is "0x" and digits, without a
///          fraction or a unit ("0x10MB" is ambiguous and refused).
/// @returns nullopt for anything else, a '-' when not allowed, or a value past 2^64.
[[nodiscard]] std::optional<ParsedSize> parseSize(std::string_view text, bool allowFromEnd = false);

/// @brief The offset @p size names in a file of @p fileSize bytes: from the start as written,
///        or for a from-end size that many bytes before the end, 0 when it is larger.
[[nodiscard]] uint64_t resolveOffset(const ParsedSize& size, uint64_t fileSize);

}  // namespace fview
