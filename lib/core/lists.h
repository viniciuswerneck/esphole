#pragma once
#include <cstddef>
#include <cstdint>
#include "bloom.h"

// Conjunto de domínios: "x.com" casa só o exato; "*.x.com" casa x.com e todos os subdomínios.
class DomainSet {
public:
    static constexpr size_t MAX_ENTRIES = 2000;
    DomainSet();
    ~DomainSet();
    DomainSet(const DomainSet&) = delete;
    DomainSet& operator=(const DomainSet&) = delete;
    bool add(const char* entry);
    bool matches(const char* name) const;
    size_t size() const { return count_; }
    void clear();
    template <class F> void each(F f) const {    // f(const char* entrada) — ex.: "x.com" ou "*.x.com"
        for (size_t i = 0; i < cap_; i++) if (slots_[i]) f(slots_[i]);
    }
private:
    bool find(const char* key) const;
    bool grow();
    char** slots_ = nullptr;
    size_t cap_ = 0, count_ = 0;
};

class RewriteMap {
public:
    static constexpr size_t MAX_ENTRIES = 200;
    RewriteMap() = default;
    ~RewriteMap() { clear(); }
    RewriteMap(const RewriteMap&) = delete;
    RewriteMap& operator=(const RewriteMap&) = delete;
    bool add(const char* name, uint32_t ipv4_be);
    bool lookup(const char* name, uint32_t* ip) const;
    size_t size() const { return count_; }
    void clear();
    const char* name_at(size_t i) const { return items_[i].name; }
    uint32_t ip_at(size_t i) const { return items_[i].ip; }
private:
    struct Item { char* name; uint32_t ip; };
    Item items_[MAX_ENTRIES];
    size_t count_ = 0;
};

bool normalize_domain(const char* in, char* out, size_t cap);   // minúsculas, sem espaços nem ponto final; false se inválido
bool bloom_match_with_parents(const BloomView& b, const char* name);
bool parse_ipv4(const char* s, uint32_t* ip_be);
bool parse_lists_blob(const char* text, size_t len, DomainSet& block, DomainSet& white, RewriteMap& rw);
size_t serialize_lists(const DomainSet& block, const DomainSet& white, const RewriteMap& rw, char* out, size_t cap);
