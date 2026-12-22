#include <unity.h>
#include "stream_state.h"

void test_three_frame_failures_close_client()
{
    StreamState state;

    TEST_ASSERT_FALSE(state.onFrameFailure(3));
    TEST_ASSERT_FALSE(state.onFrameFailure(3));
    TEST_ASSERT_TRUE(state.onFrameFailure(3));
}

void test_success_resets_frame_failures()
{
    StreamState state;

    TEST_ASSERT_FALSE(state.onFrameFailure(3));
    state.onFrameSuccess();

    TEST_ASSERT_FALSE(state.onFrameFailure(3));
    TEST_ASSERT_FALSE(state.onFrameFailure(3));
}

void test_failure_counter_does_not_overflow()
{
    StreamState state;

    TEST_ASSERT_FALSE(state.onFrameFailure(2));
    TEST_ASSERT_TRUE(state.onFrameFailure(2));

    for (int i = 0; i < 300; ++i)
    {
        TEST_ASSERT_TRUE(state.onFrameFailure(2));
        TEST_ASSERT_EQUAL_UINT8(2, state.frameFailures());
    }
}
void test_idle_timeout_starts_on_first_check()
{
    StreamState state;

    TEST_ASSERT_FALSE(state.shouldStopIdleCamera(true, 1000, 60000));
    TEST_ASSERT_FALSE(state.shouldStopIdleCamera(true, 60999, 60000));
    TEST_ASSERT_TRUE(state.shouldStopIdleCamera(true, 61000, 60000));
}

void test_stopping_camera_resets_idle_tracking()
{
    StreamState state;

    TEST_ASSERT_FALSE(state.shouldStopIdleCamera(true, 1000, 60000));
    TEST_ASSERT_FALSE(state.shouldStopIdleCamera(false, 2000, 60000));
    TEST_ASSERT_FALSE(state.shouldStopIdleCamera(true, 70000, 60000));
}

void test_client_reconnect_resets_idle_tracking()
{
    StreamState state;

    TEST_ASSERT_FALSE(state.shouldStopIdleCamera(true, 1000, 60000));

    state.onClientConnected();

    TEST_ASSERT_FALSE(state.shouldStopIdleCamera(true, 70000, 60000));
}

void test_idle_timeout_handles_millis_rollover()
{
    StreamState state;

    const uint32_t start = UINT32_MAX - 30000;

    TEST_ASSERT_FALSE(state.shouldStopIdleCamera(true, start, 60000));
    TEST_ASSERT_FALSE(state.shouldStopIdleCamera(true, 20000, 60000));
    TEST_ASSERT_TRUE(state.shouldStopIdleCamera(true, 30000, 60000));
}

int main()
{
    UNITY_BEGIN();

    RUN_TEST(test_three_frame_failures_close_client);
    RUN_TEST(test_success_resets_frame_failures);
    RUN_TEST(test_failure_counter_does_not_overflow);
    RUN_TEST(test_idle_timeout_starts_on_first_check);
    RUN_TEST(test_stopping_camera_resets_idle_tracking);
    RUN_TEST(test_client_reconnect_resets_idle_tracking);
    RUN_TEST(test_idle_timeout_handles_millis_rollover);

    return UNITY_END();
}