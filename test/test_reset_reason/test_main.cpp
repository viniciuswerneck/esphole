#include <unity.h>
#include <cstring>
#include "reset_reason.h"

void setUp() {}
void tearDown() {}

// Códigos do esp_reset_reason_t do ESP-IDF 5.x.
void test_poweron_is_power_or_en() { TEST_ASSERT_EQUAL_STRING("energia ou botao EN", reset_reason_text(1)); }
void test_software_restart() { TEST_ASSERT_EQUAL_STRING("reinicio pelo software", reset_reason_text(3)); }
void test_panic() { TEST_ASSERT_EQUAL_STRING("travamento (panic)", reset_reason_text(4)); }
void test_watchdogs() {
    TEST_ASSERT_EQUAL_STRING("watchdog", reset_reason_text(5));
    TEST_ASSERT_EQUAL_STRING("watchdog", reset_reason_text(6));
    TEST_ASSERT_EQUAL_STRING("watchdog", reset_reason_text(7));
}
void test_brownout() { TEST_ASSERT_EQUAL_STRING("queda de tensao", reset_reason_text(9)); }
void test_unknown_codes() {
    TEST_ASSERT_EQUAL_STRING("desconhecido", reset_reason_text(0));
    TEST_ASSERT_EQUAL_STRING("desconhecido", reset_reason_text(99));
    TEST_ASSERT_EQUAL_STRING("desconhecido", reset_reason_text(-1));
}
void test_crash_classification() {
    TEST_ASSERT_FALSE(reset_reason_is_problem(1));
    TEST_ASSERT_FALSE(reset_reason_is_problem(3));
    TEST_ASSERT_TRUE(reset_reason_is_problem(4));
    TEST_ASSERT_TRUE(reset_reason_is_problem(5));
    TEST_ASSERT_TRUE(reset_reason_is_problem(6));
    TEST_ASSERT_TRUE(reset_reason_is_problem(7));
    TEST_ASSERT_TRUE(reset_reason_is_problem(9));
    TEST_ASSERT_FALSE(reset_reason_is_problem(0));
}
void test_texts_are_ascii_for_oled_and_json() {   // sem acento: o OLED e o JSON não precisam escapar
    for (int c = -1; c < 20; c++)
        for (const char* p = reset_reason_text(c); *p; p++) TEST_ASSERT_TRUE((unsigned char)*p >= 32 && (unsigned char)*p < 127 && *p != '"');
}

void test_short_texts_fit_system_line() {   // "Reinicio: " + texto cabe nos 21 caracteres do OLED
    TEST_ASSERT_EQUAL_STRING("energia", reset_reason_short(1));
    TEST_ASSERT_EQUAL_STRING("software", reset_reason_short(3));
    TEST_ASSERT_EQUAL_STRING("travamento", reset_reason_short(4));
    TEST_ASSERT_EQUAL_STRING("watchdog", reset_reason_short(6));
    TEST_ASSERT_EQUAL_STRING("tensao", reset_reason_short(9));
    TEST_ASSERT_EQUAL_STRING("?", reset_reason_short(42));
    for (int c = -1; c < 20; c++) TEST_ASSERT_TRUE(strlen(reset_reason_short(c)) <= 11);
}

int main(int, char**) {
    UNITY_BEGIN();
    RUN_TEST(test_poweron_is_power_or_en);
    RUN_TEST(test_software_restart);
    RUN_TEST(test_panic);
    RUN_TEST(test_watchdogs);
    RUN_TEST(test_brownout);
    RUN_TEST(test_unknown_codes);
    RUN_TEST(test_crash_classification);
    RUN_TEST(test_texts_are_ascii_for_oled_and_json);
    RUN_TEST(test_short_texts_fit_system_line);
    return UNITY_END();
}
