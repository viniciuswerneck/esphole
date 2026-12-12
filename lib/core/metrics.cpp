#include "metrics.h"

static constexpr uint32_t EDGES[LatencyHist::BUCKETS] = {
    1, 2, 4, 8, 16, 32, 64, 128, 256, 512, 1024, 2048, 4096, 8192, 16384, 32768,
};

uint32_t LatencyHist::edge(int i) {
    if (i < 0) i = 0;
    if (i >= BUCKETS) i = BUCKETS - 1;
    return EDGES[i];
}

void LatencyHist::reset() {
    for (auto& v : b_) v.store(0, std::memory_order_relaxed);
}

void LatencyHist::add(uint32_t ms) {
    int i = 0;
    while (i < BUCKETS - 1 && ms > EDGES[i]) i++;
    b_[i].fetch_add(1, std::memory_order_relaxed);
}

uint32_t LatencyHist::count() const {
    uint32_t n = 0;
    for (const auto& v : b_) n += v.load(std::memory_order_relaxed);
    return n;
}

uint32_t LatencyHist::percentile(double p) const {
    if (p <= 0.0) return 0;
    if (p > 100.0) p = 100.0;
    uint32_t n = count();
    if (!n) return 0;
    double r = p * (double)n / 100.0;
    uint32_t rank = (uint32_t)r;
    if ((double)rank < r) rank++;
    if (!rank) rank = 1;
    uint32_t cum = 0;
    for (int i = 0; i < BUCKETS; i++) {
        cum += b_[i].load(std::memory_order_relaxed);
        if (cum >= rank) return EDGES[i];
    }
    return EDGES[BUCKETS - 1];
}

void Metrics::reset() {
    queries_.store(0, std::memory_order_relaxed);
    blocked_.store(0, std::memory_order_relaxed);
    cached_.store(0, std::memory_order_relaxed);
    forwarded_.store(0, std::memory_order_relaxed);
    rewritten_.store(0, std::memory_order_relaxed);
    failed_.store(0, std::memory_order_relaxed);
    drop_parse_.store(0, std::memory_order_relaxed);
    drop_pending_.store(0, std::memory_order_relaxed);
    drop_statsq_.store(0, std::memory_order_relaxed);
    drop_socket_.store(0, std::memory_order_relaxed);
    upstream_timeouts_.store(0, std::memory_order_relaxed);
    pending_peak_.store(0, std::memory_order_relaxed);
    lat_.reset();
}

void Metrics::observe_pending(int used) {
    if (used <= 0) return;
    uint32_t u = (uint32_t)used;
    uint32_t cur = pending_peak_.load(std::memory_order_relaxed);
    while (u > cur && !pending_peak_.compare_exchange_weak(cur, u, std::memory_order_relaxed)) {
    }
}

MetricsSnapshot Metrics::snapshot() const {
    MetricsSnapshot s;
    s.queries = queries_.load(std::memory_order_relaxed);
    s.blocked = blocked_.load(std::memory_order_relaxed);
    s.cached = cached_.load(std::memory_order_relaxed);
    s.forwarded = forwarded_.load(std::memory_order_relaxed);
    s.rewritten = rewritten_.load(std::memory_order_relaxed);
    s.failed = failed_.load(std::memory_order_relaxed);
    s.drop_parse = drop_parse_.load(std::memory_order_relaxed);
    s.drop_pending = drop_pending_.load(std::memory_order_relaxed);
    s.drop_statsq = drop_statsq_.load(std::memory_order_relaxed);
    s.drop_socket = drop_socket_.load(std::memory_order_relaxed);
    s.upstream_timeouts = upstream_timeouts_.load(std::memory_order_relaxed);
    s.pending_peak = pending_peak_.load(std::memory_order_relaxed);
    s.latency_samples = lat_.count();
    s.p50_ms = lat_.percentile(50);
    s.p95_ms = lat_.percentile(95);
    s.p99_ms = lat_.percentile(99);
    return s;
}

Metrics g_metrics;
