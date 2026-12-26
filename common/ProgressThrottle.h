#pragma once

#include <chrono>

namespace fview
{

/// @brief Rate-limits progress notifications to at most once per interval.
/// @details Used by background jobs (ExportJob, PrintJob) that otherwise each
/// reimplemented the same "steady_clock now, compare elapsed, reset" block.
class ProgressThrottle
{
public:
  explicit ProgressThrottle(int intervalMs,
                            std::chrono::steady_clock::time_point now
                              = std::chrono::steady_clock::now())
    : _intervalMs{intervalMs}
    , _last{now}
  {}

  /// @brief Returns true if at least intervalMs has elapsed since construction
  /// or the last call that returned true, and resets the internal clock in
  /// that case (so the next call measures from 'now').
  [[nodiscard]] bool shouldFire(std::chrono::steady_clock::time_point now)
  {
    const auto elapsedMs{std::chrono::duration_cast<std::chrono::milliseconds>(now - _last).count()};
    if (elapsedMs < _intervalMs)
    {
      return false;
    }
    _last = now;
    return true;
  }

private:
  int _intervalMs{0};
  std::chrono::steady_clock::time_point _last{};
};

}  // namespace fview
