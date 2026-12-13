#include <unity.h>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include "oled_gfx.h"
#include "screens.h"

void setUp() {}
void tearDown() {}

static uint8_t fb[1024];

static bool lit(int x, int y) { return fb[(y >> 3) * 128 + x] & (1 << (y & 7)); }
static int lit_in_rows(int y0, int y1) {
    int n = 0;
    for (int y = y0; y <= y1; y++)
        for (int x = 0; x < 128; x++) n += lit(x, y);
    return n;
}

// Com ESPHOLE_SCREEN_DUMP=<pasta>, grava cada tela como PBM para a prévia colorida (tools/oled_preview.py).
static void dump(const char* name) {
    const char* dir = getenv("ESPHOLE_SCREEN_DUMP");
    if (!dir) return;
    char path[256];
    snprintf(path, sizeof path, "%s/%s.pbm", dir, name);
    FILE* f = fopen(path, "w");
    if (!f) return;
    fprintf(f, "P1\n128 64\n");
    for (int y = 0; y < 64; y++) {
        for (int x = 0; x < 128; x++) fputs(lit(x, y) ? "1 " : "0 ", f);
        fputc('\n', f);
    }
    fclose(f);
}

// Regras de layout do display de duas cores (faixa amarela = linhas 0..15):
// nada sai da tela, o conteúdo não invade a faixa amarela e a divisa (14..16) fica livre.
static void check_layout(const Canvas& c, const char* name) {
    char msg[96];
    snprintf(msg, sizeof msg, "%s: pixels fora da tela", name);
    TEST_ASSERT_EQUAL_MESSAGE(0, c.clipped(), msg);
    snprintf(msg, sizeof msg, "%s: conteudo na faixa amarela", name);
    TEST_ASSERT_EQUAL_MESSAGE(0, c.band_violations(), msg);
    snprintf(msg, sizeof msg, "%s: algo na divisa das cores", name);
    TEST_ASSERT_EQUAL_MESSAGE(0, lit_in_rows(14, 16), msg);
    snprintf(msg, sizeof msg, "%s: tela sem cabecalho", name);
    TEST_ASSERT_TRUE_MESSAGE(lit_in_rows(0, 13) > 0, msg);
    snprintf(msg, sizeof msg, "%s: tela sem conteudo", name);
    TEST_ASSERT_TRUE_MESSAGE(lit_in_rows(17, 63) > 0, msg);
    dump(name);
}

// ---------- primitivas ----------

void test_pixel_outside_counts_as_clipped() {
    Canvas c(fb);
    c.pixel(-1, 0);
    c.pixel(128, 10);
    c.pixel(5, 64);
    TEST_ASSERT_EQUAL(3, c.clipped());
    TEST_ASSERT_EQUAL(0, lit_in_rows(0, 63));
}

void test_content_in_yellow_band_is_a_violation() {
    Canvas c(fb);
    c.pixel(0, 5);                 // cabeçalho: livre
    c.begin_content();
    c.pixel(0, 15);                // conteúdo na faixa amarela
    c.pixel(0, CONTENT_TOP);
    TEST_ASSERT_EQUAL(1, c.band_violations());
}

void test_text_width_has_no_trailing_gap() {
    Canvas c(fb);
    TEST_ASSERT_EQUAL(5, c.text_width("A"));
    TEST_ASSERT_EQUAL(11, c.text_width("AB"));
    TEST_ASSERT_EQUAL(22, c.text_width("AB", 2));
    TEST_ASSERT_EQUAL(0, c.text_width(""));
    TEST_ASSERT_EQUAL(5, c.text_width("\xC3\xA9"));   // "é" conta como 1 caractere
}

void test_big_text_is_smoothed() {
    // A barra "/" em escala 2 sem suavização é uma escada de blocos 2×2; suavizada (Scale2x),
    // os cantos da escada são preenchidos e sobra menos serrilhado — mas nunca vira um borrão.
    Canvas c(fb);
    c.text(0, 0, "/", 2);
    int smooth = lit_in_rows(0, 13);
    Canvas raw(fb);
    raw.text(0, 0, "/", 2, false);
    int blocky = lit_in_rows(0, 13);
    TEST_ASSERT_TRUE(smooth > blocky);
    TEST_ASSERT_TRUE(smooth < blocky * 2);
}

void test_straight_stroke_is_not_deformed() {   // "|" é uma coluna de 7 px: vira 2×14, sem cantos inventados
    Canvas c(fb);
    c.text(0, 0, "|", 2);
    TEST_ASSERT_EQUAL(28, lit_in_rows(0, 63));
}

void test_scale3_keeps_size() {
    Canvas c(fb);
    c.text(0, 0, "8", 3);
    TEST_ASSERT_EQUAL(0, c.clipped());
    TEST_ASSERT_EQUAL(0, lit_in_rows(21, 63));   // 7 linhas × 3 = 21
    TEST_ASSERT_TRUE(lit_in_rows(0, 20) > 0);
}

// ---------- telas ----------

static uint32_t HOURS_Q[24], HOURS_B[24];
static void fill_hours(uint32_t scale) {
    for (int i = 0; i < 24; i++) {
        HOURS_Q[i] = (uint32_t)((i * 37 % 24 + 3) * scale);
        HOURS_B[i] = HOURS_Q[i] / (3 + i % 4);
    }
}

void test_status_screens() {
    struct { const char* name; StatusModel m; } cases[] = {
        {"status_ativo", {StatusKind::Ok, "Ativo", "192.168.0.200", -58, 15234, 2210}},
        {"status_pausado", {StatusKind::Paused, "Pausado", "volta em 59m59s", -70, 15234, 2210}},
        {"status_offline", {StatusKind::Warn, "Offline", "sem internet", -80, 0, 0}},
        {"status_sem_wifi", {StatusKind::Warn, "Sem Wi-Fi", "reconectando...", 0, 99, 1}},
        {"status_aguarde", {StatusKind::Wait, "Aguarde", "conectando ao Wi-Fi", 0, 0, 0}},
        {"status_extremo", {StatusKind::Warn, "Texto muito longo", "um detalhe longo demais p/ caber", -40,
                            4294967295u, 4294967295u}},
    };
    for (auto& k : cases) {
        Canvas c(fb);
        draw_status(c, k.m);
        check_layout(c, k.name);
    }
}

void test_status_shows_detail_and_percentage_text() {
    Canvas c(fb);
    draw_status(c, {StatusKind::Ok, "Ativo", "192.168.0.200", -58, 1000, 250});
    TEST_ASSERT_TRUE(lit_in_rows(48, 63) > 0);   // linha de bloqueios embaixo
}

void test_chart_screens() {
    fill_hours(100);
    Canvas a(fb);
    draw_chart(a, {HOURS_Q, HOURS_B, 24, 52000, 9100, 12});
    check_layout(a, "grafico");

    uint32_t zq[24] = {}, zb[24] = {};
    Canvas b(fb);
    draw_chart(b, {zq, zb, 24, 0, 0, 0});
    check_layout(b, "grafico_vazio");

    for (int i = 0; i < 24; i++) { HOURS_Q[i] = 4294967295u; HOURS_B[i] = 4294967295u; }
    Canvas d(fb);
    draw_chart(d, {HOURS_Q, HOURS_B, 24, 4294967295u, 4294967295u, 4294967295u});
    check_layout(d, "grafico_extremo");
}

void test_last_blocked_screens() {
    Canvas a(fb);
    draw_last_blocked(a, "googleads.g.doubleclick.net", 2210, 0);
    check_layout(a, "bloqueado");
    Canvas b(fb);
    draw_last_blocked(b, "", 0, 0);
    check_layout(b, "bloqueado_nenhum");
    char huge[254];
    memset(huge, 'a', sizeof huge - 1);
    huge[sizeof huge - 1] = 0;
    for (uint32_t t = 0; t < 120000; t += 400) {   // rolagem inteira de um nome de 253 caracteres
        Canvas c(fb);
        draw_last_blocked(c, huge, 4294967295u, t);
        TEST_ASSERT_EQUAL(0, c.clipped());
        TEST_ASSERT_EQUAL(0, c.band_violations());
    }
    Canvas d(fb);
    draw_last_blocked(d, huge, 4294967295u, 0);
    check_layout(d, "bloqueado_extremo");
}

void test_system_screens() {
    Canvas a(fb);
    draw_system(a, {"192.168.0.200", 3 * 86400 + 4 * 3600 + 5 * 60, 93, -58, "2.1.0", "energia"});
    check_layout(a, "sistema");
    Canvas b(fb);
    draw_system(b, {"255.255.255.255", 4294967295u, 4294967, -128, "10.20.30-rc1", "reset externo"});
    check_layout(b, "sistema_extremo");
}

void test_other_screens() {
    Canvas a(fb);
    draw_setup(a, "ESP-Hole-Setup", "esphole123");
    check_layout(a, "configurar");
    Canvas b(fb);
    draw_countdown(b, 5);
    check_layout(b, "contagem");
    Canvas c(fb);
    draw_toast(c, "Pausado 5 min");
    check_layout(c, "aviso");
    Canvas d(fb);
    draw_toast(d, "mensagem bem compridaa");
    check_layout(d, "aviso_longo");
    Canvas e(fb);
    draw_splash(e);
    check_layout(e, "inicio");
}

int main(int, char**) {
    UNITY_BEGIN();
    RUN_TEST(test_pixel_outside_counts_as_clipped);
    RUN_TEST(test_content_in_yellow_band_is_a_violation);
    RUN_TEST(test_text_width_has_no_trailing_gap);
    RUN_TEST(test_big_text_is_smoothed);
    RUN_TEST(test_straight_stroke_is_not_deformed);
    RUN_TEST(test_scale3_keeps_size);
    RUN_TEST(test_status_screens);
    RUN_TEST(test_status_shows_detail_and_percentage_text);
    RUN_TEST(test_chart_screens);
    RUN_TEST(test_last_blocked_screens);
    RUN_TEST(test_system_screens);
    RUN_TEST(test_other_screens);
    return UNITY_END();
}
