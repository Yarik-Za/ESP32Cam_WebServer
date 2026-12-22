#include <unity.h>
#include "stop_reason.h"

void test_manual_stop_is_always_remembered()
{
    TEST_ASSERT_TRUE(nextStopReason(
        StreamStopReason::Idle, StreamStopReason::Manual, false) == StreamStopReason::Manual);
}

void test_automatic_stop_records_reason_when_streaming()
{
    TEST_ASSERT_TRUE(nextStopReason(
        StreamStopReason::None, StreamStopReason::Idle, true) == StreamStopReason::Idle);
}

void test_automatic_stop_keeps_earlier_manual_stop()
{
    TEST_ASSERT_TRUE(nextStopReason(
        StreamStopReason::Manual, StreamStopReason::WifiLost, false) == StreamStopReason::Manual);
}

void test_reason_names()
{
    TEST_ASSERT_EQUAL_STRING("manual", stopReasonName(StreamStopReason::Manual));
    TEST_ASSERT_EQUAL_STRING("idle", stopReasonName(StreamStopReason::Idle));
    TEST_ASSERT_EQUAL_STRING("wifi", stopReasonName(StreamStopReason::WifiLost));
    TEST_ASSERT_EQUAL_STRING("none", stopReasonName(StreamStopReason::None));
}

int main()
{
    UNITY_BEGIN();
    RUN_TEST(test_manual_stop_is_always_remembered);
    RUN_TEST(test_automatic_stop_records_reason_when_streaming);
    RUN_TEST(test_automatic_stop_keeps_earlier_manual_stop);
    RUN_TEST(test_reason_names);
    return UNITY_END();
}
