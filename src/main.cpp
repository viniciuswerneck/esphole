#include <cstdio>
#include "esp_log.h"
#include "esp_system.h"
#include "esp_partition.h"

#define ESPHOLE_VERSION "2.0.0"
static const char* TAG = "main";

extern "C" void app_main(void) {
    ESP_LOGI(TAG, "ESP Hole v2 %s | heap livre %u", ESPHOLE_VERSION, (unsigned)esp_get_free_heap_size());
    const esp_partition_t* b = esp_partition_find_first(ESP_PARTITION_TYPE_DATA, (esp_partition_subtype_t)0x40, "bloom");
    const esp_partition_t* l = esp_partition_find_first(ESP_PARTITION_TYPE_DATA, (esp_partition_subtype_t)0x41, "lists");
    ESP_LOGI(TAG, "particoes: bloom=%s (%u KB) lists=%s", b ? "ok" : "AUSENTE", b ? (unsigned)(b->size / 1024) : 0, l ? "ok" : "AUSENTE");
}
