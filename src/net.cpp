#include "net.h"
#include "sdkconfig.h"
#include <cstdio>
#include <cstring>
#include <ctime>
#include "esp_event.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "esp_netif_ip_addr.h"
#include "esp_netif_sntp.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "esp_wifi.h"
#include "nvs.h"
#include "esp_netif_net_stack.h"
#include "lwip/etharp.h"
#include "lwip/priv/tcpip_priv.h"

static const char* TAG = "net";
static volatile NetState s_state = NetState::Connecting;
static volatile bool s_setup = false;
static volatile bool s_ever_online = false;
static volatile uint32_t s_ip = 0;
static esp_netif_t* s_sta = nullptr;
static esp_timer_handle_t s_reconnect = nullptr, s_fallback = nullptr, s_rst_clear = nullptr, s_setup_end = nullptr;
static uint32_t s_backoff_ms = 1000;
static bool s_sntp_started = false;
static Config s_cfg;
static volatile bool s_fallback_due = false;
#if CONFIG_LWIP_IPV6
static bool s_ip6_ll = false;   // link-local criado neste ciclo de conexão
#endif

// ---------- combo de resets (contador na NVS: a RAM RTC não sobrevive ao EN em todas as placas) ----------
static void set_rst_count(uint8_t v) {
    nvs_handle_t h;
    if (nvs_open("eh", NVS_READWRITE, &h) != ESP_OK) return;
    nvs_set_u8(h, "rstc", v);
    nvs_commit(h);
    nvs_close(h);
}

bool net_check_reset_combo() {
    esp_reset_reason_t r = esp_reset_reason();
    uint8_t count = 0;
    nvs_handle_t h;
    if (nvs_open("eh", NVS_READONLY, &h) == ESP_OK) { nvs_get_u8(h, "rstc", &count); nvs_close(h); }
    count = (r == ESP_RST_POWERON || r == ESP_RST_EXT) ? count + 1 : 0;
    if (count >= 3) { set_rst_count(0); ESP_LOGW(TAG, "3 resets rapidos: modo de configuracao"); return true; }
    set_rst_count(count);
    esp_timer_create_args_t a = {};
    a.callback = [](void*) { set_rst_count(0); };
    a.name = "rstclr";
    esp_timer_create(&a, &s_rst_clear);
    esp_timer_start_once(s_rst_clear, 5 * 1000 * 1000);
    return false;
}

// ---------- AP de configuração ----------
static void start_ap(bool keep_sta) {
    esp_netif_create_default_wifi_ap();
    wifi_config_t ap = {};
    strcpy((char*)ap.ap.ssid, SETUP_SSID);
    ap.ap.ssid_len = strlen(SETUP_SSID);
    strncpy((char*)ap.ap.password, s_cfg.ap_pass, sizeof ap.ap.password - 1);
    ap.ap.authmode = strlen(s_cfg.ap_pass) >= 8 ? WIFI_AUTH_WPA2_PSK : WIFI_AUTH_OPEN;
    ap.ap.channel = 1;
    ap.ap.max_connection = 4;
    esp_wifi_set_mode(keep_sta ? WIFI_MODE_APSTA : WIFI_MODE_AP);
    esp_wifi_set_config(WIFI_IF_AP, &ap);
    s_setup = true;
    if (!keep_sta) s_state = NetState::SetupAP;
    if (keep_sta && s_cfg.ssid[0]) {   // com rede salva, o portal fecha sozinho em 10 min (queda de energia não prende o ESP)
        esp_timer_create_args_t a = {};
        a.callback = [](void*) { ESP_LOGI(TAG, "fim do modo de configuracao"); esp_restart(); };
        a.name = "setupend";
        if (!s_setup_end) esp_timer_create(&a, &s_setup_end);
        esp_timer_start_once(s_setup_end, 10ULL * 60 * 1000 * 1000);
    }
    ESP_LOGW(TAG, "modo de configuracao: rede %s, http://192.168.4.1", SETUP_SSID);
}

// ---------- estação ----------
#if CONFIG_LWIP_IPV6
// O IDF não cria o link-local sozinho. Só dá para criar com o netif já "up",
// ou seja, a partir do GOT_IP (o connected ainda roda antes do esp_netif_up).
static void ensure_ip6_linklocal() {
    if (!s_sta || s_ip6_ll) return;
    esp_err_t e = esp_netif_create_ip6_linklocal(s_sta);
    s_ip6_ll = e == ESP_OK;
    if (e == ESP_OK) ESP_LOGI(TAG, "IPv6 link-local criado (DAD em andamento)");
    else ESP_LOGW(TAG, "IPv6 link-local falhou: %s", esp_err_to_name(e));
}
#endif

static void on_event(void*, esp_event_base_t base, int32_t id, void* data) {
    if (base == WIFI_EVENT && id == WIFI_EVENT_STA_START) {
        esp_wifi_connect();
    } else if (base == WIFI_EVENT && id == WIFI_EVENT_STA_DISCONNECTED) {
#if CONFIG_LWIP_IPV6
        s_ip6_ll = false;   // o disconnect invalida todos os endereços IPv6 do netif
#endif
        s_ip = 0;
        if (!s_setup) s_state = s_ever_online ? NetState::Offline : NetState::Connecting;
        esp_timer_stop(s_reconnect);
        esp_timer_start_once(s_reconnect, (uint64_t)s_backoff_ms * 1000);
        s_backoff_ms = s_backoff_ms * 2 > 30000 ? 30000 : s_backoff_ms * 2;
    } else if (base == IP_EVENT && id == IP_EVENT_STA_GOT_IP) {
        auto* ev = (ip_event_got_ip_t*)data;
        s_ip = ev->ip_info.ip.addr;
        s_backoff_ms = 1000;
        esp_wifi_set_ps(WIFI_PS_NONE);   // rádio sempre acordado: DNS precisa de latência baixa
        ESP_LOGI(TAG, "conectado: " IPSTR, IP2STR(&ev->ip_info.ip));
        s_ever_online = true;
        s_state = NetState::Online;
#if CONFIG_LWIP_IPV6
        ensure_ip6_linklocal();
#endif
        if (!s_sntp_started) {
            esp_sntp_config_t sc = ESP_NETIF_SNTP_DEFAULT_CONFIG("pool.ntp.org");
            esp_netif_sntp_init(&sc);
            s_sntp_started = true;
        }
#if CONFIG_LWIP_IPV6
    } else if (base == IP_EVENT && id == IP_EVENT_GOT_IP6) {
        auto* ev = (ip_event_got_ip6_t*)data;
        char b[48];
        snprintf(b, sizeof b, IPV6STR, IPV62STR(ev->ip6_info.ip));
        const uint8_t* raw = (const uint8_t*)&ev->ip6_info.ip.addr[0];
        bool ll = raw[0] == 0xfe && (raw[1] & 0xc0) == 0x80;
        ESP_LOGI(TAG, "IPv6 %s: %s", ll ? "link-local" : "global", b);
#endif
    }
}

static void apply_static_ip() {
    if (!s_cfg.static_ip || !s_cfg.ip) return;
    esp_netif_dhcpc_stop(s_sta);
    esp_netif_ip_info_t info = {};
    info.ip.addr = s_cfg.ip;
    info.netmask.addr = s_cfg.mask;
    info.gw.addr = s_cfg.gw;
    esp_netif_set_ip_info(s_sta, &info);
    esp_netif_dns_info_t dns = {};
    dns.ip.type = ESP_IPADDR_TYPE_V4;
    dns.ip.u_addr.ip4.addr = s_cfg.upstream[0];
    esp_netif_set_dns_info(s_sta, ESP_NETIF_DNS_MAIN, &dns);
}

void net_start(const Config& c, bool force_setup) {
    s_cfg = c;
    setenv("TZ", "<-03>3", 1);
    tzset();
    esp_netif_init();
    esp_event_loop_create_default();
    wifi_init_config_t wc = WIFI_INIT_CONFIG_DEFAULT();
    esp_wifi_init(&wc);
    esp_wifi_set_storage(WIFI_STORAGE_RAM);
    esp_event_handler_register(WIFI_EVENT, ESP_EVENT_ANY_ID, on_event, nullptr);
    esp_event_handler_register(IP_EVENT, IP_EVENT_STA_GOT_IP, on_event, nullptr);
#if CONFIG_LWIP_IPV6
    esp_event_handler_register(IP_EVENT, IP_EVENT_GOT_IP6, on_event, nullptr);
#endif

    esp_timer_create_args_t ra = {};
    ra.callback = [](void*) { esp_wifi_connect(); };
    ra.name = "reconn";
    esp_timer_create(&ra, &s_reconnect);

    if (!c.ssid[0]) {
        start_ap(false);
        esp_wifi_start();
        return;
    }
    s_sta = esp_netif_create_default_wifi_sta();
    esp_netif_set_hostname(s_sta, "esphole");
    apply_static_ip();
    wifi_config_t sta = {};
    strncpy((char*)sta.sta.ssid, c.ssid, sizeof sta.sta.ssid);
    strncpy((char*)sta.sta.password, c.pass, sizeof sta.sta.password);
    sta.sta.threshold.authmode = c.pass[0] ? WIFI_AUTH_WPA2_PSK : WIFI_AUTH_OPEN;
    esp_wifi_set_mode(WIFI_MODE_STA);
    esp_wifi_set_config(WIFI_IF_STA, &sta);
    esp_wifi_start();
    esp_wifi_set_ps(WIFI_PS_NONE);
    if (force_setup) { start_ap(true); return; }   // combo de resets: portal + rede salva continua servindo DNS

    // 2 min sem conectar desde o boot: abre o AP de configuração e continua tentando a rede salva.
    esp_timer_create_args_t fa = {};
    fa.callback = [](void*) { if (!s_ever_online) s_fallback_due = true; };
    fa.name = "fallback";
    esp_timer_create(&fa, &s_fallback);
    esp_timer_start_once(s_fallback, 120ULL * 1000 * 1000);
}

void net_poll() { if (s_fallback_due) { s_fallback_due = false; start_ap(true); } }
NetState net_state() { return s_state; }
bool net_setup_mode() { return s_setup; }
uint32_t net_ip() { return s_ip; }
bool net_ip6(char* out, size_t cap) {
    if (!out || !cap) return false;
    out[0] = 0;
#if CONFIG_LWIP_IPV6
    if (!s_sta) return false;
    esp_ip6_addr_t a;
    if (esp_netif_get_ip6_global(s_sta, &a) != ESP_OK &&
        esp_netif_get_ip6_linklocal(s_sta, &a) != ESP_OK) return false;
    snprintf(out, cap, IPV6STR, IPV62STR(a));
    return true;
#else
    (void)cap;
    return false;
#endif
}
bool net_time_valid() { return time(nullptr) > 1700000000; }
void net_enter_setup() { config_erase_wifi(); esp_restart(); }
// O core locking do lwIP está desligado: a tabela ARP só pode ser lida pela tarefa do lwIP.
struct MacCall { tcpip_api_call_data base; uint32_t ip; uint8_t* mac; bool ok; netif* nif; };
static err_t mac_call(tcpip_api_call_data* d) {
    MacCall* c = (MacCall*)d;
    ip4_addr_t ip;
    ip.addr = c->ip;
    eth_addr* eth = nullptr;
    const ip4_addr_t* found = nullptr;
    c->ok = etharp_find_addr(c->nif, &ip, &eth, &found) >= 0 && eth;
    if (c->ok) memcpy(c->mac, eth->addr, 6);
    return ERR_OK;
}
bool net_mac_for_ip(uint32_t ip, uint8_t mac[6]) {
    if (!s_sta || !ip) return false;
    MacCall c = {};
    c.ip = ip;
    c.mac = mac;
    c.nif = (netif*)esp_netif_get_netif_impl(s_sta);
    if (!c.nif) return false;
    tcpip_api_call(mac_call, &c.base);
    return c.ok;
}

bool net_is_ap_client(uint32_t ip) { const uint8_t* b = (const uint8_t*)&ip; return b[0] == 192 && b[1] == 168 && b[2] == 4; }
int net_rssi() {
    wifi_ap_record_t ap;
    return esp_wifi_sta_get_ap_info(&ap) == ESP_OK ? ap.rssi : 0;
}
