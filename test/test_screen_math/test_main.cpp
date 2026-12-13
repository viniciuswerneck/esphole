#include <unity.h>
#include "screen_math.h"

void setUp() {}
void tearDown() {}

void test_bars_scale_to_max() {
    uint32_t v[4] = {0, 50, 100, 25};
    uint8_t h[4];
    bar_heights(v, 4, 40, h);
    TEST_ASSERT_EQUAL_UINT8(0, h[0]);
    TEST_ASSERT_EQUAL_UINT8(20, h[1]);
    TEST_ASSERT_EQUAL_UINT8(40, h[2]);
    TEST_ASSERT_EQUAL_UINT8(10, h[3]);
}

void test_small_nonzero_value_is_visible() {   // 1 consulta numa hora com pico de 10 mil ainda aparece
    uint32_t v[2] = {1, 10000};
    uint8_t h[2];
    bar_heights(v, 2, 40, h);
    TEST_ASSERT_EQUAL_UINT8(1, h[0]);
}

void test_all_zero() {
    uint32_t v[3] = {0, 0, 0};
    uint8_t h[3] = {9, 9, 9};
    bar_heights(v, 3, 40, h);
    for (int i = 0; i < 3; i++) TEST_ASSERT_EQUAL_UINT8(0, h[i]);
}

void test_huge_values_do_not_overflow() {
    uint32_t v[2] = {0xFFFFFFFFu, 0x7FFFFFFFu};
    uint8_t h[2];
    bar_heights(v, 2, 40, h);
    TEST_ASSERT_EQUAL_UINT8(40, h[0]);
    TEST_ASSERT_EQUAL_UINT8(19, h[1]);   // 0x7FFFFFFF/0xFFFFFFFF*40 = 19,99 → 19
}

void test_part_height_uses_same_scale() {   // parte bloqueada desenhada dentro da barra total
    uint32_t total[2] = {100, 40}, blocked[2] = {50, 40};
    uint8_t ht[2], hb[2];
    bar_heights(total, 2, 40, ht);
    bar_heights_scaled(blocked, 2, 40, 100, hb);
    TEST_ASSERT_EQUAL_UINT8(20, hb[0]);
    TEST_ASSERT_EQUAL_UINT8(ht[1], hb[1]);
    TEST_ASSERT_TRUE(hb[0] <= ht[0]);
}

void test_rssi_bars() {
    TEST_ASSERT_EQUAL_INT(0, rssi_bars(0));      // 0 = sem conexão (esp_wifi devolve 0)
    TEST_ASSERT_EQUAL_INT(4, rssi_bars(-50));
    TEST_ASSERT_EQUAL_INT(3, rssi_bars(-62));
    TEST_ASSERT_EQUAL_INT(2, rssi_bars(-72));
    TEST_ASSERT_EQUAL_INT(1, rssi_bars(-82));
    TEST_ASSERT_EQUAL_INT(1, rssi_bars(-95));    // conectado mas fraco ainda mostra 1
}

void test_percent() {
    TEST_ASSERT_EQUAL_UINT32(0, percent(5, 0));
    TEST_ASSERT_EQUAL_UINT32(25, percent(1, 4));
    TEST_ASSERT_EQUAL_UINT32(33, percent(1, 3));
    TEST_ASSERT_EQUAL_UINT32(100, percent(0xFFFFFFFFu, 0xFFFFFFFFu));
}

int main(int, char**) {
    UNITY_BEGIN();
    RUN_TEST(test_bars_scale_to_max);
    RUN_TEST(test_small_nonzero_value_is_visible);
    RUN_TEST(test_all_zero);
    RUN_TEST(test_huge_values_do_not_overflow);
    RUN_TEST(test_part_height_uses_same_scale);
    RUN_TEST(test_rssi_bars);
    RUN_TEST(test_percent);
    return UNITY_END();
}
