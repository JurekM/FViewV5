#include <gtest/gtest.h>
#include "ProgressThrottle.h"

using namespace fview;

using namespace std::chrono;

namespace
{
steady_clock::time_point baseTime()
{
  return steady_clock::time_point{milliseconds{1'000'000}};
}
}

TEST(ProgressThrottleTests, FirstCall_BeforeIntervalElapsed_DoesNotFire)
{
  ProgressThrottle throttle{500, baseTime()};
  EXPECT_FALSE(throttle.shouldFire(baseTime() + milliseconds{100}));
}

TEST(ProgressThrottleTests, FirstCall_AtExactInterval_Fires)
{
  ProgressThrottle throttle{500, baseTime()};
  EXPECT_TRUE(throttle.shouldFire(baseTime() + milliseconds{500}));
}

TEST(ProgressThrottleTests, FirstCall_AfterIntervalElapsed_Fires)
{
  ProgressThrottle throttle{500, baseTime()};
  EXPECT_TRUE(throttle.shouldFire(baseTime() + milliseconds{750}));
}

TEST(ProgressThrottleTests, AfterFiring_ClockResets_SoImmediateNextCallDoesNotFire)
{
  ProgressThrottle throttle{500, baseTime()};
  ASSERT_TRUE(throttle.shouldFire(baseTime() + milliseconds{500}));
  EXPECT_FALSE(throttle.shouldFire(baseTime() + milliseconds{600}));
}

TEST(ProgressThrottleTests, AfterFiring_FullIntervalPasses_FiresAgain)
{
  ProgressThrottle throttle{500, baseTime()};
  ASSERT_TRUE(throttle.shouldFire(baseTime() + milliseconds{500}));
  EXPECT_TRUE(throttle.shouldFire(baseTime() + milliseconds{1000}));
}

TEST(ProgressThrottleTests, DefaultConstructionTime_UsesCurrentTime)
{
  // No explicit 'now' passed to the constructor: should behave as if constructed
  // right now, so an immediate check with the real clock must not fire.
  ProgressThrottle throttle{500};
  EXPECT_FALSE(throttle.shouldFire(steady_clock::now()));
}
