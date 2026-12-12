#include "stats.h"
#include <cstdio>
#include <cstring>

namespace {
struct SavedV1 {
    char magic[4];
    uint8_t version;
    uint8_t pad[3];
    uint32_t total, blocked, cached, failed;
    uint64_t lat_sum;
    uint32_t lat_n;
    uint32_t cur_hour;
    HourBucket hours[Stats::HOURS];
    TopItem top_q[Stats::SAVED_TOP];
    TopItem top_b[Stats::SAVED_TOP];
};
constexpr uint8_t SAVE_VERSION = 1;

void copy_name(char* dst, const char* src) { snprintf(dst, 96, "%s", src); }
}  // namespace

void Stats::SpaceSaving::add(const char* name) {
    char key[96];
    copy_name(key, name);
    int min_i = -1;
    for (int i = 0; i < n; i++) {
        if (strcmp(items[i].name, key) == 0) { items[i].count++; return; }
        if (min_i < 0 || items[i].count < items[min_i].count) min_i = i;
    }
    if (n < TOP) { copy_name(items[n].name, key); items[n].count = 1; n++; return; }
    copy_name(items[min_i].name, key);
    items[min_i].count++;
}

int Stats::SpaceSaving::sorted(TopItem* out, int max) const {
    int idx[TOP];
    for (int i = 0; i < n; i++) idx[i] = i;
    for (int i = 1; i < n; i++)                           // inserção: n ≤ 20
        for (int j = i; j > 0 && items[idx[j]].count > items[idx[j - 1]].count; j--) {
            int t = idx[j]; idx[j] = idx[j - 1]; idx[j - 1] = t;
        }
    int m = n < max ? n : max;
    for (int i = 0; i < m; i++) out[i] = items[idx[i]];
    return m;
}

void Stats::tick_hour(uint32_t hour_index) {
    if (cur_hour_ == 0 || hour_index < cur_hour_) { cur_hour_ = hour_index; return; }
    uint32_t delta = hour_index - cur_hour_;
    if (!delta) return;
    if (delta >= (uint32_t)HOURS) {
        memset(hours_, 0, sizeof hours_);
    } else {
        memmove(hours_, hours_ + delta, (HOURS - delta) * sizeof(HourBucket));
        memset(hours_ + (HOURS - delta), 0, delta * sizeof(HourBucket));
    }
    cur_hour_ = hour_index;
}

void Stats::record(const QueryEvent& e) {
    total_++;
    HourBucket& h = hours_[HOURS - 1];
    h.q++;
    h.lat_sum += e.latency_ms;
    switch (e.outcome) {
        case Outcome::Blocked: blocked_++; h.b++; top_b_.add(e.name); copy_name(last_blocked_, e.name); break;
        case Outcome::Cached: cached_++; h.c++; break;
        case Outcome::Failed: failed_++; break;
        default: break;
    }
    top_q_.add(e.name);
    lat_sum_ += e.latency_ms;
    lat_n_++;

    ring_[ring_head_] = e;
    ring_[ring_head_].name[sizeof(e.name) - 1] = 0;
    ring_head_ = (ring_head_ + 1) % RING;
    if (ring_n_ < RING) ring_n_++;

    if (e.unix_time != cur_sec_) {
        prev_sec_count_ = (e.unix_time == cur_sec_ + 1) ? cur_sec_count_ : 0;
        cur_sec_ = e.unix_time;
        cur_sec_count_ = 0;
    }
    cur_sec_count_++;
}

void Stats::reset() {
    total_ = blocked_ = cached_ = failed_ = 0;
    lat_sum_ = 0;
    lat_n_ = 0;
    memset(hours_, 0, sizeof hours_);
    cur_hour_ = 0;
    memset(&top_q_, 0, sizeof top_q_);
    memset(&top_b_, 0, sizeof top_b_);
    memset(ring_, 0, sizeof ring_);
    ring_head_ = ring_n_ = 0;
    cur_sec_ = cur_sec_count_ = prev_sec_count_ = 0;
    last_blocked_[0] = 0;
}

uint32_t Stats::day_queries() const { uint32_t s = 0; for (auto& h : hours_) s += h.q; return s; }
uint32_t Stats::day_blocked() const { uint32_t s = 0; for (auto& h : hours_) s += h.b; return s; }
int Stats::top_queried(TopItem* out, int max) const { return top_q_.sorted(out, max); }
int Stats::top_blocked(TopItem* out, int max) const { return top_b_.sorted(out, max); }

int Stats::recent(QueryEvent* out, int max) const {
    int m = ring_n_ < max ? ring_n_ : max;
    for (int i = 0; i < m; i++) out[i] = ring_[(ring_head_ - 1 - i + RING) % RING];
    return m;
}

size_t Stats::saved_size() { return sizeof(SavedV1); }

size_t Stats::save(uint8_t* out, size_t cap) const {
    if (!out || cap < sizeof(SavedV1)) return 0;
    static SavedV1 s;   // ~2,5 KB: fora da pilha (as tarefas do ESP32 têm 4 KB)
    memset(&s, 0, sizeof s);
    memcpy(s.magic, "EHST", 4);
    s.version = SAVE_VERSION;
    s.total = total_; s.blocked = blocked_; s.cached = cached_; s.failed = failed_;
    s.lat_sum = lat_sum_; s.lat_n = lat_n_; s.cur_hour = cur_hour_;
    memcpy(s.hours, hours_, sizeof hours_);
    top_q_.sorted(s.top_q, SAVED_TOP);
    top_b_.sorted(s.top_b, SAVED_TOP);
    memcpy(out, &s, sizeof s);
    return sizeof s;
}

bool Stats::load(const uint8_t* in, size_t n) {
    if (!in || n != sizeof(SavedV1)) return false;
    static SavedV1 s;
    memcpy(&s, in, sizeof s);
    if (memcmp(s.magic, "EHST", 4) != 0 || s.version != SAVE_VERSION) return false;
    reset();   // nunca "*this = Stats()": isso cria ~10 KB na pilha
    total_ = s.total; blocked_ = s.blocked; cached_ = s.cached; failed_ = s.failed;
    lat_sum_ = s.lat_sum; lat_n_ = s.lat_n; cur_hour_ = s.cur_hour;
    memcpy(hours_, s.hours, sizeof hours_);
    for (int i = 0; i < SAVED_TOP; i++) {
        if (s.top_q[i].count) { s.top_q[i].name[95] = 0; top_q_.items[top_q_.n++] = s.top_q[i]; }
        if (s.top_b[i].count) { s.top_b[i].name[95] = 0; top_b_.items[top_b_.n++] = s.top_b[i]; }
    }
    return true;
}
