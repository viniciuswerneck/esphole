#include <unity.h>
#include <cstring>
#include "rest_screen.h"

void setUp() {}
void tearDown() {}

void test_line_format() {
    char b[32];
    TEST_ASSERT_EQUAL_UINT32(16, rest_line(b, sizeof b, "Ativo", 1234));
    TEST_ASSERT_EQUAL_STRING("Ativo  1234 bloq", b);
}

// Linha longa demais: primeiro some o " bloq", depois a contagem; nunca corta um número no meio.
void test_line_drops_suffix_when_long() {
    char b[32];
    size_t n = rest_line(b, sizeof b, "Ativo", 4294967295u);
    TEST_ASSERT_EQUAL_STRING("Ativo 4294967295", b);
    TEST_ASSERT_EQUAL_UINT32(strlen(b), n);
}

void test_line_truncates() {
    char b[32];
    size_t n = rest_line(b, sizeof b, "Pausado 59m59s", 4294967295u);
    TEST_ASSERT_EQUAL_STRING("Pausado 59m59s", b);
    TEST_ASSERT_TRUE(strlen(b) <= REST_LINE_MAX);
    TEST_ASSERT_EQUAL_UINT32(strlen(b), n);
}

void test_line_status_longer_than_max() {
    char b[32];
    size_t n = rest_line(b, sizeof b, "Status muito comprido demais", 7);
    TEST_ASSERT_EQUAL_UINT32(REST_LINE_MAX, strlen(b));
    TEST_ASSERT_EQUAL_UINT32(REST_LINE_MAX, n);
}

void test_line_small_cap() {
    char b[16];
    memset(b, 'X', sizeof b);
    size_t n = rest_line(b, 6, "Ativo", 1234);
    TEST_ASSERT_EQUAL_UINT32(5, strlen(b));
    TEST_ASSERT_EQUAL_UINT32(5, n);
    TEST_ASSERT_EQUAL_CHAR('X', b[6]);   // não escreveu além de cap
}

void test_block_width() { TEST_ASSERT_EQUAL_INT(120, rest_block_width(19)); }

void test_position_in_bounds() {
    for (uint32_t s = 0; s < 10000; s++) {
        RestPos p = rest_position(s, 120, 8);
        TEST_ASSERT_TRUE(p.x >= 0 && p.x <= 8);
        TEST_ASSERT_TRUE(p.y >= 0 && p.y <= 56);
    }
}

void test_position_varies() {
    bool seen[64] = {};
    int distinct = 0;
    for (uint32_t s = 0; s < 100; s++) {
        RestPos p = rest_position(s, 60, 8);
        if (!seen[p.y]) { seen[p.y] = true; distinct++; }
    }
    TEST_ASSERT_TRUE(distinct >= 5);
}

void test_position_deterministic() {
    RestPos a = rest_position(12345, 60, 8), b = rest_position(12345, 60, 8);
    TEST_ASSERT_EQUAL_INT(a.x, b.x);
    TEST_ASSERT_EQUAL_INT(a.y, b.y);
}

void test_position_wider_than_screen() {
    for (uint32_t s = 0; s < 100; s++) TEST_ASSERT_EQUAL_INT(0, rest_position(s, 200, 8).x);
}

int main(int, char**) {
    UNITY_BEGIN();
    RUN_TEST(test_line_format);
    RUN_TEST(test_line_drops_suffix_when_long);
    RUN_TEST(test_line_truncates);
    RUN_TEST(test_line_status_longer_than_max);
    RUN_TEST(test_line_small_cap);
    RUN_TEST(test_block_width);
    RUN_TEST(test_position_in_bounds);
    RUN_TEST(test_position_varies);
    RUN_TEST(test_position_deterministic);
    RUN_TEST(test_position_wider_than_screen);
    return UNITY_END();
}
