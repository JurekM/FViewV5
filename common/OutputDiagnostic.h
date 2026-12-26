#pragma once

#include <optional>
#include <string_view>

#include "FormattedData.h"
#include <spdlog/spdlog.h>

namespace fview
{

/// @brief Byte-continuity checker and rate-limited diagnostic logger for output jobs.
/// @details
/// Verifies that consecutive lines form a contiguous byte range with no gaps or overlaps.
/// Incomplete lines are dropped (not written/rendered) and the expected next offset is
/// adjusted so that the complete replacement line from the next block passes the check.
///
/// Usage pattern (same in CLI, ExportJob, PrintJob):
/// @code
///   OutputDiagnostic diag;
///   for (const auto& block : manager.getNext()) {
///     for (size_t i = 0; i < block->lines.size(); ++i) {
///       auto line = block->getLine(i);
///       if (!diag.checkLine(line.information, "export"))
///         continue;   // incomplete line — dropped
///       // write / render line here
///     }
///   }
///   diag.summarize("export");
/// @endcode
class OutputDiagnostic
{
public:
  static constexpr int MAX_LOGGED{3};

  /// @brief Check a line before writing/rendering it.
  /// @param info  Line metadata from FormattedLine::information.
  /// @param jobName  Used in log messages (e.g. "cli", "export", "print").
  /// @return false if the line is incomplete and should be dropped; true otherwise.
  bool checkLine(const LineInformation& info, std::string_view jobName)
  {
    if (_expectedNextOffset.has_value() &&
        info.fileOffset != *_expectedNextOffset)
    {
      ++_discrepancyCount;
      if (_discrepancyCount <= MAX_LOGGED)
      {
        SPDLOG_ERROR("[{}] offset gap: expected {} got {}",
                     jobName, *_expectedNextOffset, info.fileOffset);
      }
    }

    if (info.isIncomplete)
    {
      // Drop line; Manager will restart at this offset so the next block's
      // first line is the complete replacement starting at the same offset.
      _expectedNextOffset = info.fileOffset;
      return false;
    }

    _expectedNextOffset = info.fileOffset + info.fileBytes;
    return true;
  }

  /// @brief Emit a summary warning if any discrepancies were detected.
  /// @param jobName  Used in log messages.
  void summarize(std::string_view jobName) const
  {
    if (MAX_LOGGED < _discrepancyCount)
    {
      SPDLOG_WARN("[{}] {} total offset discrepancies (only first {} logged)",
                  jobName, _discrepancyCount, MAX_LOGGED);
    }
    else if (0 < _discrepancyCount)
    {
      SPDLOG_WARN("[{}] {} offset discrepanc{} detected",
                  jobName, _discrepancyCount,
                  _discrepancyCount == 1 ? "y" : "ies");
    }
  }

  [[nodiscard]] int discrepancyCount() const
  {
    return _discrepancyCount;
  }

private:
  std::optional<uint64_t> _expectedNextOffset{};
  int                     _discrepancyCount{0};
};

} // namespace fview
