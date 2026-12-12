#include <unity.h>
#include "link_health.h"

void setUp() {}
void tearDown() {}

void test_isolated_failures_do_not_trigger_recovery() {
    LinkHealth h;
    for (uint32_t i = 0; i < LinkHealth::FAILS_TO_RECOVER - 1; i++) TEST_ASSERT_FALSE(h.fail(i * 100));
    h.ok();
    TEST_ASSERT_FALSE(h.fail(1000));
    TEST_ASSERT_FALSE(h.degraded());
}

void test_consecutive_failures_trigger_recovery() {
    LinkHealth h;
    for (uint32_t i = 0; i < LinkHealth::FAILS_TO_RECOVER - 1; i++) TEST_ASSERT_FALSE(h.fail(0));
    TEST_ASSERT_TRUE(h.fail(0));
    TEST_ASSERT_TRUE(h.degraded());
}

void test_while_degraded_waits_backoff_before_next_attempt() {
    LinkHealth h;
    for (uint32_t i = 0; i < LinkHealth::FAILS_TO_RECOVER; i++) h.fail(0);
    TEST_ASSERT_FALSE(h.should_try(LinkHealth::BACKOFF_MIN_MS - 1));
    TEST_ASSERT_TRUE(h.should_try(LinkHealth::BACKOFF_MIN_MS));
}

void test_backoff_doubles_up_to_max() {
    LinkHealth h;
    for (uint32_t i = 0; i < LinkHealth::FAILS_TO_RECOVER; i++) h.fail(0);
    uint32_t t = 0, expected = LinkHealth::BACKOFF_MIN_MS;
    for (int i = 0; i < 12; i++) {
        t += expected;
        TEST_ASSERT_FALSE(h.should_try(t - 1));
        TEST_ASSERT_TRUE(h.should_try(t));
        h.fail(t);   // tentativa de recuperação falhou
        expected = expected * 2 > LinkHealth::BACKOFF_MAX_MS ? LinkHealth::BACKOFF_MAX_MS : expected * 2;
    }
}

void test_success_clears_degraded_and_backoff() {
    LinkHealth h;
    for (uint32_t i = 0; i < LinkHealth::FAILS_TO_RECOVER; i++) h.fail(0);
    h.fail(LinkHealth::BACKOFF_MIN_MS);
    h.ok();
    TEST_ASSERT_FALSE(h.degraded());
    TEST_ASSERT_TRUE(h.should_try(LinkHealth::BACKOFF_MIN_MS));
    for (uint32_t i = 0; i < LinkHealth::FAILS_TO_RECOVER - 1; i++) TEST_ASSERT_FALSE(h.fail(5000));
}

void test_healthy_link_always_tries() {
    LinkHealth h;
    TEST_ASSERT_TRUE(h.should_try(0));
    TEST_ASSERT_TRUE(h.should_try(123456));
}

void test_backoff_survives_clock_wrap() {
    LinkHealth h;
    uint32_t near_wrap = 0xFFFFFFFFu - 100;
    for (uint32_t i = 0; i < LinkHealth::FAILS_TO_RECOVER; i++) h.fail(near_wrap);
    TEST_ASSERT_FALSE(h.should_try(near_wrap + 50));
    TEST_ASSERT_TRUE(h.should_try(near_wrap + LinkHealth::BACKOFF_MIN_MS));
}

void test_counts_recoveries() {
    LinkHealth h;
    for (uint32_t i = 0; i < LinkHealth::FAILS_TO_RECOVER; i++) h.fail(0);
    h.fail(LinkHealth::BACKOFF_MIN_MS);
    TEST_ASSERT_EQUAL_UINT32(2, h.recoveries());
}

int main(int, char**) {
    UNITY_BEGIN();
    RUN_TEST(test_isolated_failures_do_not_trigger_recovery);
    RUN_TEST(test_consecutive_failures_trigger_recovery);
    RUN_TEST(test_while_degraded_waits_backoff_before_next_attempt);
    RUN_TEST(test_backoff_doubles_up_to_max);
    RUN_TEST(test_success_clears_degraded_and_backoff);
    RUN_TEST(test_healthy_link_always_tries);
    RUN_TEST(test_backoff_survives_clock_wrap);
    RUN_TEST(test_counts_recoveries);
    return UNITY_END();
}
