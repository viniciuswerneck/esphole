#include <cstdio>
#include "esp_log.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "nvs_flash.h"
#include "config.h"
#include "storage.h"
#include "net.h"

#define ESPHOLE_VERSION "2.0.0"
static const char* TAG = "main";

static Config g_cfg;
static BloomView g_bloom;

static void bloom_benchmark() {
    if (!g_bloom.valid()) return;
    char name[32];
    int64_t t0 = esp_timer_get_time();
    int hits = 0;
    for (int i = 0; i < 10000; i++) {
        int n = snprintf(name, sizeof name, "host%d.exemplo.com", i);
        hits += g_bloom.contains(name, n);
    }
    int64_t dt = esp_timer_get_time() - t0;
    ESP_LOGI(TAG, "bloom: 10000 consultas em %lld us (%.2f us cada, %d positivos)", dt, dt / 10000.0, hits);
}

extern "C" void app_main(void) {
    ESP_LOGI(TAG, "ESP Hole v2 %s | heap livre %u", ESPHOLE_VERSION, (unsigned)esp_get_free_heap_size());
    esp_err_t err = nvs_flash_init();
    if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        nvs_flash_erase();
        nvs_flash_init();
    }
    bool combo = net_check_reset_combo();
    config_load(g_cfg);
    if (storage_bloom_map(g_bloom))
        ESP_LOGI(TAG, "bloom: %u dominios, k=%u, m=%u bits", (unsigned)g_bloom.header().count, g_bloom.header().k,
                 (unsigned)g_bloom.header().m_bits);
    else
        ESP_LOGW(TAG, "bloom: ausente/invalido — funcionando so como repassador");
    bloom_benchmark();
    net_start(g_cfg, combo);
    ESP_LOGI(TAG, "pronto | heap livre %u", (unsigned)esp_get_free_heap_size());
}
