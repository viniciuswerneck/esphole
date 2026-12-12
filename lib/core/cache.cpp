#include "cache.h"
#include <cstdlib>
#include <cstring>

struct DnsCache::Entry {
    Entry* prev;
    Entry* next;
    Entry* hnext;
    uint32_t hash;
    uint32_t stored_s;
    uint32_t expire_s;
    uint16_t len;
    uint16_t qtype;
    uint16_t qclass;
    uint8_t name_len;
    uint8_t data[1];   // name (name_len bytes) + resposta (len bytes)
    size_t cost() const { return sizeof(Entry) + name_len + len; }
};

static uint32_t key_hash(const Question& q) {
    uint32_t h = 2166136261u;
    for (uint8_t i = 0; i < q.name_len; i++) { h ^= (uint8_t)q.name[i]; h *= 16777619u; }
    h ^= q.qtype; h *= 16777619u;
    h ^= q.qclass; h *= 16777619u;
    return h;
}

DnsCache::DnsCache(size_t byte_budget) : budget_(byte_budget) {}
DnsCache::~DnsCache() { clear(); }

void DnsCache::clear() {
    while (tail_) remove(tail_);
}

DnsCache::Entry* DnsCache::find(const Question& q, uint32_t h) const {
    for (Entry* e = buckets_[h % BUCKETS]; e; e = e->hnext)
        if (e->hash == h && e->qtype == q.qtype && e->qclass == q.qclass && e->name_len == q.name_len &&
            memcmp(e->data, q.name, q.name_len) == 0)
            return e;
    return nullptr;
}

void DnsCache::unlink(Entry* e) {
    if (e->prev) e->prev->next = e->next; else head_ = e->next;
    if (e->next) e->next->prev = e->prev; else tail_ = e->prev;
    e->prev = e->next = nullptr;
}

void DnsCache::remove(Entry* e) {
    unlink(e);
    Entry** pp = &buckets_[e->hash % BUCKETS];
    while (*pp != e) pp = &(*pp)->hnext;
    *pp = e->hnext;
    bytes_ -= e->cost();
    entries_--;
    free(e);
}

void DnsCache::put(const Question& q, const uint8_t* resp, size_t n, uint32_t now_s) {
    if (!resp || n < 12 || n > DNS_BUF || get_tc(resp)) return;
    uint8_t rc = get_rcode(resp);
    if (rc != RC_NOERROR && rc != RC_NXDOMAIN) return;
    bool ok = false;
    uint32_t ttl = min_ttl(resp, n, &ok);
    if (!ok) return;
    if (ttl < CACHE_TTL_MIN) ttl = CACHE_TTL_MIN;
    if (ttl > CACHE_TTL_MAX) ttl = CACHE_TTL_MAX;
    if (rc == RC_NXDOMAIN && ttl > CACHE_NEG_TTL_MAX) ttl = CACHE_NEG_TTL_MAX;

    uint32_t h = key_hash(q);
    if (Entry* old = find(q, h)) remove(old);
    size_t cost = sizeof(Entry) + q.name_len + n;
    if (cost > budget_) return;
    while (bytes_ + cost > budget_ && tail_) remove(tail_);

    Entry* e = (Entry*)malloc(cost);
    if (!e) return;
    e->hash = h;
    e->stored_s = now_s;
    e->expire_s = now_s + ttl;
    e->len = (uint16_t)n;
    e->qtype = q.qtype;
    e->qclass = q.qclass;
    e->name_len = q.name_len;
    memcpy(e->data, q.name, q.name_len);
    memcpy(e->data + q.name_len, resp, n);
    e->prev = nullptr;
    e->next = head_;
    if (head_) head_->prev = e; else tail_ = e;
    head_ = e;
    e->hnext = buckets_[h % BUCKETS];
    buckets_[h % BUCKETS] = e;
    bytes_ += cost;
    entries_++;
}

size_t DnsCache::get(const Question& q, uint16_t id, uint32_t now_s, uint8_t* out, size_t cap) {
    Entry* e = find(q, key_hash(q));
    if (!e) { misses_++; return 0; }
    if (now_s >= e->expire_s) { remove(e); misses_++; return 0; }
    if (e->len > cap) { misses_++; return 0; }
    memcpy(out, e->data + e->name_len, e->len);
    set_id(out, id);
    age_ttls(out, e->len, now_s - e->stored_s);
    unlink(e);
    e->next = head_;
    if (head_) head_->prev = e; else tail_ = e;
    head_ = e;
    hits_++;
    return e->len;
}
