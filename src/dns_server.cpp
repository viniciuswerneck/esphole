#include "dns_server.h"
#include <cerrno>
#include <cstring>
#include <ctime>
#include "esp_log.h"
#include "esp_random.h"
#include "esp_task_wdt.h"
#include "esp_timer.h"
#include "lwip/sockets.h"
#include "app.h"
#include "cache.h"
#include "dns_msg.h"
#include "lists.h"
#include "pending.h"
#include "stats.h"
#include "storage.h"
#include "net.h"
#include "esp_heap_caps.h"
#include "sdkconfig.h"
#include "metrics.h"

static const char* TAG = "dns";

static QueueHandle_t s_stats_q;
static SemaphoreHandle_t s_bloom_mu;
static const BloomView* s_bloom = nullptr;
static DnsCache* s_cache = nullptr;
static PendingTable s_pending;
static UpstreamSet s_up;
static DomainSet s_block, s_white;
static RewriteMap s_rw;
static int s_client_fd = -1, s_client_fd6 = -1, s_up_fd = -1;
static TaskHandle_t s_task = nullptr;
static volatile uint32_t s_pause_until_ms = 0;
static volatile bool s_reload = true, s_setup = false;
static volatile uint32_t s_drops = 0;
static volatile uint32_t s_alive_ms = 0;
static uint32_t s_new_up[2];
static volatile int s_new_up_n = -1;
static uint8_t s_rx[DNS_BUF + 1], s_tx[DNS_BUF];

static inline uint32_t now_ms() { return (uint32_t)(esp_timer_get_time() / 1000); }
static uint16_t rng16() { return (uint16_t)esp_random(); }

void dns_pause(uint32_t seconds) { s_pause_until_ms = seconds ? now_ms() + seconds * 1000 : 0; }
uint32_t dns_pause_remaining() {
    uint32_t until = s_pause_until_ms, now = now_ms();
    return (until && (int32_t)(until - now) > 0) ? (until - now + 999) / 1000 : 0;
}
void dns_reload_lists() { s_reload = true; }
void dns_set_setup_mode(bool on) { s_setup = on; }
void dns_set_upstreams(const uint32_t* ips, int n) { s_new_up[0] = ips[0]; s_new_up[1] = n > 1 ? ips[1] : 0; __sync_synchronize(); s_new_up_n = n; }
void dns_bloom_detach() { xSemaphoreTake(s_bloom_mu, portMAX_DELAY); s_bloom = nullptr; xSemaphoreGive(s_bloom_mu); }
TaskHandle_t dns_task_handle() { return s_task; }
void dns_bloom_attach(const BloomView* b) { xSemaphoreTake(s_bloom_mu, portMAX_DELAY); s_bloom = b; xSemaphoreGive(s_bloom_mu); }

DnsHealth dns_health() {
    DnsHealth h;
    h.alive = s_alive_ms && now_ms() - s_alive_ms < 2000;
    h.upstream_ok = !s_up.all_down();
    const BloomView* b = s_bloom;
    h.bloom_ok = b && b->valid();
    h.pending = s_pending.used();
    h.drops = s_drops;
    h.cache_entries = s_cache ? s_cache->entries() : 0;
    h.cache_kb = s_cache ? s_cache->bytes() / 1024 : 0;
    return h;
}

static void emit(const char* name, uint32_t client_ip, Outcome o, uint32_t started_ms) {
    QueryEvent e;
    strncpy(e.name, name, sizeof e.name - 1);
    e.name[sizeof e.name - 1] = 0;
    e.client_ip = client_ip;
    e.outcome = o;
    uint32_t lat = now_ms() - started_ms;
    e.latency_ms = lat > 65535 ? 65535 : (uint16_t)lat;
    e.unix_time = now_unix_or_uptime();
    switch (o) {
        case Outcome::Blocked: g_metrics.inc_blocked(); break;
        case Outcome::Cached: g_metrics.inc_cached(); break;
        case Outcome::Forwarded: g_metrics.inc_forwarded(); break;
        case Outcome::Rewritten: g_metrics.inc_rewritten(); break;
        case Outcome::Failed: g_metrics.inc_failed(); break;
        default: g_metrics.inc_failed(); break;   // Outcome novo não fica sem contagem
    }
    g_metrics.latency(lat);
    if (xQueueSend(s_stats_q, &e, 0) != pdTRUE) {
        s_drops++;
        g_metrics.inc_drop_statsq();
    }
}

static void send_to(int fd, const uint8_t* buf, size_t n, uint32_t ip, uint16_t port) {
    if (!n) return;
    sockaddr_in to = {};
    to.sin_family = AF_INET;
    to.sin_addr.s_addr = ip;
    to.sin_port = port;
    if (sendto(fd, buf, n, 0, (sockaddr*)&to, sizeof to) < 0) g_metrics.inc_send_error();
}

// Cliente pode ser IPv4 ou IPv6; o mesmo pipeline responde pelo socket de origem.
static void client_from_sock(PendingClient& c, const sockaddr_storage& ss) {
    if (ss.ss_family == AF_INET6) {
        const sockaddr_in6* a = (const sockaddr_in6*)&ss;
        c.family = 6;
        c.port = a->sin6_port;
        c.zone = a->sin6_scope_id;   // obrigatório para responder a link-local
        memcpy(c.addr, &a->sin6_addr, 16);
    } else {
        const sockaddr_in* a = (const sockaddr_in*)&ss;
        c.family = 4;
        c.port = a->sin_port;
        c.zone = 0;
        memcpy(c.addr, &a->sin_addr, 4);
    }
}

static uint32_t client_ip4(const PendingClient& c) {
    uint32_t ip = 0;
    if (c.family == 4) memcpy(&ip, c.addr, 4);
    return ip;   // IPv6 não entra nas estatísticas por IPv4 (client_ip do QueryEvent)
}

static void send_client(const uint8_t* buf, size_t n, const PendingClient& c) {
    if (!n) return;
    if (c.family == 6) {
        if (s_client_fd6 < 0) return;
        sockaddr_in6 to = {};
        to.sin6_family = AF_INET6;
        memcpy(&to.sin6_addr, c.addr, 16);
        to.sin6_port = c.port;
        to.sin6_scope_id = c.zone;
        if (sendto(s_client_fd6, buf, n, 0, (sockaddr*)&to, sizeof to) < 0) g_metrics.inc_send_error();
    } else {
        sockaddr_in to = {};
        to.sin_family = AF_INET;
        memcpy(&to.sin_addr, c.addr, 4);
        to.sin_port = c.port;
        if (sendto(s_client_fd, buf, n, 0, (sockaddr*)&to, sizeof to) < 0) g_metrics.inc_send_error();
    }
}

static void forward(Pending* p) {
    // Sem copiar 512 bytes: troca o id no próprio buffer do pendente e restaura em seguida.
    set_id(p->query, p->up_id);
    send_to(s_up_fd, p->query, p->query_len, s_up.ip(p->upstream), htons(53));
    set_id(p->query, p->client_id);
    p->sent_ms = now_ms();
}

static void reload_lists() {
    s_reload = false;
    const char* txt = nullptr;
    size_t len = 0;
    if (storage_lists_map(&txt, &len)) {
        parse_lists_blob(txt, len, s_block, s_white, s_rw);
        storage_lists_unmap();
        ESP_LOGI(TAG, "listas: %u bloqueados, %u liberados, %u redirecionamentos", (unsigned)s_block.size(),
                 (unsigned)s_white.size(), (unsigned)s_rw.size());
    } else {
        ESP_LOGE(TAG, "listas: falha ao ler a particao");
    }
}

static void handle_client(const uint8_t* q_buf, size_t n, const sockaddr_storage& from) {
    uint32_t t0 = now_ms();
    PendingClient cl;
    client_from_sock(cl, from);
    uint32_t cip = client_ip4(cl);
    g_metrics.inc_queries();
    Question q;
    ParseResult pr = parse_query(q_buf, n, q);
    if (pr == ParseResult::Drop) { s_drops++; g_metrics.inc_drop_parse(); return; }
    if (pr == ParseResult::FormErr) {
        g_metrics.inc_drop_parse();
        send_client(s_tx, build_header_only(q_buf, RC_FORMERR, s_tx, sizeof s_tx), cl);
        return;
    }
    if (s_setup && cl.family == 4 && net_is_ap_client(cip)) {   // portal cativo só para quem está no AP (IPv4)
        static const uint32_t ap_ip = PP_HTONL(LWIP_MAKEU32(192, 168, 4, 1));
        g_metrics.inc_setup();   // resposta do portal não passa por emit(); mantém queries reconciliadas
        send_client(s_tx, build_rewrite(q_buf, q, ap_ip, s_tx, sizeof s_tx), cl);
        return;
    }
    bool paused = dns_pause_remaining() > 0;
    if (!paused && !s_white.matches(q.name)) {
        uint32_t ip;
        if (s_rw.lookup(q.name, &ip)) {
            send_client(s_tx, build_rewrite(q_buf, q, ip, s_tx, sizeof s_tx), cl);
            emit(q.name, cip, Outcome::Rewritten, t0);
            return;
        }
        bool blocked = s_block.matches(q.name);
        if (!blocked) {
            xSemaphoreTake(s_bloom_mu, portMAX_DELAY);
            blocked = s_bloom && bloom_match_with_parents(*s_bloom, q.name);
            xSemaphoreGive(s_bloom_mu);
        }
        if (blocked) {
            send_client(s_tx, build_blocked(q_buf, q, s_tx, sizeof s_tx), cl);
            emit(q.name, cip, Outcome::Blocked, t0);
            return;
        }
    }
    size_t cn = s_cache->get(q, get_id(q_buf), uptime_s(), s_tx, sizeof s_tx);
    if (cn) {
        send_client(s_tx, cn, cl);
        emit(q.name, cip, Outcome::Cached, t0);
        return;
    }
    Pending* p = (s_up.count() && n <= PENDING_QUERY_MAX) ? s_pending.alloc(t0, rng16) : nullptr;
    if (!p) {   // sem upstream ou tabela cheia: SERVFAIL na hora, nunca silêncio
        s_drops++;
        g_metrics.inc_drop_pending();
        send_client(s_tx, build_rcode(q_buf, q, RC_SERVFAIL, s_tx, sizeof s_tx), cl);
        emit(q.name, cip, Outcome::Failed, t0);
        return;
    }
    p->client_id = get_id(q_buf);
    p->client = cl;
    p->q = q;
    memcpy(p->query, q_buf, n);
    p->query_len = (uint16_t)n;
    p->upstream = (uint8_t)s_up.active();
    p->tries = 1;
    forward(p);
}

static void handle_upstream(uint8_t* r, size_t n, const sockaddr_in& from) {
    if (n < 12 || from.sin_port != htons(53)) return;
    int ui = s_up.index_of(from.sin_addr.s_addr);
    if (ui < 0) return;
    Pending* p = s_pending.find(get_id(r));
    if (!p) return;
    if (n > DNS_BUF) {   // grande demais para repassar inteira: TC=1 (o cliente repete por outro caminho)
        s_up.on_success(ui, now_ms());
        size_t m = build_rcode(p->query, p->q, RC_NOERROR, s_tx, sizeof s_tx);
        if (m) s_tx[2] |= 0x02;
        send_client(s_tx, m, p->client);
        emit(p->q.name, client_ip4(p->client), Outcome::Forwarded, p->first_ms);
        s_pending.release(p);
        return;
    }
    if (!response_matches(r, n, p->q)) return;
    s_up.on_success(ui, now_ms());
    if (heap_caps_get_largest_free_block(MALLOC_CAP_8BIT) > 24 * 1024) s_cache->put(p->q, r, n, uptime_s());
    set_id(r, p->client_id);
    send_client(r, n, p->client);
    emit(p->q.name, client_ip4(p->client), Outcome::Forwarded, p->first_ms);
    s_pending.release(p);
}

static void on_timeout(Pending* p) {
    uint32_t now = now_ms();
    g_metrics.inc_upstream_timeout();
    s_up.on_timeout(p->upstream, now);
    if (p->tries < MAX_TRIES) {
        p->tries++;
        p->upstream = (uint8_t)s_up.next_after(p->upstream);
        forward(p);
        return;
    }
    send_client(s_tx, build_rcode(p->query, p->q, RC_SERVFAIL, s_tx, sizeof s_tx), p->client);
    emit(p->q.name, client_ip4(p->client), Outcome::Failed, p->first_ms);
    s_pending.release(p);
}

static void drain_upstream_socket() {
    for (int i = 0; i < 16; i++) {   // rajadas: drena sem voltar ao select a cada datagrama
        sockaddr_in from;
        socklen_t fl = sizeof from;
        int n = recvfrom(s_up_fd, s_rx, sizeof s_rx, MSG_DONTWAIT, (sockaddr*)&from, &fl);
        if (n > 0) { handle_upstream(s_rx, n, from); continue; }
        if (n < 0 && errno != EAGAIN && errno != EWOULDBLOCK) g_metrics.inc_drop_socket_upstream();
        break;   // EAGAIN/EWOULDBLOCK ou datagrama vazio: fim da rajada
    }
}

static void drain_client_socket(int fd) {
    for (int i = 0; i < 16; i++) {
        sockaddr_storage from;
        socklen_t fl = sizeof from;
        int n = recvfrom(fd, s_rx, sizeof s_rx, MSG_DONTWAIT, (sockaddr*)&from, &fl);
        if (n > 0) { handle_client(s_rx, n, from); continue; }
        if (n < 0 && errno != EAGAIN && errno != EWOULDBLOCK) g_metrics.inc_drop_socket_client();
        break;   // EAGAIN/EWOULDBLOCK ou datagrama vazio: fim da rajada
    }
}

static int open_udp6(uint16_t port) {
#ifdef CONFIG_LWIP_IPV6
    int fd = socket(AF_INET6, SOCK_DGRAM, IPPROTO_UDP);
    if (fd < 0) return -1;
    int v6only = 1;   // socket v4 separado; evita endereços mapeados no pipeline
    setsockopt(fd, IPPROTO_IPV6, IPV6_V6ONLY, &v6only, sizeof v6only);
    sockaddr_in6 a = {};
    a.sin6_family = AF_INET6;
    a.sin6_addr = in6addr_any;
    a.sin6_port = htons(port);
    if (bind(fd, (sockaddr*)&a, sizeof a) < 0) { close(fd); return -1; }
    int rcv = 16 * 1024;
    setsockopt(fd, SOL_SOCKET, SO_RCVBUF, &rcv, sizeof rcv);
    return fd;
#else
    (void)port;
    return -1;
#endif
}

static int open_udp(uint16_t port) {
    int fd = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (fd < 0) return -1;
    sockaddr_in a = {};
    a.sin_family = AF_INET;
    a.sin_addr.s_addr = htonl(INADDR_ANY);
    a.sin_port = htons(port);
    if (bind(fd, (sockaddr*)&a, sizeof a) < 0) { close(fd); return -1; }
    int rcv = 16 * 1024;
    setsockopt(fd, SOL_SOCKET, SO_RCVBUF, &rcv, sizeof rcv);
    return fd;
}

static void dns_task(void*) {
    s_client_fd = open_udp(53);
    s_client_fd6 = open_udp6(53);
    s_up_fd = open_udp(0);
    if (s_client_fd < 0 || s_up_fd < 0) { ESP_LOGE(TAG, "falha ao abrir sockets: reiniciando"); vTaskDelay(pdMS_TO_TICKS(2000)); esp_restart(); }
    if (s_client_fd6 < 0) ESP_LOGW(TAG, "IPv6 indisponivel; atendendo so IPv4");
    esp_task_wdt_add(nullptr);
    ESP_LOGI(TAG, "servidor DNS ativo na porta 53 v4%s (nucleo %d)", s_client_fd6 >= 0 ? "+v6" : "", xPortGetCoreID());
    int maxfd = s_client_fd > s_up_fd ? s_client_fd : s_up_fd;
    if (s_client_fd6 > maxfd) maxfd = s_client_fd6;
    while (true) {
        esp_task_wdt_reset();
        s_alive_ms = now_ms();
        if (s_reload) reload_lists();
        if (s_new_up_n >= 0) { s_up.set(s_new_up, s_new_up_n); s_new_up_n = -1; }
        fd_set rd;
        FD_ZERO(&rd);
        FD_SET(s_client_fd, &rd);
        FD_SET(s_up_fd, &rd);
        if (s_client_fd6 >= 0) FD_SET(s_client_fd6, &rd);
        timeval tv = {0, 50 * 1000};
        int r = select(maxfd + 1, &rd, nullptr, nullptr, &tv);
        if (r > 0) {
            if (FD_ISSET(s_up_fd, &rd)) drain_upstream_socket();
            if (FD_ISSET(s_client_fd, &rd)) drain_client_socket(s_client_fd);
            if (s_client_fd6 >= 0 && FD_ISSET(s_client_fd6, &rd)) drain_client_socket(s_client_fd6);
        }
        uint32_t now = now_ms();
        s_pending.expire(now, UPSTREAM_TIMEOUT_MS, on_timeout);
        s_up.tick(now);
        g_metrics.observe_pending(s_pending.peak());   // pico real, independe da ordem com expire()
    }
}

void dns_start(const Config& c, const BloomView* bloom, QueueHandle_t stats_q) {
    s_stats_q = stats_q;
    s_bloom_mu = xSemaphoreCreateMutex();
    s_bloom = bloom;
    s_cache = new DnsCache((size_t)c.cache_kb * 1024);
    s_up.set(c.upstream, 2);
    xTaskCreatePinnedToCore(dns_task, "dns", 6144, nullptr, 10, &s_task, 1);
}
