#pragma once
#include <cstddef>
#include <cstdint>
#include "dns_msg.h"

static constexpr uint32_t CACHE_TTL_MIN = 30, CACHE_TTL_MAX = 3600, CACHE_NEG_TTL_MAX = 300;

class DnsCache {
public:
    explicit DnsCache(size_t byte_budget);
    ~DnsCache();
    DnsCache(const DnsCache&) = delete;
    DnsCache& operator=(const DnsCache&) = delete;
    void put(const Question& q, const uint8_t* resp, size_t n, uint32_t now_s);
    size_t get(const Question& q, uint16_t id, uint32_t now_s, uint8_t* out, size_t cap);
    void clear();
    size_t bytes() const { return bytes_; }
    size_t entries() const { return entries_; }
    uint32_t hits() const { return hits_; }
    uint32_t misses() const { return misses_; }
private:
    struct Entry;
    static constexpr size_t BUCKETS = 256;
    Entry* find(const Question& q, uint32_t h) const;
    void unlink(Entry* e);
    void remove(Entry* e);
    size_t budget_, bytes_ = 0, entries_ = 0;
    uint32_t hits_ = 0, misses_ = 0;
    Entry* head_ = nullptr;   // mais recente
    Entry* tail_ = nullptr;   // menos recente
    Entry* buckets_[BUCKETS] = {};
};
