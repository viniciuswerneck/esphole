#pragma once
#include <cstddef>
#include <cstdint>
#include "dns_msg.h"

static constexpr uint32_t UPSTREAM_TIMEOUT_MS = 450;
static constexpr uint8_t MAX_TRIES = 2;
static constexpr uint8_t FAILS_TO_SWITCH = 3;
static constexpr uint32_t PRIMARY_RETRY_MS = 60000;
static constexpr size_t PENDING_QUERY_MAX = 320;   // cabe nome de 255 + EDNS/cookie; reais têm < 100 bytes; maiores recebem SERVFAIL

struct PendingClient {
    uint8_t family;          // 4 = IPv4, 6 = IPv6
    uint16_t port;           // ordem de rede
    uint32_t zone;           // sin6_scope_id (link-local); 0 para IPv4
    uint8_t addr[16];        // IPv4 nos 4 primeiros bytes
};

struct Pending {
    bool used;
    uint16_t up_id;
    uint16_t client_id;
    PendingClient client;
    Question q;
    uint32_t sent_ms;        // último envio
    uint32_t first_ms;       // chegada da consulta (para latência)
    uint8_t upstream;
    uint8_t tries;
    uint8_t query[PENDING_QUERY_MAX];
    uint16_t query_len;
};

class PendingTable {
public:
    static constexpr int N = 44;      // 44 × ~630 B ≈ 27 KB: mesma RAM das antigas 32 vagas de 512 B
    Pending* alloc(uint32_t now_ms, uint16_t (*rng)());
    Pending* find(uint16_t up_id);
    void release(Pending* p) { if (p && p->used) { p->used = false; used_--; } }
    int used() const { return used_; }
    int peak() const { return peak_; }
    template <class F> void expire(uint32_t now_ms, uint32_t timeout_ms, F on_timeout) {
        for (auto& p : slots_)
            if (p.used && (uint32_t)(now_ms - p.sent_ms) >= timeout_ms) on_timeout(&p);
    }
private:
    Pending slots_[N] = {};
    int used_ = 0;
    int peak_ = 0;
};

class UpstreamSet {
public:
    static constexpr int MAX = 2;
    void set(const uint32_t* ips, int n);
    int count() const { return n_; }
    int active() const { return active_; }
    uint32_t ip(int i) const { return ips_[i]; }
    int index_of(uint32_t ip) const;            // -1 se não é upstream
    void on_success(int i, uint32_t now_ms);
    void on_timeout(int i, uint32_t now_ms);
    void tick(uint32_t now_ms);                 // volta a tentar o principal depois de 60 s
    int next_after(int i) const { return n_ ? (i + 1) % n_ : 0; }
    bool all_down() const;
private:
    uint32_t ips_[MAX] = {};
    uint8_t fails_[MAX] = {};
    int n_ = 0, active_ = 0;
    uint32_t switched_ms_ = 0;
};
