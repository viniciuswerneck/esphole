#include <unity.h>
#include "ratelimit.h"

void setUp() {}
void tearDown() {}

static constexpr uint32_t IP1 = 0x0100A8C0;   // 192.168.0.1
static constexpr uint32_t IP2 = 0x0200A8C0;

void test_not_blocked_initially() {
    FailThrottle t;
    TEST_ASSERT_FALSE(t.blocked(IP1, 0));
}

void test_blocks_after_max_failures() {
    FailThrottle t;
    for (uint32_t i = 0; i < FailThrottle::MAX_FAILS - 1; i++) TEST_ASSERT_FALSE(t.fail(IP1, 1000));
    TEST_ASSERT_TRUE(t.fail(IP1, 1000));
    TEST_ASSERT_TRUE(t.blocked(IP1, 1000));
    TEST_ASSERT_TRUE(t.blocked(IP1, 1000 + FailThrottle::BLOCK_MS - 1));
}

void test_block_expires() {
    FailThrottle t;
    for (uint32_t i = 0; i < FailThrottle::MAX_FAILS; i++) t.fail(IP1, 0);
    TEST_ASSERT_TRUE(t.blocked(IP1, 0));
    TEST_ASSERT_FALSE(t.blocked(IP1, FailThrottle::BLOCK_MS));
    TEST_ASSERT_FALSE(t.blocked(IP1, FailThrottle::BLOCK_MS + 1));
}

void test_success_resets_failures() {
    FailThrottle t;
    for (uint32_t i = 0; i < FailThrottle::MAX_FAILS - 1; i++) t.fail(IP1, 0);
    t.success(IP1);
    for (uint32_t i = 0; i < FailThrottle::MAX_FAILS - 1; i++) TEST_ASSERT_FALSE(t.fail(IP1, 0));
    TEST_ASSERT_FALSE(t.blocked(IP1, 0));
}

void test_ips_are_independent() {
    FailThrottle t;
    for (uint32_t i = 0; i < FailThrottle::MAX_FAILS; i++) t.fail(IP1, 0);
    TEST_ASSERT_TRUE(t.blocked(IP1, 0));
    TEST_ASSERT_FALSE(t.blocked(IP2, 0));
    TEST_ASSERT_FALSE(t.fail(IP2, 0));
}

void test_stale_failures_do_not_accumulate_forever() {
    FailThrottle t;
    for (uint32_t i = 0; i < FailThrottle::MAX_FAILS - 1; i++) t.fail(IP1, 0);
    // Uma falha isolada depois da janela recomeça a contagem.
    TEST_ASSERT_FALSE(t.fail(IP1, FailThrottle::WINDOW_MS + 1));
    TEST_ASSERT_FALSE(t.blocked(IP1, FailThrottle::WINDOW_MS + 1));
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_not_blocked_initially);
    RUN_TEST(test_blocks_after_max_failures);
    RUN_TEST(test_block_expires);
    RUN_TEST(test_success_resets_failures);
    RUN_TEST(test_ips_are_independent);
    RUN_TEST(test_stale_failures_do_not_accumulate_forever);
    return UNITY_END();
}
