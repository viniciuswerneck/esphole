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
#include "carousel.h"
#include "dns_server.h"
#include "oled_gfx.h"
#include "reset_reason.h"
#include "screens.h"
#include "net.h"
#include "rest_screen.h"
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
static volatile uint32_t s_last_activity, s_wake_until, s_system_until, s_toast_until;
static volatile int s_countdown = -1;
static Carousel s_car;                  // só a tarefa do OLED mexe; o clique pede a troca por s_next_req
static volatile bool s_next_req = false;
static constexpr int SCREENS = 3;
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

// ---------- dados das telas (o desenho fica em lib/core/screens) ----------

static const char* status_text(char* buf, size_t cap) {   // usado no modo descanso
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

static void screen_status(Canvas& c) {
    char ip[20], detail[24];
    StatusModel m = {StatusKind::Ok, "Ativo", ip, net_rssi(), 0, 0};
    ip_str(ip, sizeof ip);
    DnsHealth h = dns_health();
    NetState st = net_state();
    uint32_t p = dns_pause_remaining();
    if (st == NetState::Connecting) m = {StatusKind::Wait, "Aguarde", "conectando Wi-Fi", 0, 0, 0};
    else if (st == NetState::Offline) m = {StatusKind::Warn, "Sem Wi-Fi", "reconectando...", 0, 0, 0};
    else if (!h.upstream_ok) m = {StatusKind::Warn, "Offline", "sem internet", m.rssi, 0, 0};
    else if (p) {
        snprintf(detail, sizeof detail, "volta em %um%02us", (unsigned)(p / 60), (unsigned)(p % 60));
        m = {StatusKind::Paused, "Pausado", detail, m.rssi, 0, 0};
    } else if (!h.bloom_ok) m = {StatusKind::Warn, "Sem lista", "envie no painel", m.rssi, 0, 0};
    xSemaphoreTake(g_stats_mu, portMAX_DELAY);
    m.day_queries = g_stats.day_queries();
    m.day_blocked = g_stats.day_blocked();
    xSemaphoreGive(g_stats_mu);
    draw_status(c, m);
}

static void screen_chart(Canvas& c) {
    uint32_t qv[Stats::HOURS], bv[Stats::HOURS];
    ChartModel m = {qv, bv, Stats::HOURS, 0, 0, 0};
    xSemaphoreTake(g_stats_mu, portMAX_DELAY);
    const HourBucket* hb = g_stats.hours();
    for (int i = 0; i < Stats::HOURS; i++) { qv[i] = hb[i].q; bv[i] = hb[i].b; }
    m.day_queries = g_stats.day_queries();
    m.day_blocked = g_stats.day_blocked();
    m.qps = g_stats.qps();
    xSemaphoreGive(g_stats_mu);
    draw_chart(c, m);
}

static void screen_last_blocked(Canvas& c) {
    static char name[256];   // static: fora da stack da tarefa
    xSemaphoreTake(g_stats_mu, portMAX_DELAY);
    snprintf(name, sizeof name, "%s", g_stats.last_blocked());
    uint32_t bl = g_stats.day_blocked();
    xSemaphoreGive(g_stats_mu);
    draw_last_blocked(c, name, bl, ms());
}

static void screen_system(Canvas& c) {
    char ip[20];
    ip_str(ip, sizeof ip);
    SystemModel m = {ip, uptime_s(), (uint32_t)(esp_get_free_heap_size() / 1024), net_rssi(), ESPHOLE_VERSION,
                     reset_reason_short((int)esp_reset_reason())};
    draw_system(c, m);
}

static esp_err_t render() {
    Canvas c(fb);
    uint32_t now = ms();
    if (s_countdown >= 0) draw_countdown(c, s_countdown);
    else if ((int32_t)(s_toast_until - now) > 0) draw_toast(c, s_toast);
    else if (net_setup_mode()) draw_setup(c, SETUP_SSID, g_cfg.ap_pass);
    else if ((int32_t)(s_system_until - now) > 0) screen_system(c);
    else {
        switch (s_car.screen) {
            case 0: screen_status(c); break;
            case 1: screen_chart(c); break;
            default: screen_last_blocked(c); break;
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
    Canvas c(fb);
    c.text(p.x, p.y, line);
    if ((now / 1000) % 2 == 0) {
        int dx = p.x + (int)len * REST_CHAR_W + REST_DOT_GAP - 1;   // -1: a fonte deixa 1 px de espaço
        c.fill_rect(dx, p.y + 2, REST_DOT_W, REST_DOT_W);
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
        if (s_next_req) { s_next_req = false; carousel_next(s_car, now, SCREENS); }
        // Pausa ou reativação (painel, botão ou fim automático): vai para a tela de status e acende.
        if (carousel_tick(s_car, now, dns_pause_remaining() > 0, ROTATE_MS, SCREENS)) {
            s_system_until = 0;
            oled_wake(30);
        }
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
    {
        Canvas c(fb);
        draw_splash(c);
    }
    esp_err_t e = display_init();
    if (e == ESP_OK) e = flush();
    // Mesmo com falha a tarefa sobe: ela mesma recupera o display em seguida.
    if (e != ESP_OK)
        for (uint32_t i = 0; i < LinkHealth::FAILS_TO_RECOVER; i++) s_link.fail(ms());   // já começa recuperando
    s_last_activity = s_car.changed_ms = ms();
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
void oled_next_screen() { s_last_activity = ms(); s_next_req = true; s_system_until = 0; poke(); }
// Estado do bloqueio mudou (painel): acorda a tarefa já; ela troca para a tela de status no mesmo quadro.
void oled_pause_changed() { poke(); }
void oled_show_system() { s_last_activity = ms(); s_system_until = ms() + 10000; poke(); }
void oled_countdown(int seconds) { s_last_activity = ms(); s_countdown = seconds; poke(); }
void oled_toast(const char* msg) {
    snprintf(s_toast, sizeof s_toast, "%s", msg);
    s_last_activity = ms();
    s_toast_until = ms() + 2000;
    poke();
}

bool oled_snapshot(uint8_t* out1024, char* state, int cap) {
    if (!s_task) return false;
    memcpy(out1024, fb, 1024);
    snprintf(state, cap, "on=%d rest=%d screen=%d degraded=%d recoveries=%u", s_on ? 1 : 0, s_rest ? 1 : 0, (int)s_car.screen,
             s_link.degraded() ? 1 : 0, (unsigned)s_link.recoveries());
    return true;
}
