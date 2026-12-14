#pragma once
#include <cstddef>
#include <cstdint>
#include "config.h"

enum class NetState { Connecting, Online, Offline, SetupAP };

static constexpr const char* SETUP_SSID = "ESP-Hole-Setup";
bool net_check_reset_combo();          // chamar 1x no boot, depois da NVS: 3 resets em < 5 s
void net_start(const Config& c, bool force_setup);
NetState net_state();
bool net_setup_mode();                 // AP de configuração ativo (com ou sem STA)
uint32_t net_ip();                     // IP da estação (ordem de rede), 0 se sem IP
bool net_ip6(char* out, size_t cap);   // primeiro endereço IPv6 global ou link-local
bool net_time_valid();
void net_enter_setup();                // apaga o Wi‑Fi e reinicia em modo AP
int net_rssi();
void net_poll();                       // chamar periodicamente de uma tarefa (abre o AP de fallback)
bool net_is_ap_client(uint32_t ip);    // IP na rede 192.168.4.0/24 do portal
// MAC de um vizinho na rede do Wi-Fi (tabela ARP do lwIP). false se não estiver na tabela.
bool net_mac_for_ip(uint32_t ip, uint8_t mac[6]);
