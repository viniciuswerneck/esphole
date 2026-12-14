#include <unity.h>
#include "carousel.h"

void setUp() {}
void tearDown() {}

static constexpr uint32_t ROT = 5000;
static constexpr int N = 3;

void test_rotates_after_interval() {
    Carousel c;
    TEST_ASSERT_FALSE(carousel_tick(c, 4999, false, ROT, N));
    TEST_ASSERT_EQUAL_INT(0, c.screen);
    TEST_ASSERT_FALSE(carousel_tick(c, 5000, false, ROT, N));
    TEST_ASSERT_EQUAL_INT(1, c.screen);
    carousel_tick(c, 10000, false, ROT, N);
    carousel_tick(c, 15000, false, ROT, N);
    TEST_ASSERT_EQUAL_INT(0, c.screen);
}

void test_pause_jumps_to_status_at_once() {   // pausa pelo painel com o gráfico na tela
    Carousel c;
    carousel_tick(c, 5000, false, ROT, N);
    TEST_ASSERT_EQUAL_INT(1, c.screen);
    TEST_ASSERT_TRUE(carousel_tick(c, 6000, true, ROT, N));
    TEST_ASSERT_EQUAL_INT(0, c.screen);
}

void test_status_stays_while_paused() {
    Carousel c;
    carousel_tick(c, 1000, true, ROT, N);
    TEST_ASSERT_FALSE(carousel_tick(c, 60000, true, ROT, N));
    TEST_ASSERT_EQUAL_INT(0, c.screen);
}

void test_click_while_paused_returns_to_status() {   // o clique ainda troca de tela; o carrossel volta ao status
    Carousel c;
    carousel_tick(c, 1000, true, ROT, N);
    carousel_next(c, 2000, N);
    TEST_ASSERT_EQUAL_INT(1, c.screen);
    carousel_tick(c, 7000, true, ROT, N);
    TEST_ASSERT_EQUAL_INT(2, c.screen);
    carousel_tick(c, 12000, true, ROT, N);
    TEST_ASSERT_EQUAL_INT(0, c.screen);
    carousel_tick(c, 30000, true, ROT, N);
    TEST_ASSERT_EQUAL_INT(0, c.screen);
}

void test_resume_shows_status_and_rotates_again() {   // Reativar ou fim automático da pausa
    Carousel c;
    carousel_tick(c, 1000, true, ROT, N);
    carousel_next(c, 2000, N);
    TEST_ASSERT_TRUE(carousel_tick(c, 3000, false, ROT, N));
    TEST_ASSERT_EQUAL_INT(0, c.screen);
    TEST_ASSERT_FALSE(carousel_tick(c, 7999, false, ROT, N));
    TEST_ASSERT_EQUAL_INT(0, c.screen);
    carousel_tick(c, 8000, false, ROT, N);
    TEST_ASSERT_EQUAL_INT(1, c.screen);
}

void test_rotation_survives_clock_wrap() {
    Carousel c;
    c.changed_ms = 0xFFFFF000u;
    carousel_tick(c, 0xFFFFF000u + ROT, false, ROT, N);
    TEST_ASSERT_EQUAL_INT(1, c.screen);
}

int main(int, char**) {
    UNITY_BEGIN();
    RUN_TEST(test_rotates_after_interval);
    RUN_TEST(test_pause_jumps_to_status_at_once);
    RUN_TEST(test_status_stays_while_paused);
    RUN_TEST(test_click_while_paused_returns_to_status);
    RUN_TEST(test_resume_shows_status_and_rotates_again);
    RUN_TEST(test_rotation_survives_clock_wrap);
    return UNITY_END();
}
