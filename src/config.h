#pragma once
#include <cstdint>

struct Config {
    char ssid[33];
    char pass[65];
    bool static_ip;
    uint32_t ip, mask, gw;     // ordem de rede (como lwIP)
    uint32_t upstream[2];
    char admin_pass[33];       // vazio = usa ap_pass
    char ap_pass[33];
    uint32_t cache_kb;
};

void config_defaults(Config& c);
bool config_load(Config& c);           // padrões + o que houver na NVS
bool config_save(const Config& c);
void config_erase_wifi();
const char* config_admin_password(const Config& c);
uint32_t ip4(uint8_t a, uint8_t b, uint8_t c, uint8_t d);
