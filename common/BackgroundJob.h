#pragma once

#include <atomic>
#include <functional>
#include <string>
#include <thread>

#include "WorkerNotifier.h"

namespace fview
{

/// @brief Shared thread-lifetime scaffolding for one-shot background jobs.
/// @details ExportJob and PrintJob each spin up a single worker thread, run to
/// completion or cancellation, and post one "done" notification — this base
/// factors out that shape. DataProviderT (persistent request/result queue) and
/// SearchWorker (cancel-and-relaunch per search) have genuinely different
/// lifetime semantics and do not use this.
class BackgroundJob
{
public:
  BackgroundJob() = default;
  virtual ~BackgroundJob() = default;

  BackgroundJob(const BackgroundJob&) = delete;
  BackgroundJob& operator=(const BackgroundJob&) = delete;

  [[nodiscard]] bool        isRunning() const { return _running; }
  [[nodiscard]] std::string getError()  const { return _error; }

protected:
  /// @brief Start the worker thread. isRunning() is true as soon as this returns.
  void startThread(std::function<void()> work)
  {
    _running = true;
    _thread = std::thread{std::move(work)};
  }

  /// @brief Request cooperative cancellation; the worker function must check
  /// _cancelRequested itself between units of work.
  void requestStop()
  {
    _cancelRequested = true;
  }

  /// @brief Join the worker thread if still joinable. Derived-class destructors
  /// call requestStop() then this, in that order, before their own members
  /// (which the worker thread may still be touching) are destroyed.
  void joinThread()
  {
    if (_thread.joinable())
    {
      _thread.join();
    }
  }

  /// @brief Mark the job finished and notify. Must be the last thing the
  /// worker function does before returning. A null notifier drops the event.
  void postDone(WorkerNotifier* notifier, NotifyEvent doneEvent, bool success)
  {
    _running = false;
    if (notifier != nullptr)
    {
      notifier->notify(doneEvent, success ? 1 : 0);
    }
  }

  std::atomic<bool> _cancelRequested{false};
  std::string       _error{};

private:
  std::atomic<bool> _running{false};
  std::thread       _thread{};
};

}  // namespace fview
