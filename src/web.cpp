#include "web.h"
#include <cctype>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include "esp_http_server.h"
#include "esp_log.h"
#include "esp_ota_ops.h"
#include "esp_timer.h"
#include "esp_system.h"
#include "esp_wifi.h"
#include "esp_netif_ip_addr.h"
#include "mbedtls/base64.h"
#include "app.h"
#include "config.h"
#include "dns_server.h"
#include "lists.h"
#include "net.h"
#include "oled.h"
#include "storage.h"
#include "metrics.h"
#include "ratelimit.h"
#include "reset_reason.h"

// reset_reason.cpp usa os números do enum do IDF; trava aqui se um dia mudarem.
static_assert(ESP_RST_POWERON == 1 && ESP_RST_SW == 3 && ESP_RST_PANIC == 4 && ESP_RST_WDT == 7 && ESP_RST_BROWNOUT == 9,
              "esp_reset_reason_t mudou: revise lib/core/reset_reason.cpp");

static const char* TAG = "web";
extern const uint8_t index_gz_start[] asm("_binary_index_html_gz_start");
extern const uint8_t index_gz_end[] asm("_binary_index_html_gz_end");
static BloomView* s_bloom;
#include "lwip/sockets.h"
#define s_setup net_setup_mode()

static FailThrottle s_auth_throttle;   // httpd atende em uma tarefa só; estado estático é seguro
static uint32_t now_ms_web() { return (uint32_t)(esp_timer_get_time() / 1000); }

// Com CONFIG_LWIP_IPV6 o httpd escuta num socket PF_INET6: clientes IPv4 chegam como
// endereço mapeado (::ffff:a.b.c.d). Lê como sockaddr_storage e trata as duas famílias.
// Retorna o IPv4 (ordem de rede) ou 0 para cliente IPv6 puro; em *key6 (se pedido)
// devolve uma chave estável por cliente IPv6 puro, para o freio de senhas.
static uint32_t peer_ip(httpd_req_t* r, uint32_t* key6 = nullptr) {
    if (key6) *key6 = 0;
    sockaddr_storage ss = {};
    socklen_t l = sizeof ss;
    if (getpeername(httpd_req_to_sockfd(r), (sockaddr*)&ss, &l) != 0) return 0;
    if (ss.ss_family == AF_INET) return ((const sockaddr_in*)&ss)->sin_addr.s_addr;
#if CONFIG_LWIP_IPV6
    if (ss.ss_family == AF_INET6) {
        const uint8_t* b = (const uint8_t*)&((const sockaddr_in6*)&ss)->sin6_addr;
        static const uint8_t mapped[12] = {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0xff, 0xff};
        uint32_t v4;
        memcpy(&v4, b + 12, 4);
        if (memcmp(b, mapped, sizeof mapped) == 0) return v4;
        if (key6) {   // FNV-1a dos 16 bytes (colisão só faria dois clientes dividirem o freio)
            uint32_t h = 2166136261u;
            for (int i = 0; i < 16; i++) { h ^= b[i]; h *= 16777619u; }
            *key6 = h ? h : 1;
        }
    }
#endif
    return 0;
}
// Portal: só vale para quem está conectado na rede de configuração.
static bool setup_client(httpd_req_t* r) { return net_setup_mode() && net_is_ap_client(peer_ip(r)); }

// Host precisa ser um IP ou "esphole" (bloqueia DNS rebinding).
static bool host_ok(httpd_req_t* r) {
    char h[64];
    if (httpd_req_get_hdr_value_str(r, "Host", h, sizeof h) != ESP_OK) return true;
    if (strncmp(h, "esphole", 7) == 0) return true;
    for (const char* p = h; *p; p++) if (!((*p >= '0' && *p <= '9') || *p == '.' || *p == ':')) return false;
    return true;
}
// ---------- utilidades ----------
struct Buf {
    char* p; size_t len = 0, cap; bool truncated = false;
    explicit Buf(size_t c) : p((char*)malloc(c)), cap(c) { if (p) p[0] = 0; }
    ~Buf() { free(p); }
    void add(const char* fmt, ...) __attribute__((format(printf, 2, 3))) {
        if (!p || len >= cap) { truncated = true; return; }
        va_list ap; va_start(ap, fmt);
        int n = vsnprintf(p + len, cap - len, fmt, ap);
        va_end(ap);
        if (n < 0) { truncated = true; return; }
        if ((size_t)n >= cap - len) { len = cap - 1; truncated = true; }
        else len += (size_t)n;
    }
    void str(const char* s) { str_bounded(s, (size_t)-1); }
    // Texto já sanitizado que pode ter acentos: bytes UTF-8 vão como estão; o resto é escapado.
    void str_utf8(const char* s) {
        add("\"");
        for (; *s; s++) {
            unsigned char c = (unsigned char)*s;
            if (c == '"' || c == '\\') add("\\%c", c);
            else if (c < 0x20 || c == '<' || c == '>' || c == '&' || c == 0x7F) add("\\u%04x", c);
            else add("%c", c);
        }
        add("\"");
    }
    // String JSON escapada com teto de bytes de saída (nomes podem vir de pacotes hostis e expandir 6x).
    void str_bounded(const char* s, size_t max_out) {
        add("\"");
        size_t out = 0;
        for (; *s; s++) {
            unsigned char c = (unsigned char)*s;
            if (c == '"' || c == '\\') { if (out + 2 > max_out) break; add("\\%c", c); out += 2; }
            else if (c < 0x20 || c == '<' || c == '>' || c == '&' || c >= 0x7F) { if (out + 6 > max_out) break; add("\\u%04x", c); out += 6; }
            else { if (out + 1 > max_out) break; add("%c", c); out += 1; }
        }
        add("\"");
    }
};

static void ip_txt(uint32_t ip, char* out, size_t cap) {
    esp_ip4_addr_t a; a.addr = ip;
    snprintf(out, cap, IPSTR, IP2STR(&a));
}

static esp_err_t send_text(httpd_req_t* r, const char* status, const char* msg);

static esp_err_t send_json(httpd_req_t* r, Buf& b) {
    if (!b.p || b.truncated) return send_text(r, "500 Internal Server Error", "resposta grande demais");
    httpd_resp_set_type(r, "application/json");
    httpd_resp_set_hdr(r, "Cache-Control", "no-store");
    return httpd_resp_send(r, b.p, b.len);
}

static esp_err_t send_text(httpd_req_t* r, const char* status, const char* msg) {
    httpd_resp_set_status(r, status);
    httpd_resp_set_type(r, "text/plain; charset=utf-8");
    return httpd_resp_sendstr(r, msg);
}

static bool authorized(httpd_req_t* r) {
    uint32_t key6;
    uint32_t ip = peer_ip(r, &key6);
    if (!ip) ip = key6;   // IPv6 puro: chave própria em vez de dividir o "IP 0" com todos
    if (s_auth_throttle.blocked(ip, now_ms_web())) {
        send_text(r, "429 Too Many Requests", "muitas tentativas; aguarde 1 minuto");
        return false;
    }
    // Escrita exige o cabeçalho X-ESPHole (formulários de outros sites não conseguem mandar sem preflight).
    char x[4];
    if (!host_ok(r) || httpd_req_get_hdr_value_str(r, "X-ESPHole", x, sizeof x) != ESP_OK) {
        send_text(r, "403 Forbidden", "requisicao recusada (falta o cabecalho X-ESPHole)");
        return false;
    }
    char hdr[160];
    // Só conta como tentativa errada quando veio credencial: o navegador manda a primeira
    // requisição sem Authorization e só pede a senha depois do 401.
    bool sent = httpd_req_get_hdr_value_str(r, "Authorization", hdr, sizeof hdr) == ESP_OK;
    if (sent && strncmp(hdr, "Basic ", 6) == 0) {
        unsigned char dec[100];
        size_t n = 0;
        if (mbedtls_base64_decode(dec, sizeof dec - 1, &n, (const unsigned char*)hdr + 6, strlen(hdr + 6)) == 0) {
            dec[n] = 0;
            char want[64];
            snprintf(want, sizeof want, "admin:%s", config_admin_password(g_cfg));
            if (strlen(want) == n) {
                unsigned char diff = 0;   // comparação em tempo constante
                for (size_t i = 0; i < n; i++) diff |= dec[i] ^ (unsigned char)want[i];
                if (!diff) { s_auth_throttle.success(ip); return true; }
            }
        }
    }
    if (sent) s_auth_throttle.fail(ip, now_ms_web());
    httpd_resp_set_hdr(r, "WWW-Authenticate", "Basic realm=\"ESP Hole\"");
    send_text(r, "401 Unauthorized", "Senha necessaria");
    return false;
}

// Lê o corpo inteiro (até cap-1) e termina com 0. Retorna o tamanho ou -1.
static int read_body(httpd_req_t* r, char* buf, size_t cap) {
    if (r->content_len >= cap) return -1;
    size_t got = 0;
    while (got < r->content_len) {
        int n = httpd_req_recv(r, buf + got, r->content_len - got);
        if (n == HTTPD_SOCK_ERR_TIMEOUT) continue;
        if (n <= 0) return -1;
        got += n;
    }
    buf[got] = 0;
    return (int)got;
}

static bool s_form_too_long;   // marcado quando um campo não cabe no destino
static bool form_get(const char* body, const char* key, char* out, size_t cap) {
    out[0] = 0;
    char raw[200];
    esp_err_t e = httpd_query_key_value(body, key, raw, sizeof raw);
    if (e == ESP_ERR_HTTPD_RESULT_TRUNC) { s_form_too_long = true; return false; }
    if (e != ESP_OK) return false;
    char dec[200], *w = dec;   // decodifica %XX e +
    for (const char* s = raw; *s; s++) {
        if (*s == '+') *w++ = ' ';
        else if (*s == '%' && s[1] && s[2]) { char h[3] = {s[1], s[2], 0}; *w++ = (char)strtol(h, nullptr, 16); s += 2; }
        else *w++ = *s;
    }
    *w = 0;
    if ((size_t)(w - dec) >= cap) { s_form_too_long = true; return false; }
    memcpy(out, dec, (size_t)(w - dec) + 1);
    return true;
}

static void restart_later() {
    xTaskCreate([](void*) { vTaskDelay(pdMS_TO_TICKS(800)); app_restart(); }, "rst", 3072, nullptr, 5, nullptr);
}

// ---------- leitura ----------
static esp_err_t h_index(httpd_req_t* r) {
    httpd_resp_set_type(r, "text/html; charset=utf-8");
    httpd_resp_set_hdr(r, "Content-Encoding", "gzip");
    httpd_resp_set_hdr(r, "Cache-Control", "no-cache");
    return httpd_resp_send(r, (const char*)index_gz_start, index_gz_end - index_gz_start);
}

static esp_err_t h_stats(httpd_req_t* r) {
    Buf b(8192);
    DnsHealth h = dns_health();
    char ip[20], gw[20], mask[20], u0[20], u1[20], ip6[48] = "";
    ip_txt(net_ip(), ip, sizeof ip);
    net_ip6(ip6, sizeof ip6);
    b.add("{\"version\":\"%s\",\"uptime\":%u,\"heap\":%u,\"setup\":%s,\"ip\":\"%s\",\"ip6\":\"%s\",\"rssi\":%d,",
          ESPHOLE_VERSION, (unsigned)uptime_s(), (unsigned)esp_get_free_heap_size(),
          setup_client(r) ? "true" : "false", ip, ip6, net_rssi());
    b.add("\"upstream_ok\":%s,\"bloom_ok\":%s,\"bloom_count\":%u,\"paused\":%u,\"pending\":%d,\"drops\":%u,",
          h.upstream_ok ? "true" : "false", h.bloom_ok ? "true" : "false",
          h.bloom_ok && s_bloom ? (unsigned)s_bloom->header().count : 0u, (unsigned)dns_pause_remaining(), h.pending,
          (unsigned)h.drops);
    b.add("\"cache_entries\":%u,\"cache_kb\":%u,", (unsigned)h.cache_entries, (unsigned)h.cache_kb);
    MetricsSnapshot m = g_metrics.snapshot();
    b.add("\"metrics\":{\"queries\":%u,\"blocked\":%u,\"cached\":%u,\"forwarded\":%u,\"rewritten\":%u,\"failed\":%u,"
          "\"drop_parse\":%u,\"drop_pending\":%u,\"drop_statsq\":%u,\"drop_socket_client\":%u,"
          "\"drop_socket_upstream\":%u,\"setup_responses\":%u,\"send_errors\":%u,\"upstream_timeouts\":%u,"
          "\"pending_peak\":%u,\"latency_samples\":%u,\"p50_ms\":%u,\"p95_ms\":%u,\"p99_ms\":%u},",
          (unsigned)m.queries, (unsigned)m.blocked, (unsigned)m.cached, (unsigned)m.forwarded, (unsigned)m.rewritten,
          (unsigned)m.failed, (unsigned)m.drop_parse, (unsigned)m.drop_pending, (unsigned)m.drop_statsq,
          (unsigned)m.drop_socket_client, (unsigned)m.drop_socket_upstream, (unsigned)m.setup,
          (unsigned)m.send_errors, (unsigned)m.upstream_timeouts, (unsigned)m.pending_peak, (unsigned)m.latency_samples,
          (unsigned)m.p50_ms, (unsigned)m.p95_ms, (unsigned)m.p99_ms);
    int rr = (int)esp_reset_reason();
    b.add("\"reset_reason\":\"%s\",\"reset_problem\":%s,", reset_reason_text(rr), reset_reason_is_problem(rr) ? "true" : "false");
    b.add("\"heap_min\":%u,\"stack_free_bytes\":{\"dns\":%u,\"stats\":%u,\"oled\":%u},",   // bytes livres (ESP-IDF)
          (unsigned)esp_get_minimum_free_heap_size(), task_stack_wm(dns_task_handle()), task_stack_wm(stats_task_handle()),
          task_stack_wm(oled_task_handle()));
    ip_txt(g_cfg.ip, ip, sizeof ip); ip_txt(g_cfg.gw, gw, sizeof gw); ip_txt(g_cfg.mask, mask, sizeof mask);
    ip_txt(g_cfg.upstream[0], u0, sizeof u0); ip_txt(g_cfg.upstream[1], u1, sizeof u1);
    b.add("\"settings\":{\"static\":%s,\"ip\":\"%s\",\"mask\":\"%s\",\"gw\":\"%s\",\"up0\":\"%s\",\"up1\":\"%s\",\"cache_kb\":%u,\"ssid\":",
          g_cfg.static_ip ? "true" : "false", ip, mask, gw, u0, u1, (unsigned)g_cfg.cache_kb);
    b.str(g_cfg.ssid);
    b.add("},");

    static TopItem top[10];
    xSemaphoreTake(g_stats_mu, portMAX_DELAY);
    b.add("\"total\":%u,\"blocked\":%u,\"cached\":%u,\"failed\":%u,\"day_q\":%u,\"day_b\":%u,\"avg_ms\":%.1f,\"qps\":%u,",
          (unsigned)g_stats.total(), (unsigned)g_stats.blocked(), (unsigned)g_stats.cached(), (unsigned)g_stats.failed(),
          (unsigned)g_stats.day_queries(), (unsigned)g_stats.day_blocked(), g_stats.avg_latency_ms(), (unsigned)g_stats.qps());
    b.add("\"hours\":[");
    const HourBucket* hb = g_stats.hours();
    for (int i = 0; i < Stats::HOURS; i++) b.add("%s[%u,%u,%u]", i ? "," : "", (unsigned)hb[i].q, (unsigned)hb[i].b, (unsigned)hb[i].c);
    b.add("],\"top_q\":[");
    int n = g_stats.top_queried(top, 10);
    for (int i = 0; i < n; i++) { b.add(i ? ",[" : "["); b.str_bounded(top[i].name, 96); b.add(",%u]", (unsigned)top[i].count); }
    b.add("],\"top_b\":[");
    n = g_stats.top_blocked(top, 10);
    for (int i = 0; i < n; i++) { b.add(i ? ",[" : "["); b.str_bounded(top[i].name, 96); b.add(",%u]", (unsigned)top[i].count); }
    xSemaphoreGive(g_stats_mu);
    b.add("]}");
    return send_json(r, b);
}

// Aparelhos da rede, do que mais consultou hoje para o que menos. Nomes vêm da NVS.
static esp_err_t h_devices(httpd_req_t* r) {
    // Cópia só durante o pedido (1 KB): nem RAM fixa, nem stack do httpd.
    Device* dev = (Device*)malloc(sizeof(Device) * DeviceTable::MAX);
    if (!dev) return send_text(r, "500 Internal Server Error", "sem memoria");
    uint32_t day = device_day(now_unix_or_uptime());
    xSemaphoreTake(g_stats_mu, portMAX_DELAY);
    int n = g_devices.sorted(dev, DeviceTable::MAX, day);
    xSemaphoreGive(g_stats_mu);
    Buf b(8192);   // 32 aparelhos; nome com escape no pior caso
    b.add("{\"now\":%u,\"devices\":[", (unsigned)now_unix_or_uptime());
    for (int i = 0; i < n; i++) {
        char ip[20], mac[13] = "", name[32] = "";
        ip_txt(dev[i].ip, ip, sizeof ip);
        if (dev[i].has_mac) { mac_to_hex(dev[i].mac, mac); storage_device_name_get(dev[i].mac, name, sizeof name); }
        b.add("%s{\"mac\":\"%s\",\"ip\":\"%s\",\"name\":", i ? "," : "", mac, dev[i].ip ? ip : "");
        b.str_utf8(name);
        b.add(",\"q\":%u,\"b\":%u,\"seen\":%u}", (unsigned)dev[i].q_today, (unsigned)dev[i].b_today, (unsigned)dev[i].last_seen);
    }
    b.add("]}");
    free(dev);
    return send_json(r, b);
}

static bool parse_mac_hex(const char* s, uint8_t mac[6]) {
    if (strlen(s) != 12) return false;
    for (int i = 0; i < 6; i++) {
        char h[3] = {s[2 * i], s[2 * i + 1], 0};
        if (!isxdigit((unsigned char)h[0]) || !isxdigit((unsigned char)h[1])) return false;
        mac[i] = (uint8_t)strtol(h, nullptr, 16);
    }
    return true;
}

// Renomeia um aparelho: ?mac=aabbccddeeff&name=TV%20da%20sala (nome vazio apaga).
static esp_err_t h_device_name(httpd_req_t* r) {
    if (!authorized(r)) return ESP_OK;
    char q[320], m[16], raw[128], name[32];
    uint8_t mac[6];
    s_form_too_long = false;
    esp_err_t qe = httpd_req_get_url_query_str(r, q, sizeof q);
    if (qe == ESP_ERR_HTTPD_RESULT_TRUNC) return send_text(r, "400 Bad Request", "nome grande demais");
    if (qe != ESP_OK || !form_get(q, "mac", m, sizeof m) || !parse_mac_hex(m, mac))
        return send_text(r, "400 Bad Request", "aparelho invalido");
    form_get(q, "name", raw, sizeof raw);
    if (s_form_too_long) return send_text(r, "400 Bad Request", "nome grande demais");
    sanitize_device_name(raw, name, sizeof name);
    return storage_device_name_set(mac, name) ? send_text(r, "200 OK", "ok") : send_text(r, "500 Internal Server Error", "falha ao gravar");
}

static esp_err_t h_recent(httpd_req_t* r) {
    static QueryEvent ev[Stats::RING];
    xSemaphoreTake(g_stats_mu, portMAX_DELAY);
    int n = g_stats.recent(ev, Stats::RING);
    xSemaphoreGive(g_stats_mu);
    static const char* kinds[] = {"enviada", "cache", "bloqueada", "redirecionada", "falhou"};
    Buf b(8192);
    b.add("[");
    for (int i = 0; i < n; i++) {
        char ip[20];
        if (ev[i].client_ip) ip_txt(ev[i].client_ip, ip, sizeof ip);
        else snprintf(ip, sizeof ip, "::");   // consulta IPv6 (não guardamos o endereço v6 no histórico)
        b.add(i ? ",[" : "[");
        b.str_bounded(ev[i].name, 64);
        b.add(",\"%s\",\"%s\",%u,%u]", ip, kinds[(int)ev[i].outcome], (unsigned)ev[i].latency_ms, (unsigned)ev[i].unix_time);
    }
    b.add("]");
    return send_json(r, b);
}

static esp_err_t h_lists_get(httpd_req_t* r) {
    const char* txt;
    size_t len;
    if (!storage_lists_map(&txt, &len)) return send_text(r, "500 Internal Server Error", "falha ao ler");
    httpd_resp_set_type(r, "text/plain; charset=utf-8");
    esp_err_t e = httpd_resp_send(r, txt, len);
    storage_lists_unmap();
    return e;
}

// ---------- escrita (com senha) ----------
static esp_err_t h_lists_put(httpd_req_t* r) {
    if (!authorized(r)) return ESP_OK;
    if (r->content_len > LISTS_MAX) return send_text(r, "413 Payload Too Large", "lista grande demais (max 64 KB)");
    size_t cap = r->content_len + 256;
    char* buf = (char*)malloc(cap);
    if (!buf) return send_text(r, "500 Internal Server Error", "sem memoria");
    int n = read_body(r, buf, cap);
    esp_err_t e;
    if (n < 0) e = send_text(r, "413 Payload Too Large", "lista grande demais (max 64 KB)");
    else {
        // normaliza (descarta linhas inválidas) antes de gravar
        DomainSet* bl = new DomainSet(); DomainSet* wl = new DomainSet(); RewriteMap* rw = new RewriteMap();
        parse_lists_blob(buf, n, *bl, *wl, *rw);
        size_t out = serialize_lists(*bl, *wl, *rw, buf, cap);
        bool ok = (out > 0 || (bl->size() + wl->size() + rw->size()) == 0) && storage_lists_save(buf, out);
        delete bl; delete wl; delete rw;
        if (ok) dns_reload_lists();
        e = ok ? send_text(r, "200 OK", "ok") : send_text(r, "500 Internal Server Error", "falha ao gravar");
    }
    free(buf);
    return e;
}

static esp_err_t h_pause(httpd_req_t* r) {
    if (!authorized(r)) return ESP_OK;
    char q[32], v[8] = "0";
    if (httpd_req_get_url_query_str(r, q, sizeof q) == ESP_OK) httpd_query_key_value(q, "min", v, sizeof v);
    int m = atoi(v);
    if (m < 0 || m > 24 * 60) m = 0;
    dns_pause((uint32_t)m * 60);
    oled_pause_changed();   // o OLED mostra "Pausado"/"Ativo" na hora, sem esperar o próximo ciclo
    return send_text(r, "200 OK", "ok");
}

static bool parse_ip_field(const char* body, const char* key, uint32_t* out, bool required) {
    char v[20];
    if (!form_get(body, key, v, sizeof v) || !v[0]) return !required;
    return parse_ipv4(v, out);
}

static esp_err_t h_settings(httpd_req_t* r) {
    if (!authorized(r)) return ESP_OK;
    char body[512];
    if (read_body(r, body, sizeof body) < 0) return send_text(r, "400 Bad Request", "corpo invalido");
    Config c = g_cfg;
    char v[40];
    s_form_too_long = false;
    form_get(body, "static", v, sizeof v);
    c.static_ip = v[0] == '1';
    if (c.static_ip && (!parse_ip_field(body, "ip", &c.ip, true) || !parse_ip_field(body, "mask", &c.mask, true) ||
                        !parse_ip_field(body, "gw", &c.gw, true)))
        return send_text(r, "400 Bad Request", "IP, mascara ou gateway invalido");
    uint32_t up0 = 0, up1 = 0;
    if (!parse_ip_field(body, "up0", &up0, true) || !parse_ip_field(body, "up1", &up1, false))
        return send_text(r, "400 Bad Request", "DNS upstream invalido");
    if (up0 == net_ip() || up1 == net_ip() || (c.static_ip && (up0 == c.ip || up1 == c.ip)))
        return send_text(r, "400 Bad Request", "o upstream nao pode ser o proprio ESP Hole");
    c.upstream[0] = up0; c.upstream[1] = up1;
    if (form_get(body, "cache_kb", v, sizeof v) && v[0]) { int k = atoi(v); if (k >= 16 && k <= 128) c.cache_kb = k; }
    if (form_get(body, "admin_pass", v, sizeof v) && v[0]) {
        if (strlen(v) < 8 || strlen(v) > 32) return send_text(r, "400 Bad Request", "senha precisa ter de 8 a 32 caracteres");
        strcpy(c.admin_pass, v);
    }
    if (s_form_too_long) return send_text(r, "400 Bad Request", "algum campo e longo demais");
    if (!config_save(c)) return send_text(r, "500 Internal Server Error", "falha ao gravar");
    send_text(r, "200 OK", "salvo; reiniciando");
    restart_later();
    return ESP_OK;
}

// Imagem atual do OLED em PBM (texto), para conferir o display à distância.
// Aberta como /api/stats (mostra os mesmos dados), exceto no modo configuração: aquela tela tem a senha do AP.
static esp_err_t h_oled(httpd_req_t* r) {
    if (net_setup_mode()) { send_text(r, "403 Forbidden", "indisponivel no modo configuracao"); return ESP_OK; }
    static uint8_t img[1024];
    char state[96];
    if (!oled_snapshot(img, state, sizeof state)) { send_text(r, "404 Not Found", "sem display"); return ESP_OK; }
    Buf b(128 * 64 + 256);
    b.add("P1\n# %s\n128 64\n", state);
    for (int y = 0; y < 64; y++) {
        char row[129];
        for (int x = 0; x < 128; x++) row[x] = (img[(y >> 3) * 128 + x] >> (y & 7)) & 1 ? '1' : '0';
        row[128] = 0;
        b.add("%s\n", row);
    }
    httpd_resp_set_type(r, "image/x-portable-bitmap");
    if (!b.p || b.truncated) { send_text(r, "500 Internal Server Error", "sem memoria"); return ESP_OK; }
    return httpd_resp_send(r, b.p, b.len);
}

static esp_err_t h_reboot(httpd_req_t* r) {
    if (!authorized(r)) return ESP_OK;
    send_text(r, "200 OK", "reiniciando");
    restart_later();
    return ESP_OK;
}

static esp_err_t h_ota(httpd_req_t* r) {
    if (!authorized(r)) return ESP_OK;
    const esp_partition_t* part = esp_ota_get_next_update_partition(nullptr);
    if (!part || r->content_len == 0 || r->content_len > part->size) return send_text(r, "400 Bad Request", "arquivo invalido");
    esp_ota_handle_t ota;
    if (esp_ota_begin(part, r->content_len, &ota) != ESP_OK) return send_text(r, "500 Internal Server Error", "ota_begin falhou");
    char* buf = (char*)malloc(4096);
    size_t left = r->content_len;
    bool ok = buf != nullptr;
    while (ok && left) {
        int n = httpd_req_recv(r, buf, left < 4096 ? left : 4096);
        if (n == HTTPD_SOCK_ERR_TIMEOUT) continue;
        if (n <= 0 || esp_ota_write(ota, buf, n) != ESP_OK) { ok = false; break; }
        left -= n;
    }
    free(buf);
    if (!ok) { esp_ota_abort(ota); return send_text(r, "500 Internal Server Error", "falha no envio"); }
    if (esp_ota_end(ota) != ESP_OK || esp_ota_set_boot_partition(part) != ESP_OK)
        return send_text(r, "400 Bad Request", "firmware invalido");
    ESP_LOGI(TAG, "OTA ok (%u bytes)", (unsigned)r->content_len);
    send_text(r, "200 OK", "firmware gravado; reiniciando");
    restart_later();
    return ESP_OK;
}

static esp_err_t h_bloom(httpd_req_t* r) {
    if (!authorized(r)) return ESP_OK;
    dns_bloom_detach();                         // DNS para de ler o bloom antes de regravar
    if (!storage_bloom_begin_write(r->content_len)) {
        storage_bloom_map(*s_bloom); dns_bloom_attach(s_bloom);
        return send_text(r, "400 Bad Request", "tamanho invalido para a particao (max 1984 KB)");
    }
    storage_bloom_unmap();
    char* buf = (char*)malloc(4096);
    size_t left = r->content_len;
    bool ok = buf != nullptr;
    while (ok && left) {
        int n = httpd_req_recv(r, buf, left < 4096 ? left : 4096);
        if (n == HTTPD_SOCK_ERR_TIMEOUT) continue;
        if (n <= 0 || !storage_bloom_write((const uint8_t*)buf, n)) { ok = false; break; }
        left -= n;
    }
    free(buf);
    ok = ok && storage_bloom_end_write();
    if (!ok) storage_bloom_abort();
    bool valid = storage_bloom_map(*s_bloom);
    dns_bloom_attach(s_bloom);
    if (!ok || !valid) return send_text(r, "400 Bad Request", "lista invalida (CRC/cabecalho); bloqueio por lista desativado");
    char msg[80];
    snprintf(msg, sizeof msg, "lista gravada: %u dominios", (unsigned)s_bloom->header().count);
    ESP_LOGI(TAG, "%s", msg);
    return send_text(r, "200 OK", msg);
}

// ---------- portal de configuração ----------
static esp_err_t h_scan(httpd_req_t* r) {
    if (!setup_client(r)) return send_text(r, "403 Forbidden", "so no modo de configuracao");
    wifi_mode_t mode;
    esp_wifi_get_mode(&mode);
    if (mode == WIFI_MODE_AP) esp_wifi_set_mode(WIFI_MODE_APSTA);
    wifi_scan_config_t sc = {};
    Buf b(2048);
    b.add("[");
    if (esp_wifi_scan_start(&sc, true) == ESP_OK) {
        uint16_t n = 20;
        static wifi_ap_record_t recs[20];
        esp_wifi_scan_get_ap_records(&n, recs);
        for (int i = 0; i < n; i++) { b.add(i ? ",[" : "["); b.str((const char*)recs[i].ssid); b.add(",%d]", recs[i].rssi); }
    }
    b.add("]");
    return send_json(r, b);
}

static esp_err_t h_setup(httpd_req_t* r) {
    if (!setup_client(r)) return send_text(r, "403 Forbidden", "fora do modo de configuracao");
    char body[512];
    if (read_body(r, body, sizeof body) < 0) return send_text(r, "400 Bad Request", "corpo invalido");
    Config c = g_cfg;
    s_form_too_long = false;
    if (!form_get(body, "ssid", c.ssid, sizeof c.ssid) || !c.ssid[0]) return send_text(r, "400 Bad Request", "informe a rede");
    form_get(body, "pass", c.pass, sizeof c.pass);
    char v[40];
    form_get(body, "static", v, sizeof v);
    c.static_ip = v[0] == '1';
    if (c.static_ip && (!parse_ip_field(body, "ip", &c.ip, true) || !parse_ip_field(body, "mask", &c.mask, true) ||
                        !parse_ip_field(body, "gw", &c.gw, true)))
        return send_text(r, "400 Bad Request", "IP, mascara ou gateway invalido");
    if (form_get(body, "admin_pass", v, sizeof v) && v[0]) {
        if (strlen(v) < 8 || strlen(v) > 32) return send_text(r, "400 Bad Request", "senha precisa ter de 8 a 32 caracteres");
        strcpy(c.admin_pass, v);
    }
    if (s_form_too_long) return send_text(r, "400 Bad Request", "algum campo e longo demais");
    if (!config_save(c)) return send_text(r, "500 Internal Server Error", "falha ao gravar");
    send_text(r, "200 OK", "salvo; reiniciando");
    restart_later();
    return ESP_OK;
}

static esp_err_t h_not_found(httpd_req_t* r, httpd_err_code_t) {
    if (setup_client(r)) {   // portal cativo: qualquer URL leva ao formulário
        httpd_resp_set_status(r, "302 Found");
        httpd_resp_set_hdr(r, "Location", "http://192.168.4.1/");
        return httpd_resp_send(r, nullptr, 0);
    }
    return send_text(r, "404 Not Found", "nao encontrado");
}

void web_start(bool setup_mode, BloomView* bloom) {
    (void)setup_mode;
    s_bloom = bloom;
    httpd_config_t cfg = HTTPD_DEFAULT_CONFIG();
    cfg.max_uri_handlers = 16;
    cfg.stack_size = 6144;
    cfg.core_id = 0;
    cfg.lru_purge_enable = true;
    cfg.max_open_sockets = 5;
    cfg.recv_wait_timeout = 10;
    httpd_handle_t srv;
    if (httpd_start(&srv, &cfg) != ESP_OK) { ESP_LOGE(TAG, "httpd falhou"); return; }
    struct R { const char* uri; httpd_method_t m; esp_err_t (*h)(httpd_req_t*); };
    static const R routes[] = {
        {"/", HTTP_GET, h_index},          {"/api/stats", HTTP_GET, h_stats},   {"/api/recent", HTTP_GET, h_recent},
        {"/api/lists", HTTP_GET, h_lists_get}, {"/api/lists", HTTP_PUT, h_lists_put}, {"/api/pause", HTTP_POST, h_pause},
        {"/api/settings", HTTP_POST, h_settings}, {"/api/reboot", HTTP_POST, h_reboot}, {"/api/ota", HTTP_POST, h_ota},
        {"/api/bloom", HTTP_POST, h_bloom}, {"/api/scan", HTTP_GET, h_scan}, {"/api/setup", HTTP_POST, h_setup}, {"/api/oled", HTTP_GET, h_oled},
        {"/api/devices", HTTP_GET, h_devices}, {"/api/devices/name", HTTP_POST, h_device_name},
    };
    for (auto& rt : routes) {
        httpd_uri_t u = {};
        u.uri = rt.uri; u.method = rt.m; u.handler = rt.h;
        httpd_register_uri_handler(srv, &u);
    }
    httpd_register_err_handler(srv, HTTPD_404_NOT_FOUND, h_not_found);
    ESP_LOGI(TAG, "painel web ativo%s", setup_mode ? " (modo de configuracao)" : "");
}
