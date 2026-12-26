#include <gtest/gtest.h>
#include <BackgroundJob.h>
#include <thread>

using fview::BackgroundJob;
using fview::NotifyEvent;

namespace
{
// Test-only subclass: re-exposes the protected scaffolding as public so tests
// can drive it directly, and adds a peek at _cancelRequested. ExportJob/PrintJob
// keep these protected in production so callers can't reach into job internals.
class TestJob : public BackgroundJob
{
public:
  using BackgroundJob::joinThread;
  using BackgroundJob::postDone;
  using BackgroundJob::requestStop;
  using BackgroundJob::startThread;

  [[nodiscard]] bool cancelRequested() const
  {
    return _cancelRequested;
  }
  void setError(const std::string& error) { _error = error; }
};
}

TEST(BackgroundJobTests, IsRunning_BeforeStart_ReturnsFalse)
{
  const TestJob job;
  EXPECT_FALSE(job.isRunning());
}

TEST(BackgroundJobTests, IsRunning_TrueAfterStart_FalseAfterJoinFollowingPostDone)
{
  TestJob job;
  job.startThread([&job] { job.postDone(nullptr, NotifyEvent::ExportDone, true); });
  EXPECT_TRUE(job.isRunning());
  job.joinThread();
  EXPECT_FALSE(job.isRunning());
}

TEST(BackgroundJobTests, RequestStop_SetsCancelFlagObservedByWorker)
{
  TestJob job;
  bool observedCancel{false};
  job.startThread([&job, &observedCancel]
  {
    while (!job.cancelRequested())
    {
      std::this_thread::yield();
    }
    observedCancel = true;
    job.postDone(nullptr, NotifyEvent::ExportDone, false);
  });
  job.requestStop();
  job.joinThread();
  EXPECT_TRUE(observedCancel);
}

TEST(BackgroundJobTests, PostDone_NullNotifier_DoesNotCrashAndMarksNotRunning)
{
  TestJob job;
  job.startThread([&job] { job.postDone(nullptr, NotifyEvent::PrintDone, true); });
  job.joinThread();
  EXPECT_FALSE(job.isRunning());
}

TEST(BackgroundJobTests, GetError_DefaultsEmpty_ReturnsWhatWasSet)
{
  TestJob job;
  EXPECT_EQ(job.getError(), "");
  job.setError("boom");
  EXPECT_EQ(job.getError(), "boom");
}
