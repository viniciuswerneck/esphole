#pragma once
#include <cstddef>
#include <cstdint>

enum class Outcome : uint8_t { Forwarded, Cached, Blocked, Rewritten, Failed };

struct QueryEvent {
    char name[96];
    uint32_t client_ip;
    Outcome outcome;
    uint16_t latency_ms;
    uint32_t unix_time;    // segundos (hora real se o NTP sincronizou; senão, uptime)
};

struct HourBucket { uint32_t q, b, c, lat_sum; };
struct TopItem { char name[96]; uint32_t count; };

class Stats {
public:
    static constexpr int HOURS = 24, TOP = 20, RING = 50, SAVED_TOP = 10;
    void record(const QueryEvent& e);
    void tick_hour(uint32_t hour_index);           // hour_index = unix_time / 3600
    uint32_t total() const { return total_; }
    uint32_t blocked() const { return blocked_; }
    uint32_t cached() const { return cached_; }
    uint32_t failed() const { return failed_; }
    uint32_t day_queries() const;                  // soma das últimas 24 h
    uint32_t day_blocked() const;
    float avg_latency_ms() const { return lat_n_ ? (float)lat_sum_ / (float)lat_n_ : 0.f; }
    const HourBucket* hours() const { return hours_; }   // [HOURS-1] = hora atual
    int top_queried(TopItem* out, int max) const;
    int top_blocked(TopItem* out, int max) const;
    int recent(QueryEvent* out, int max) const;          // mais recente primeiro
    uint32_t qps() const { return prev_sec_count_; }
    const char* last_blocked() const { return last_blocked_; }
    size_t save(uint8_t* out, size_t cap) const;
    bool load(const uint8_t* in, size_t n);
    static size_t saved_size();
    void reset();
private:
    struct SpaceSaving {
        TopItem items[TOP] = {};
        int n = 0;
        void add(const char* name);
        int sorted(TopItem* out, int max) const;
    };
    uint32_t total_ = 0, blocked_ = 0, cached_ = 0, failed_ = 0;
    uint64_t lat_sum_ = 0;
    uint32_t lat_n_ = 0;
    HourBucket hours_[HOURS] = {};
    uint32_t cur_hour_ = 0;
    SpaceSaving top_q_, top_b_;
    QueryEvent ring_[RING] = {};
    int ring_head_ = 0, ring_n_ = 0;
    uint32_t cur_sec_ = 0, cur_sec_count_ = 0, prev_sec_count_ = 0;
    char last_blocked_[96] = "";
};
