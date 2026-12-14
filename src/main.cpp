#include <cstdio>
#include <cstring>
#include <ctime>
#include "esp_log.h"
#include "esp_system.h"
#include "esp_task_wdt.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include "nvs_flash.h"
#include "esp_ota_ops.h"
#include "app.h"
#include "config.h"
#include "dns_server.h"
#include "net.h"
#include "oled.h"
#include "buttons.h"
#include "web.h"
#include "storage.h"
#include "metrics.h"
#include "sdcard.h"
#include "reset_reason.h"

static const char* TAG = "main";

Config g_cfg;
Stats g_stats;
DeviceTable g_devices;
SemaphoreHandle_t g_stats_mu;
static BloomView g_bloom;
static QueueHandle_t g_stats_q;
static TaskHandle_t s_stats_task = nullptr;

uint32_t uptime_s() { return (uint32_t)(esp_timer_get_time() / 1000000); }
uint32_t now_unix_or_uptime() { return net_time_valid() ? (uint32_t)time(nullptr) : uptime_s(); }
uint32_t device_day(uint32_t now) { return local_day(now); }

void app_save_stats() {
    xSemaphoreTake(g_stats_mu, portMAX_DELAY);
    bool ok = storage_stats_save(g_stats);
    bool dev_ok = storage_devices_save(g_devices);
    xSemaphoreGive(g_stats_mu);
    ESP_LOGI(TAG, "estatisticas %s, aparelhos %s", ok ? "salvas" : "NAO salvas", dev_ok ? "salvos" : "NAO salvos");
}

void app_restart() {
    app_save_stats();
    vTaskDelay(pdMS_TO_TICKS(200));
    esp_restart();
}

TaskHandle_t stats_task_handle() { return s_stats_task; }

static void log_metrics() {
    MetricsSnapshot m = g_metrics.snapshot();
    // Duas linhas para não estourar a stack de 4096 da tarefa de stats com uma única formatação longa.
    ESP_LOGI(TAG, "metricas: q=%u blk=%u cache=%u fwd=%u fail=%u rewr=%u setup=%u | drop parse=%u pend=%u statsq=%u",
             (unsigned)m.queries, (unsigned)m.blocked, (unsigned)m.cached, (unsigned)m.forwarded, (unsigned)m.failed,
             (unsigned)m.rewritten, (unsigned)m.setup, (unsigned)m.drop_parse, (unsigned)m.drop_pending,
             (unsigned)m.drop_statsq);
    ESP_LOGI(TAG, "metricas: sock_cli=%u sock_up=%u send_err=%u timeouts=%u peak=%u | lat p50=%u p95=%u p99=%u ms | "
                  "heap=%u min=%u | stack_free_bytes dns=%u stats=%u oled=%u",
             (unsigned)m.drop_socket_client, (unsigned)m.drop_socket_upstream, (unsigned)m.send_errors,
             (unsigned)m.upstream_timeouts,
             (unsigned)m.pending_peak, (unsigned)m.p50_ms, (unsigned)m.p95_ms, (unsigned)m.p99_ms,
             (unsigned)esp_get_free_heap_size(), (unsigned)esp_get_minimum_free_heap_size(),
             task_stack_wm(dns_task_handle()), task_stack_wm(s_stats_task), task_stack_wm(oled_task_handle()));
}

// Conta uma consulta nas estatísticas e no aparelho de origem. A busca do MAC passa pela tarefa
// do lwIP, por isso fica fora do mutex; só esta tarefa escreve em g_devices, então ler sem ele é seguro.
static void record_event(const QueryEvent& e) {
    uint8_t mac[6];
    // Portal de configuração fica de fora. Sem a hora certa (NTP), não conta por aparelho: o relógio
    // seria o uptime, que zeraria as contagens de hoje restauradas e misturaria horários.
    bool counted = e.client_ip && !net_is_ap_client(e.client_ip) && net_time_valid() && e.unix_time > 1700000000u;
    bool looked = counted && g_devices.needs_mac(e.client_ip, e.unix_time);
    bool have = looked && net_mac_for_ip(e.client_ip, mac);
    xSemaphoreTake(g_stats_mu, portMAX_DELAY);
    g_stats.record(e);
    if (counted) {
        if (looked && !have) g_devices.mac_lookup_failed(e.client_ip, e.unix_time);
        g_devices.record(e.client_ip, have ? mac : nullptr, e.outcome == Outcome::Blocked, e.unix_time,
                         device_day(e.unix_time));
    }
    xSemaphoreGive(g_stats_mu);
}

// Núcleo 0: consome eventos do DNS, vira a hora e grava a cada 15 min.
static void stats_task(void*) {
    esp_task_wdt_add(nullptr);
    uint32_t last_save = uptime_s();
    bool app_valid = false;
    QueryEvent e;
    while (true) {
        esp_task_wdt_reset();
        bool got = xQueueReceive(g_stats_q, &e, pdMS_TO_TICKS(1000)) == pdTRUE;
        xSemaphoreTake(g_stats_mu, portMAX_DELAY);
        g_stats.tick_hour(now_unix_or_uptime() / 3600);
        xSemaphoreGive(g_stats_mu);
        if (got) {
            record_event(e);
            while (xQueueReceive(g_stats_q, &e, 0) == pdTRUE) record_event(e);
        }
        dns_set_setup_mode(net_setup_mode());
        net_poll();
        if (!app_valid && uptime_s() >= 60 && dns_health().alive) {   // 60 s vivo com DNS rodando
            esp_ota_mark_app_valid_cancel_rollback();
            app_valid = true;
        }
        if (uptime_s() - last_save >= 15 * 60) { app_save_stats(); last_save = uptime_s(); log_metrics(); }
    }
}

static void bloom_benchmark() {
    if (!g_bloom.valid()) return;
    static char names[1000][24];
    for (int i = 0; i < 1000; i++) snprintf(names[i], sizeof names[i], "host%d.exemplo.com", i);
    int64_t t0 = esp_timer_get_time();
    int hits = 0;
    for (int r = 0; r < 10; r++)
        for (int i = 0; i < 1000; i++) hits += g_bloom.contains(names[i], strlen(names[i]));
    unsigned dt = (unsigned)(esp_timer_get_time() - t0);
    ESP_LOGI(TAG, "bloom: 10000 checagens em %u us (%u.%u us cada, %d positivos)", dt, dt / 10000, (dt / 1000) % 10, hits);
}

extern "C" void app_main(void) {
    ESP_LOGI(TAG, "ESP Hole v2 %s | heap livre %u | ultimo reinicio: %s", ESPHOLE_VERSION,
             (unsigned)esp_get_free_heap_size(), reset_reason_text((int)esp_reset_reason()));
    esp_err_t err = nvs_flash_init();
    if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        nvs_flash_erase();
        nvs_flash_init();
    }
    bool combo = net_check_reset_combo();
    config_load(g_cfg);
    g_stats_mu = xSemaphoreCreateMutex();
    if (storage_stats_load(g_stats)) ESP_LOGI(TAG, "estatisticas restauradas: %u consultas", (unsigned)g_stats.total());
    if (storage_devices_load(g_devices)) ESP_LOGI(TAG, "aparelhos restaurados: %d", g_devices.size());

    if (storage_bloom_map(g_bloom))
        ESP_LOGI(TAG, "bloom: %u dominios, k=%u, m=%u bits", (unsigned)g_bloom.header().count, g_bloom.header().k,
                 (unsigned)g_bloom.header().m_bits);
    else
        ESP_LOGW(TAG, "bloom: ausente/invalido — funcionando so como repassador");
    bloom_benchmark();

    net_start(g_cfg, combo);
    g_stats_q = xQueueCreate(96, sizeof(QueryEvent));   // +50% de folga sem comprometer o heap (~39 KB livres)
    xTaskCreatePinnedToCore(stats_task, "stats", 4096, nullptr, 5, &s_stats_task, 0);
    dns_set_setup_mode(net_setup_mode());
    dns_start(g_cfg, &g_bloom, g_stats_q);
    oled_start();          // antes do web: o handle da task já existe quando /api/stats perguntar
    web_start(net_setup_mode(), &g_bloom);
    buttons_start();
    if (sdcard_start()) {
        SdStatus sd = sdcard_status();
        ESP_LOGI(TAG, "SD pronto | total=%llu MB livre=%llu MB",
                 (unsigned long long)(sd.total_bytes / (1024 * 1024)),
                 (unsigned long long)(sd.free_bytes / (1024 * 1024)));
    } else {
        ESP_LOGW(TAG, "SD nao montado (sem cartao ou fiaçao) — seguindo sem SD");
    }
    ESP_LOGI(TAG, "pronto | heap livre %u", (unsigned)esp_get_free_heap_size());
}
