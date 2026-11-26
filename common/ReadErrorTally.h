#pragma once

#include <cstddef>
#include <cstdint>
#include <string>

#include "FormattedData.h"
#include "Utilities.h"

namespace fview
{

/// @brief What a walk through the file learned about its read errors: how many reads
/// failed, which one is earliest in the file, and how many bytes they stand for.
/// @details Every off-screen walk (print, export, Find, Mark All) tries each chunk once
/// and carries on past a failure, so the only place a failure is reported is here, and each GUI formats it as
/// "N read errors, first at ...". `first` is the lowest range in the file, not the first one
/// met: a backward Find meets the nearest failure first, and "first at" should mean the
/// same thing whichever way the search went.
struct ReadErrorTally
{
  size_t    count{0};
  ByteRange first{};   ///< Lowest failed range; meaningless while count is 0.
  uint64_t  bytes{0};  ///< Total bytes the failed ranges stand for.

  void add(ByteRange range)
  {
    if (count == 0 || range.start < first.start)
    {
      first = range;
    }
    ++count;
    bytes += range.valid() ? range.next - range.start : 0;
  }

  [[nodiscard]] bool any() const
  {
    return 0 < count;
  }
};

/// @brief How every status line says it: "9 read errors, first at 7.7 KB-11.7 KB", or
/// "1 read error at 7.7 KB-11.7 KB" (with an en dash), sizes as the status bar shows them
/// (formatBytes()). Empty when there were none. The exact offsets are in the log.
[[nodiscard]] inline std::string summarizeReadErrors(const ReadErrorTally& errors)
{
  if (!errors.any())
  {
    return {};
  }
  // UTF-8 bytes: the build sets no source character set (see Formatter::readErrorText()).
  constexpr const char* EN_DASH{"\xE2\x80\x93"};
  const std::string range{formatBytes(errors.first.start) + EN_DASH + formatBytes(errors.first.next)};
  if (errors.count == 1)
  {
    return "1 read error at " + range;
  }
  return std::to_string(errors.count) + " read errors, first at " + range;
}

}  // namespace fview
