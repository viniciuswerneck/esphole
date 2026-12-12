#include <unity.h>
#include "ratelimit.h"

void setUp() {}
void tearDown() {}

static constexpr uint32_t IP1 = 0x0100A8C0;   // 192.168.0.1
static constexpr uint32_t IP2 = 0x0200A8C0;
static constexpr uint32_t IP3 = 0x0300A8C0;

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

void test_eviction_prefers_non_blocked_slot() {
    FailThrottle t;
    for (uint32_t i = 0; i < FailThrottle::MAX_FAILS; i++) t.fail(IP1, 0);
    for (uint32_t i = 0; i < FailThrottle::MAX_FAILS; i++) t.fail(IP2, 0);
    for (uint32_t i = 0; i < FailThrottle::MAX_FAILS; i++) t.fail(IP3, 0);
    t.fail(IP1 + 100, 0);                        // 4º slot, uma falha (não bloqueado)
    for (uint32_t i = 0; i < FailThrottle::MAX_FAILS; i++) t.fail(IP1 + 200, 1000);   // precisa de vaga
    TEST_ASSERT_TRUE(t.blocked(IP1, 1000));
    TEST_ASSERT_TRUE(t.blocked(IP2, 1000));
    TEST_ASSERT_TRUE(t.blocked(IP3, 1000));
}

void test_eviction_sacrifices_earliest_expiring_block() {
    FailThrottle t;
    for (uint32_t i = 0; i < FailThrottle::MAX_FAILS; i++) t.fail(IP1, 0);        // expira em 60000
    for (uint32_t i = 0; i < FailThrottle::MAX_FAILS; i++) t.fail(IP2, 1000);     // expira em 61000
    for (uint32_t i = 0; i < FailThrottle::MAX_FAILS; i++) t.fail(IP3, 2000);     // 62000
    for (uint32_t i = 0; i < FailThrottle::MAX_FAILS; i++) t.fail(IP1 + 100, 3000);  // 63000
    // Todos os 4 slots ativos: a vítima tem que ser o bloqueio que expira primeiro (IP1).
    t.fail(IP1 + 200, 4000);
    TEST_ASSERT_FALSE(t.blocked(IP1, 4000));
    TEST_ASSERT_TRUE(t.blocked(IP2, 4000));
    TEST_ASSERT_TRUE(t.blocked(IP3, 4000));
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
    RUN_TEST(test_eviction_prefers_non_blocked_slot);
    RUN_TEST(test_eviction_sacrifices_earliest_expiring_block);
    RUN_TEST(test_stale_failures_do_not_accumulate_forever);
    return UNITY_END();
}
