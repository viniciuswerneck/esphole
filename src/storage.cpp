#include "storage.h"
#include <cstdlib>
#include <cstring>
#include "esp_log.h"
#include "esp_partition.h"
#include "nvs.h"

static const char* TAG = "storage";
static const esp_partition_t* bloom_part() {
    return esp_partition_find_first(ESP_PARTITION_TYPE_DATA, (esp_partition_subtype_t)0x40, "bloom");
}
static const esp_partition_t* lists_part() {
    return esp_partition_find_first(ESP_PARTITION_TYPE_DATA, (esp_partition_subtype_t)0x41, "lists");
}

static esp_partition_mmap_handle_t s_map = 0;
static bool s_mapped = false;

bool storage_bloom_map(BloomView& out) {
    storage_bloom_unmap();
    const esp_partition_t* p = bloom_part();
    if (!p) { out.attach(nullptr, 0); return false; }
    const void* ptr = nullptr;
    esp_err_t err = esp_partition_mmap(p, 0, p->size, ESP_PARTITION_MMAP_DATA, &ptr, &s_map);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "mmap do bloom falhou: %s", esp_err_to_name(err));
        out.attach(nullptr, 0);
        return false;
    }
    s_mapped = true;
    return out.attach((const uint8_t*)ptr, p->size);
}

void storage_bloom_unmap() {
    if (s_mapped) { esp_partition_munmap(s_map); s_mapped = false; }
}

// ---- gravação em fluxo ----
static struct {
    bool active;
    size_t total, pos, erased_to;
    uint8_t header[sizeof(BloomHeader)];
} w;

bool storage_bloom_begin_write(size_t total_len) {
    const esp_partition_t* p = bloom_part();
    if (!p || total_len < sizeof(BloomHeader) + 8 || total_len > p->size) return false;
    memset(&w, 0, sizeof w);
    w.active = true;
    w.total = total_len;
    return true;
}

static bool ensure_erased(const esp_partition_t* p, size_t end) {
    while (w.erased_to < end) {
        if (esp_partition_erase_range(p, w.erased_to, 4096) != ESP_OK) return false;
        w.erased_to += 4096;
    }
    return true;
}

bool storage_bloom_write(const uint8_t* data, size_t len) {
    const esp_partition_t* p = bloom_part();
    if (!w.active || !p || w.pos + len > w.total) return false;
    while (len && w.pos < sizeof(BloomHeader)) {          // cabeçalho fica na RAM até o fim
        w.header[w.pos++] = *data++;
        len--;
    }
    if (!len) return true;
    if (!ensure_erased(p, w.pos + len)) return false;
    if (esp_partition_write(p, w.pos, data, len) != ESP_OK) return false;
    w.pos += len;
    return true;
}

bool storage_bloom_end_write() {
    const esp_partition_t* p = bloom_part();
    if (!w.active || !p || w.pos != w.total) { storage_bloom_abort(); return false; }
    if (!ensure_erased(p, sizeof(BloomHeader))) return false;
    bool ok = esp_partition_write(p, 0, w.header, sizeof w.header) == ESP_OK;
    w.active = false;
    return ok;
}

void storage_bloom_abort() { w.active = false; }

// ---- listas manuais: [u32 tamanho][texto] ----
bool storage_lists_load(char* buf, size_t cap, size_t* len) {
    *len = 0;
    const esp_partition_t* p = lists_part();
    uint32_t n = 0;
    if (!p || esp_partition_read(p, 0, &n, 4) != ESP_OK) return false;
    if (n == 0xFFFFFFFF || n == 0) { if (cap) buf[0] = 0; return true; }   // partição vazia
    if (n > LISTS_MAX || n + 1 > cap) return false;
    if (esp_partition_read(p, 4, buf, n) != ESP_OK) return false;
    buf[n] = 0;
    *len = n;
    return true;
}

bool storage_lists_save(const char* text, size_t len) {
    const esp_partition_t* p = lists_part();
    if (!p || len > LISTS_MAX) return false;
    size_t need = (4 + len + 4095) & ~(size_t)4095;
    if (esp_partition_erase_range(p, 0, need) != ESP_OK) return false;
    uint32_t n = (uint32_t)len;
    return esp_partition_write(p, 0, &n, 4) == ESP_OK && (len == 0 || esp_partition_write(p, 4, text, len) == ESP_OK);
}

static esp_partition_mmap_handle_t s_lmap;
static bool s_lmapped = false;
bool storage_lists_map(const char** text, size_t* len) {
    *text = nullptr; *len = 0;
    const esp_partition_t* p = lists_part();
    const void* ptr;
    if (!p || esp_partition_mmap(p, 0, p->size, ESP_PARTITION_MMAP_DATA, &ptr, &s_lmap) != ESP_OK) return false;
    s_lmapped = true;
    uint32_t n;
    memcpy(&n, ptr, 4);
    if (n == 0xFFFFFFFF) n = 0;
    if (n > LISTS_MAX) { storage_lists_unmap(); return false; }
    *text = (const char*)ptr + 4;
    *len = n;
    return true;
}
void storage_lists_unmap() { if (s_lmapped) { esp_partition_munmap(s_lmap); s_lmapped = false; } }

// ---- estatísticas na NVS ----
bool storage_stats_save(const Stats& s) {
    size_t n = Stats::saved_size();
    uint8_t* buf = (uint8_t*)malloc(n);
    if (!buf) return false;
    bool ok = false;
    if (s.save(buf, n) == n) {
        nvs_handle_t h;
        if (nvs_open("eh", NVS_READWRITE, &h) == ESP_OK) {
            ok = nvs_set_blob(h, "stats", buf, n) == ESP_OK && nvs_commit(h) == ESP_OK;
            nvs_close(h);
        }
    }
    free(buf);
    return ok;
}

bool storage_stats_load(Stats& s) {
    size_t n = Stats::saved_size();
    uint8_t* buf = (uint8_t*)malloc(n);
    if (!buf) return false;
    bool ok = false;
    nvs_handle_t h;
    if (nvs_open("eh", NVS_READONLY, &h) == ESP_OK) {
        size_t len = n;
        ok = nvs_get_blob(h, "stats", buf, &len) == ESP_OK && s.load(buf, len);
        nvs_close(h);
    }
    free(buf);
    return ok;
}

// ---- aparelhos na NVS ----
bool storage_devices_save(const DeviceTable& t) {
    size_t n = DeviceTable::saved_size();
    uint8_t* buf = (uint8_t*)malloc(n);
    if (!buf) return false;
    bool ok = false;
    if (t.save(buf, n) == n) {
        nvs_handle_t h;
        if (nvs_open("eh", NVS_READWRITE, &h) == ESP_OK) {
            ok = nvs_set_blob(h, "devices", buf, n) == ESP_OK && nvs_commit(h) == ESP_OK;
            nvs_close(h);
        }
    }
    free(buf);
    return ok;
}

bool storage_devices_load(DeviceTable& t) {
    size_t n = DeviceTable::saved_size();
    uint8_t* buf = (uint8_t*)malloc(n);
    if (!buf) return false;
    bool ok = false;
    nvs_handle_t h;
    if (nvs_open("eh", NVS_READONLY, &h) == ESP_OK) {
        size_t len = n;
        ok = nvs_get_blob(h, "devices", buf, &len) == ESP_OK && t.load(buf, len);
        nvs_close(h);
    }
    free(buf);
    return ok;
}

bool storage_device_name_get(const uint8_t mac[6], char* out, size_t cap) {
    out[0] = 0;
    char key[13];
    mac_to_hex(mac, key);
    nvs_handle_t h;
    if (nvs_open("devnames", NVS_READONLY, &h) != ESP_OK) return false;
    size_t len = cap;
    bool ok = nvs_get_str(h, key, out, &len) == ESP_OK;
    nvs_close(h);
    if (!ok) out[0] = 0;
    return ok;
}

bool storage_device_name_set(const uint8_t mac[6], const char* name) {
    char key[13];
    mac_to_hex(mac, key);
    nvs_handle_t h;
    if (nvs_open("devnames", NVS_READWRITE, &h) != ESP_OK) return false;
    esp_err_t e = name[0] ? nvs_set_str(h, key, name) : nvs_erase_key(h, key);
    bool ok = (e == ESP_OK || e == ESP_ERR_NVS_NOT_FOUND) && nvs_commit(h) == ESP_OK;
    nvs_close(h);
    return ok;
}
