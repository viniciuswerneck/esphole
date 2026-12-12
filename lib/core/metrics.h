#pragma once
#include <atomic>
#include <cstdint>

struct MetricsSnapshot {
    uint32_t queries = 0;
    uint32_t blocked = 0;
    uint32_t cached = 0;
    uint32_t forwarded = 0;
    uint32_t rewritten = 0;
    uint32_t failed = 0;
    uint32_t drop_parse = 0;
    uint32_t drop_pending = 0;
    uint32_t drop_statsq = 0;
    uint32_t drop_socket = 0;          // total (cliente + upstream)
    uint32_t drop_socket_client = 0;
    uint32_t drop_socket_upstream = 0;
    uint32_t setup = 0;                // respostas do portal cativo (não viram Outcome)
    uint32_t send_errors = 0;          // sendto() falhou (cliente ou upstream)
    uint32_t upstream_timeouts = 0;
    uint32_t pending_peak = 0;
    uint32_t latency_samples = 0;
    uint32_t p50_ms = 0;
    uint32_t p95_ms = 0;
    uint32_t p99_ms = 0;
};

// Histograma de latência com limites fixos (ms), para percentis baratos.
class LatencyHist {
public:
    static constexpr int BUCKETS = 16;
    LatencyHist() { reset(); }
    static uint32_t edge(int i);
    void add(uint32_t ms);
    void reset();
    uint32_t count() const;
    uint32_t percentile(double p) const;   // 0..100; retorna o limite superior do bucket
    uint32_t percentile_with_count(double p, uint32_t n) const;   // usa n como denominador (snapshot consistente)
private:
    std::atomic<uint32_t> b_[BUCKETS];
};

class Metrics {
public:
    Metrics() { reset(); }
    void reset();
    void inc_queries() { queries_.fetch_add(1, std::memory_order_relaxed); }
    void inc_blocked() { blocked_.fetch_add(1, std::memory_order_relaxed); }
    void inc_cached() { cached_.fetch_add(1, std::memory_order_relaxed); }
    void inc_forwarded() { forwarded_.fetch_add(1, std::memory_order_relaxed); }
    void inc_rewritten() { rewritten_.fetch_add(1, std::memory_order_relaxed); }
    void inc_failed() { failed_.fetch_add(1, std::memory_order_relaxed); }
    void inc_drop_parse() { drop_parse_.fetch_add(1, std::memory_order_relaxed); }
    void inc_drop_pending() { drop_pending_.fetch_add(1, std::memory_order_relaxed); }
    void inc_drop_statsq() { drop_statsq_.fetch_add(1, std::memory_order_relaxed); }
    void inc_drop_socket_client() { drop_socket_client_.fetch_add(1, std::memory_order_relaxed); }
    void inc_drop_socket_upstream() { drop_socket_upstream_.fetch_add(1, std::memory_order_relaxed); }
    void inc_setup() { setup_.fetch_add(1, std::memory_order_relaxed); }
    void inc_send_error() { send_errors_.fetch_add(1, std::memory_order_relaxed); }
    void inc_upstream_timeout() { upstream_timeouts_.fetch_add(1, std::memory_order_relaxed); }
    void latency(uint32_t ms) { lat_.add(ms); }
    void observe_pending(int used);
    MetricsSnapshot snapshot() const;
private:
    std::atomic<uint32_t> queries_, blocked_, cached_, forwarded_, rewritten_, failed_;
    std::atomic<uint32_t> drop_parse_, drop_pending_, drop_statsq_;
    std::atomic<uint32_t> drop_socket_client_, drop_socket_upstream_, setup_;
    std::atomic<uint32_t> send_errors_, upstream_timeouts_, pending_peak_;
    LatencyHist lat_;
};

extern Metrics g_metrics;
