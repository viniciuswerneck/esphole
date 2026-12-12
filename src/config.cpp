#include "config.h"
#include <cstring>
#include "nvs.h"
#include "nvs_flash.h"
#if __has_include("secrets.h")
#include "secrets.h"
#else
#include "secrets.example.h"
#endif

static const char* NS = "eh";

uint32_t ip4(uint8_t a, uint8_t b, uint8_t c, uint8_t d) {
    uint8_t v[4] = {a, b, c, d};
    uint32_t r;
    memcpy(&r, v, 4);
    return r;
}

void config_defaults(Config& c) {
    memset(&c, 0, sizeof c);
    c.static_ip = false;
    c.mask = ip4(255, 255, 255, 0);
    c.upstream[0] = ip4(94, 140, 14, 14);
    c.upstream[1] = ip4(1, 1, 1, 1);
    strncpy(c.ap_pass, ESPHOLE_DEFAULT_AP_PASS, sizeof c.ap_pass - 1);
    c.cache_kb = 96;
}

static void get_str(nvs_handle_t h, const char* key, char* out, size_t cap) {
    size_t len = cap;
    if (nvs_get_str(h, key, out, &len) != ESP_OK) return;
    out[cap - 1] = 0;
}

bool config_load(Config& c) {
    config_defaults(c);
    nvs_handle_t h;
    if (nvs_open(NS, NVS_READONLY, &h) != ESP_OK) return false;
    get_str(h, "ssid", c.ssid, sizeof c.ssid);
    get_str(h, "pass", c.pass, sizeof c.pass);
    get_str(h, "apw", c.admin_pass, sizeof c.admin_pass);
    get_str(h, "app", c.ap_pass, sizeof c.ap_pass);
    uint8_t sip = 0;
    if (nvs_get_u8(h, "sip", &sip) == ESP_OK) c.static_ip = sip;
    nvs_get_u32(h, "ip", &c.ip);
    nvs_get_u32(h, "mask", &c.mask);
    nvs_get_u32(h, "gw", &c.gw);
    nvs_get_u32(h, "up0", &c.upstream[0]);
    nvs_get_u32(h, "up1", &c.upstream[1]);
    nvs_get_u32(h, "ckb", &c.cache_kb);
    if (c.cache_kb < 16 || c.cache_kb > 128) c.cache_kb = 96;
    if (strlen(c.ap_pass) < 8) strncpy(c.ap_pass, ESPHOLE_DEFAULT_AP_PASS, sizeof c.ap_pass - 1);
    nvs_close(h);
    return true;
}

bool config_save(const Config& c) {
    nvs_handle_t h;
    if (nvs_open(NS, NVS_READWRITE, &h) != ESP_OK) return false;
    bool ok = nvs_set_str(h, "ssid", c.ssid) == ESP_OK && nvs_set_str(h, "pass", c.pass) == ESP_OK &&
              nvs_set_str(h, "apw", c.admin_pass) == ESP_OK && nvs_set_str(h, "app", c.ap_pass) == ESP_OK &&
              nvs_set_u8(h, "sip", c.static_ip ? 1 : 0) == ESP_OK && nvs_set_u32(h, "ip", c.ip) == ESP_OK &&
              nvs_set_u32(h, "mask", c.mask) == ESP_OK && nvs_set_u32(h, "gw", c.gw) == ESP_OK &&
              nvs_set_u32(h, "up0", c.upstream[0]) == ESP_OK && nvs_set_u32(h, "up1", c.upstream[1]) == ESP_OK &&
              nvs_set_u32(h, "ckb", c.cache_kb) == ESP_OK && nvs_commit(h) == ESP_OK;
    nvs_close(h);
    return ok;
}

void config_erase_wifi() {
    nvs_handle_t h;
    if (nvs_open(NS, NVS_READWRITE, &h) != ESP_OK) return;
    nvs_erase_key(h, "ssid");
    nvs_erase_key(h, "pass");
    nvs_commit(h);
    nvs_close(h);
}

const char* config_admin_password(const Config& c) { return c.admin_pass[0] ? c.admin_pass : c.ap_pass; }
