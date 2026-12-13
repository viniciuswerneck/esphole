#include "oled.h"
#include <cstdio>
#include <cstring>
#include "driver/i2c_master.h"
#include "esp_log.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_netif_ip_addr.h"
#include "app.h"
#include "dns_server.h"
#include "font6x8.h"
#include "net.h"
#include "rest_screen.h"
#include "screen_math.h"
#include "stats.h"
#include "link_health.h"

static const char* TAG = "oled";
static TaskHandle_t s_task = nullptr;
static i2c_master_bus_handle_t s_bus = nullptr;
static i2c_master_dev_handle_t s_dev;
static LinkHealth s_link;               // saúde do I²C: recupera o display travado com backoff
static uint8_t s_fb[1 + 1024];          // 0x40 + 128x64/8
static uint8_t* const fb = s_fb + 1;

static constexpr uint32_t SLEEP_MS = 10 * 60 * 1000, ROTATE_MS = 5000;
static volatile uint32_t s_last_activity, s_wake_until, s_system_until, s_toast_until, s_screen_changed;
static volatile int s_screen = 0, s_countdown = -1;
static char s_toast[22];
static volatile bool s_on = true;
static volatile bool s_rest = false;             // modo descanso: brilho mínimo, linha que se move
static constexpr uint8_t CONTRAST_FULL = 0xCF, CONTRAST_REST = 0x01;
static constexpr uint32_t REST_MOVE_MS = 60 * 1000;

static inline uint32_t ms() { return (uint32_t)(esp_timer_get_time() / 1000); }
// Acorda a tarefa do OLED na hora (clique, aviso, contagem), sem esperar o fim do intervalo.
static void poke() { if (s_task) xTaskNotifyGive(s_task); }
static void wait_or_poke(uint32_t ms_) { ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(ms_)); }

static esp_err_t cmd(const uint8_t* c, size_t n) {
    uint8_t buf[32];
    buf[0] = 0x00;
    memcpy(buf + 1, c, n);
    return i2c_master_transmit(s_dev, buf, n + 1, 50);
}
static esp_err_t cmd1(uint8_t c) { return cmd(&c, 1); }

static esp_err_t flush() {
    static const uint8_t win[] = {0x21, 0, 127, 0x22, 0, 7};
    esp_err_t e = cmd(win, sizeof win);
    if (e != ESP_OK) return e;
    s_fb[0] = 0x40;
    return i2c_master_transmit(s_dev, s_fb, sizeof s_fb, 100);
}

static esp_err_t power(bool on) {
    if (on == s_on) return ESP_OK;
    esp_err_t e = cmd1(on ? 0xAF : 0xAE);
    if (e == ESP_OK) s_on = on;
    return e;
}

static esp_err_t set_rest(bool on) {
    esp_err_t e = power(true);
    if (e != ESP_OK || on == s_rest) return e;
    const uint8_t c[] = {0x81, on ? CONTRAST_REST : CONTRAST_FULL};
    // Só marca o estado se o display recebeu: uma falha de I²C é tentada de novo no próximo ciclo,
    // em vez de deixar o modo normal com brilho mínimo até o próximo descanso.
    e = cmd(c, sizeof c);
    if (e == ESP_OK) s_rest = on;
    return e;
}

// Sequência de inicialização do SSD1306. Volta com brilho cheio e display ligado.
static esp_err_t display_init() {
    static const uint8_t init[] = {0xAE, 0xD5, 0x80, 0xA8, 0x3F, 0xD3, 0x00, 0x40, 0x8D, 0x14, 0x20, 0x00,
                                   0xA1, 0xC8, 0xDA, 0x12, 0x81, 0xCF, 0xD9, 0xF1, 0xDB, 0x40, 0xA4, 0xA6};
    esp_err_t e = cmd(init, sizeof init);
    if (e != ESP_OK) return e;
    s_on = false;
    s_rest = false;   // o init repõe o contraste cheio
    return power(true);
}

// ---------- desenho ----------
static void clear() { memset(fb, 0, 1024); }
static void pixel(int x, int y) { if (x >= 0 && x < 128 && y >= 0 && y < 64) fb[(y >> 3) * 128 + x] |= 1 << (y & 7); }
static void hline(int x0, int x1, int y) { for (int x = x0; x <= x1; x++) pixel(x, y); }

// UTF‑8 → ASCII (acentos do português viram a letra sem acento)
static char fold(const char*& s) {
    uint8_t c = (uint8_t)*s++;
    if (c < 0x80) return (c >= 32 && c <= 126) ? (char)c : '?';
    if (c != 0xC3 || !*s) { while ((uint8_t)*s >= 0x80 && (uint8_t)*s < 0xC0) s++; return '?'; }
    uint8_t d = (uint8_t)*s++;
    static const char map[] = "AAAAAAACEEEEIIII" "DNOOOOOxOUUUUYPs" "aaaaaaaceeeeiiii" "dnooooo/ouuuuypy";
    return (d >= 0x80 && d <= 0xBF) ? map[d - 0x80] : '?';
}

static int text(int x, int y, const char* s, int scale = 1) {
    while (*s) {
        char ch = fold(s);
        const uint8_t* g = FONT5X7[ch - 32];
        for (int col = 0; col < 5; col++)
            for (int row = 0; row < 7; row++)
                if (g[col] & (1 << row))
                    for (int dx = 0; dx < scale; dx++)
                        for (int dy = 0; dy < scale; dy++) pixel(x + col * scale + dx, y + row * scale + dy);
        x += 6 * scale;
    }
    return x;
}
static int text_width(const char* s, int scale = 1) {
    int n = 0;
    while (*s) { fold(s); n++; }
    return n * 6 * scale;
}
static void center(int y, const char* s, int scale = 1) { text((128 - text_width(s, scale)) / 2, y, s, scale); }

static void header(const char* title) {
    text(0, 0, title);
    hline(0, 127, 10);
}

static const char* status_text(char* buf, size_t cap) {
    DnsHealth h = dns_health();
    NetState st = net_state();
    if (net_setup_mode()) return "Configuracao";
    if (st == NetState::Connecting) return "Conectando...";
    if (st == NetState::Offline) return "Sem Wi-Fi";
    if (!h.upstream_ok) return "Sem internet";
    uint32_t p = dns_pause_remaining();
    if (p) { snprintf(buf, cap, "Pausado %um%02us", (unsigned)(p / 60), (unsigned)(p % 60)); return buf; }
    if (!h.bloom_ok) return "Lista ausente";
    return "Ativo";
}

static void ip_str(char* buf, size_t cap) {
    uint32_t ip = net_ip();
    if (!ip) { snprintf(buf, cap, "sem IP"); return; }
    esp_ip4_addr_t a;
    a.addr = ip;
    snprintf(buf, cap, IPSTR, IP2STR(&a));
}

// ---------- ícones 8×8 (bit 7 = pixel da esquerda) ----------
static const uint8_t ICON_OK[8]    = {0x18, 0x7E, 0xFF, 0xFD, 0xFB, 0xB7, 0xCF, 0x7E};   // escudo com check
static const uint8_t ICON_PAUSE[8] = {0x00, 0x66, 0x66, 0x66, 0x66, 0x66, 0x66, 0x00};
static const uint8_t ICON_WARN[8]  = {0x18, 0x18, 0x3C, 0x24, 0x66, 0x42, 0xDB, 0xFF};   // triângulo com "!"
static const uint8_t ICON_WAIT[8]  = {0x00, 0x00, 0x00, 0xDB, 0xDB, 0x00, 0x00, 0x00};   // reticências
static const uint8_t ICON_BLOCK[8] = {0x3C, 0x42, 0xA1, 0x91, 0x89, 0x85, 0x42, 0x3C};   // círculo cortado

static void fill_rect(int x, int y, int w, int h) { for (int j = 0; j < h; j++) hline(x, x + w - 1, y + j); }
static void vline(int x, int y0, int y1) { for (int y = y0; y <= y1; y++) pixel(x, y); }
static void icon(int x, int y, const uint8_t* rows, int scale = 1) {
    for (int r = 0; r < 8; r++)
        for (int c = 0; c < 8; c++)
            if (rows[r] & (0x80 >> c)) fill_rect(x + c * scale, y + r * scale, scale, scale);
}

static const uint8_t* status_icon() {
    if (net_setup_mode() || net_state() == NetState::Connecting) return ICON_WAIT;
    if (net_state() == NetState::Offline || !dns_health().upstream_ok) return ICON_WARN;
    if (dns_pause_remaining()) return ICON_PAUSE;
    if (!dns_health().bloom_ok) return ICON_WARN;
    return ICON_OK;
}

// Sinal do Wi-Fi: 4 barras crescentes no canto superior direito.
static void wifi_bars(int x, int y_bottom) {
    int n = rssi_bars(net_rssi());
    for (int i = 0; i < 4; i++) {
        int h = 2 + i * 2;
        if (i < n) fill_rect(x + i * 4, y_bottom - h + 1, 3, h);
        else pixel(x + i * 4 + 1, y_bottom);   // barra apagada vira um ponto na base
    }
}

static void screen_main() {
    char ip[20], st[24], l[32];
    text(0, 0, "ESP Hole");
    wifi_bars(113, 7);
    hline(0, 127, 10);
    const char* status = status_text(st, sizeof st);
    icon(0, 15, status_icon(), 2);   // 16×16
    if (text_width(status, 2) <= 108) text(20, 16, status, 2);
    else text(20, 20, status);       // textos longos ("Sem internet") em fonte normal
    ip_str(ip, sizeof ip);
    text(20, 35, ip);
    xSemaphoreTake(g_stats_mu, portMAX_DELAY);
    uint32_t q = g_stats.day_queries(), bl = g_stats.day_blocked();
    xSemaphoreGive(g_stats_mu);
    hline(0, 127, 48);
    icon(0, 54, ICON_BLOCK);
    char pct[8];
    snprintf(pct, sizeof pct, "%u%%", (unsigned)percent(bl, q));
    int px = 128 - text_width(pct);
    snprintf(l, sizeof l, "%u bloqueados", (unsigned)bl);
    if (11 + text_width(l) > px - 4) snprintf(l, sizeof l, "%u bloq", (unsigned)bl);   // não encosta no %
    text(11, 55, l);
    text(px, 55, pct);
}

// Gráfico das últimas 24 h: barra vazada = consultas, parte cheia = bloqueadas.
static void screen_chart() {
    uint32_t qv[Stats::HOURS], bv[Stats::HOURS];
    xSemaphoreTake(g_stats_mu, portMAX_DELAY);
    const HourBucket* hb = g_stats.hours();
    for (int i = 0; i < Stats::HOURS; i++) { qv[i] = hb[i].q; bv[i] = hb[i].b; }
    uint32_t q = g_stats.day_queries(), bl = g_stats.day_blocked(), qps = g_stats.qps();
    xSemaphoreGive(g_stats_mu);
    char a[24];
    text(0, 0, "Ultimas 24 h");
    snprintf(a, sizeof a, "%u%% bloq", (unsigned)percent(bl, q));
    text(128 - text_width(a), 0, a);
    hline(0, 127, 10);
    constexpr int TOP = 13, H = 38, BASE = TOP + H;   // área do gráfico: y 13..50
    uint8_t hq[Stats::HOURS], hbk[Stats::HOURS];
    bar_heights(qv, Stats::HOURS, H, hq);
    uint32_t mx = 0;
    for (int i = 0; i < Stats::HOURS; i++) if (qv[i] > mx) mx = qv[i];
    bar_heights_scaled(bv, Stats::HOURS, H, mx, hbk);
    for (int i = 0; i < Stats::HOURS; i++) {
        int x = 4 + i * 5;
        if (hq[i]) {
            int top = BASE - hq[i];
            hline(x, x + 3, top);
            vline(x, top, BASE - 1);
            vline(x + 3, top, BASE - 1);
        }
        if (hbk[i]) fill_rect(x, BASE - hbk[i], 4, hbk[i]);
    }
    hline(0, 127, BASE);
    snprintf(a, sizeof a, "%u consultas", (unsigned)q);
    text(0, 56, a);
    snprintf(a, sizeof a, "%u/s", (unsigned)qps);
    text(128 - text_width(a), 56, a);
}

static void screen_last_blocked() {
    char name[96];
    xSemaphoreTake(g_stats_mu, portMAX_DELAY);
    snprintf(name, sizeof name, "%s", g_stats.last_blocked());
    xSemaphoreGive(g_stats_mu);
    header("Ultimo bloqueado");
    icon(119, 0, ICON_BLOCK);
    if (!name[0]) { center(30, "nenhum ainda"); return; }
    // até 3 linhas de 21 caracteres; se passar, rola
    size_t len = strlen(name), per = 21;
    size_t offset = 0;
    if (len > per * 3) offset = ((ms() / 400) % (len - per * 3 + 6));
    if (offset > len - per * 3) offset = len - per * 3;
    for (int line = 0; line < 3 && offset + line * per < len; line++) {
        char part[22];
        snprintf(part, sizeof part, "%.*s", (int)per, name + offset + line * per);
        text(0, 18 + line * 12, part);
    }
}

static void screen_system() {
    char l[32], ip[20];
    header("Sistema");
    ip_str(ip, sizeof ip);
    snprintf(l, sizeof l, "IP %s", ip); text(0, 14, l);
    uint32_t up = uptime_s();
    snprintf(l, sizeof l, "Ligado %ud %02uh%02um", (unsigned)(up / 86400), (unsigned)(up / 3600 % 24), (unsigned)(up / 60 % 60));
    text(0, 24, l);
    snprintf(l, sizeof l, "Memoria %u KB", (unsigned)(esp_get_free_heap_size() / 1024)); text(0, 34, l);
    snprintf(l, sizeof l, "Versao %s", ESPHOLE_VERSION); text(0, 44, l);
    DnsHealth h = dns_health();
    snprintf(l, sizeof l, "Upstream %s", h.upstream_ok ? "ok" : "FORA"); text(0, 54, l);
}

static void screen_setup() {
    header("Configurar Wi-Fi");
    text(0, 16, "Conecte na rede:");
    text(0, 26, SETUP_SSID);
    char l[40];
    snprintf(l, sizeof l, "Senha: %s", g_cfg.ap_pass);
    text(0, 38, l);
    text(0, 52, "Abra 192.168.4.1");
}

static esp_err_t render() {
    clear();
    uint32_t now = ms();
    if (s_countdown >= 0) {
        header("Resetar Wi-Fi");
        char n[4];
        snprintf(n, sizeof n, "%d", s_countdown);
        center(22, n, 3);
        center(54, "solte para cancelar");
    } else if ((int32_t)(s_toast_until - now) > 0) {
        center(28, s_toast, 1);
    } else if (net_setup_mode()) {
        screen_setup();
    } else if ((int32_t)(s_system_until - now) > 0) {
        screen_system();
    } else {
        if (now - s_screen_changed >= ROTATE_MS) { s_screen = (s_screen + 1) % 3; s_screen_changed = now; }
        switch (s_screen) {
            case 0: screen_main(); break;
            case 1: screen_chart(); break;
            default: screen_last_blocked(); break;
        }
    }
    return flush();
}

// Descanso: uma linha (status + bloqueios 24 h) e um ponto que pisca a cada 1 s —
// se o ponto parar, o firmware travou. O bloco troca de lugar a cada minuto.
static esp_err_t rest_render(uint32_t now) {
    char st[24], line[REST_LINE_MAX + 1];
    const char* status = status_text(st, sizeof st);
    xSemaphoreTake(g_stats_mu, portMAX_DELAY);
    uint32_t blocked = g_stats.day_blocked();
    xSemaphoreGive(g_stats_mu);
    size_t len = rest_line(line, sizeof line, status, blocked);
    RestPos p = rest_position(now / REST_MOVE_MS, rest_block_width(len), REST_CHAR_H - 1);
    clear();
    text(p.x, p.y, line);
    if ((now / 1000) % 2 == 0) {
        int dx = p.x + (int)len * REST_CHAR_W + REST_DOT_GAP - 1;   // -1: a fonte deixa 1 px de espaço
        for (int x = 0; x < REST_DOT_W; x++)
            for (int y = 0; y < REST_DOT_W; y++) pixel(dx + x, p.y + 2 + y);
    }
    return flush();
}

static bool bad_state() {
    DnsHealth h = dns_health();
    return net_setup_mode() || net_state() == NetState::Offline || (net_state() == NetState::Online && !h.upstream_ok);
}

static void oled_task(void*) {
    bool was_bad = false;
    while (true) {
        uint32_t now = ms();
        bool bad = bad_state();
        if (bad && !was_bad) oled_wake(30);      // evento importante acende o display
        was_bad = bad;
        bool awake = (now - s_last_activity < SLEEP_MS) || (int32_t)(s_wake_until - now) > 0 || s_countdown >= 0 ||
                     net_setup_mode();
        if (!s_link.should_try(now)) {   // display travado: espera o próximo intervalo de recuperação
            wait_or_poke(250);
            continue;
        }
        bool recovering = s_link.degraded();
        esp_err_t e = ESP_OK;
        if (recovering) {   // destrava o barramento (9 clocks + STOP) e reinicializa o SSD1306
            i2c_master_bus_reset(s_bus);
            e = display_init();
        }
        if (e == ESP_OK) {
            if (awake) { e = set_rest(false); if (e == ESP_OK) e = render(); }
            else { e = set_rest(true); if (e == ESP_OK) e = rest_render(now); }   // nunca apaga: tela preta parece ESP morto
        }
        if (e == ESP_OK) {
            if (recovering) ESP_LOGI(TAG, "display recuperado apos %u tentativa(s)", (unsigned)s_link.recoveries());
            s_link.ok();
        } else if (s_link.fail(now)) {
            ESP_LOGW(TAG, "display sem resposta no I2C (%s); tentando recuperar", esp_err_to_name(e));
        }
        wait_or_poke(awake ? 250 : 1000);
    }
}

bool oled_start() {
    i2c_master_bus_config_t bc = {};
    bc.i2c_port = I2C_NUM_0;
    bc.sda_io_num = GPIO_NUM_21;
    bc.scl_io_num = GPIO_NUM_22;
    bc.clk_source = I2C_CLK_SRC_DEFAULT;
    bc.glitch_ignore_cnt = 7;
    bc.flags.enable_internal_pullup = true;
    if (i2c_new_master_bus(&bc, &s_bus) != ESP_OK) return false;
    // Só o OLED usa I²C. O driver loga cada erro (milhares por minuto com o barramento ruim),
    // enchendo a serial e a stack desta tarefa; quem relata problemas é o LinkHealth abaixo.
    esp_log_level_set("i2c.master", ESP_LOG_NONE);
    // O barramento pode vir travado de um reset no meio de uma escrita: destrava e tenta 3 vezes.
    bool found = false;
    for (int i = 0; i < 3 && !found; i++) {
        if (i) { i2c_master_bus_reset(s_bus); vTaskDelay(pdMS_TO_TICKS(20)); }
        found = i2c_master_probe(s_bus, 0x3C, 50) == ESP_OK;
    }
    if (!found) {
        ESP_LOGW(TAG, "oled: ausente");
        i2c_del_master_bus(s_bus);
        s_bus = nullptr;
        return false;
    }
    i2c_device_config_t dc = {};
    dc.dev_addr_length = I2C_ADDR_BIT_LEN_7;
    dc.device_address = 0x3C;
    dc.scl_speed_hz = 100000;   // 100 kHz: tolera fios longos de protoboard
    if (i2c_master_bus_add_device(s_bus, &dc, &s_dev) != ESP_OK) return false;
    clear();
    center(20, "ESP Hole", 2);
    center(44, "iniciando...");
    esp_err_t e = display_init();
    if (e == ESP_OK) e = flush();
    // Mesmo com falha a tarefa sobe: ela mesma recupera o display em seguida.
    if (e != ESP_OK)
        for (uint32_t i = 0; i < LinkHealth::FAILS_TO_RECOVER; i++) s_link.fail(ms());   // já começa recuperando
    s_last_activity = s_screen_changed = ms();
    // 4096: folga para o caminho de erro do driver de I²C (em 3072 sobravam < 900 bytes).
    xTaskCreatePinnedToCore(oled_task, "oled", 4096, nullptr, 3, &s_task, 0);
    if (e == ESP_OK) ESP_LOGI(TAG, "oled: ok");
    else ESP_LOGW(TAG, "oled: encontrado, mas sem resposta (%s); recuperando em segundo plano", esp_err_to_name(e));
    return true;
}

void oled_wake(uint32_t seconds) {
    uint32_t now = ms();
    if (seconds) s_wake_until = now + seconds * 1000;
    else s_last_activity = now;
    poke();
}
TaskHandle_t oled_task_handle() { return s_task; }
bool oled_is_on() { return s_on && !s_rest; }   // no descanso, o 1º clique só acorda
void oled_next_screen() { s_last_activity = ms(); s_screen = (s_screen + 1) % 3; s_screen_changed = ms(); s_system_until = 0; poke(); }
void oled_show_system() { s_last_activity = ms(); s_system_until = ms() + 10000; poke(); }
void oled_countdown(int seconds) { s_last_activity = ms(); s_countdown = seconds; poke(); }
void oled_toast(const char* msg) {
    snprintf(s_toast, sizeof s_toast, "%s", msg);
    s_last_activity = ms();
    s_toast_until = ms() + 2000;
    poke();
}
