#include "lists.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>

static uint32_t fnv1a(const char* s) {
    uint32_t h = 2166136261u;
    while (*s) { h ^= (uint8_t)*s++; h *= 16777619u; }
    return h;
}

bool normalize_domain(const char* in, char* out, size_t cap) {
    if (!in || !out || cap < 2) return false;
    while (*in == ' ' || *in == '\t') in++;
    size_t n = strlen(in);
    while (n && (in[n - 1] == ' ' || in[n - 1] == '\t' || in[n - 1] == '\r' || in[n - 1] == '\n')) n--;
    if (n && in[n - 1] == '.') n--;
    size_t start = 0;
    if (n >= 2 && in[0] == '*' && in[1] == '.') start = 2;
    if (n <= start || n - start > 253 || n + 1 > cap) return false;
    size_t label = 0;
    for (size_t i = 0; i < n; i++) {
        char c = in[i];
        if (i < start) { out[i] = c; continue; }
        if (c >= 'A' && c <= 'Z') c = (char)(c + 32);
        if (c == '.') {
            if (label == 0) return false;
            label = 0;
        } else if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-' || c == '_') {
            if (++label > 63) return false;
        } else {
            return false;
        }
        out[i] = c;
    }
    if (label == 0) return false;
    out[n] = 0;
    return true;
}

DomainSet::DomainSet() {}
DomainSet::~DomainSet() { clear(); }

void DomainSet::clear() {
    for (size_t i = 0; i < cap_; i++) free(slots_[i]);
    free(slots_);
    slots_ = nullptr;
    cap_ = count_ = 0;
}

bool DomainSet::find(const char* key) const {
    if (!cap_) return false;
    for (size_t i = fnv1a(key) & (cap_ - 1);; i = (i + 1) & (cap_ - 1)) {
        if (!slots_[i]) return false;
        if (strcmp(slots_[i], key) == 0) return true;
    }
}

bool DomainSet::grow() {
    size_t ncap = cap_ ? cap_ * 2 : 64;
    char** ns = (char**)calloc(ncap, sizeof(char*));
    if (!ns) return false;
    for (size_t i = 0; i < cap_; i++) {
        if (!slots_[i]) continue;
        size_t j = fnv1a(slots_[i]) & (ncap - 1);
        while (ns[j]) j = (j + 1) & (ncap - 1);
        ns[j] = slots_[i];
    }
    free(slots_);
    slots_ = ns;
    cap_ = ncap;
    return true;
}

bool DomainSet::add(const char* entry) {
    char key[256];
    if (!normalize_domain(entry, key, sizeof key)) return false;
    if (count_ >= MAX_ENTRIES || find(key)) return false;
    if ((count_ + 1) * 4 > cap_ * 3 && !grow()) return false;
    size_t len = strlen(key);
    char* s = (char*)malloc(len + 1);
    if (!s) return false;
    memcpy(s, key, len + 1);
    size_t i = fnv1a(s) & (cap_ - 1);
    while (slots_[i]) i = (i + 1) & (cap_ - 1);
    slots_[i] = s;
    count_++;
    return true;
}

bool DomainSet::matches(const char* name) const {
    if (!count_ || !name || !*name) return false;
    if (find(name)) return true;
    char key[256] = "*.";
    for (const char* s = name; s; ) {
        size_t len = strlen(s);
        if (len > 253) return false;
        memcpy(key + 2, s, len + 1);
        if (find(key)) return true;
        s = strchr(s, '.');
        if (s) s++;
    }
    return false;
}

void RewriteMap::clear() {
    for (size_t i = 0; i < count_; i++) free(items_[i].name);
    count_ = 0;
}

bool RewriteMap::add(const char* name, uint32_t ipv4_be) {
    char key[256];
    if (count_ >= MAX_ENTRIES || !normalize_domain(name, key, sizeof key) || key[0] == '*') return false;
    uint32_t tmp;
    if (lookup(key, &tmp)) return false;
    size_t len = strlen(key);
    char* s = (char*)malloc(len + 1);
    if (!s) return false;
    memcpy(s, key, len + 1);
    items_[count_++] = {s, ipv4_be};
    return true;
}

bool RewriteMap::lookup(const char* name, uint32_t* ip) const {
    for (size_t i = 0; i < count_; i++)
        if (strcmp(items_[i].name, name) == 0) { if (ip) *ip = items_[i].ip; return true; }
    return false;
}

bool bloom_match_with_parents(const BloomView& b, const char* name) {
    if (!b.valid() || !name) return false;
    for (const char* s = name; s && strchr(s, '.'); ) {   // pelo menos 2 labels; nunca o TLD sozinho
        if (b.contains(s, strlen(s))) return true;
        s = strchr(s, '.') + 1;
    }
    return false;
}

bool parse_ipv4(const char* s, uint32_t* ip_be) {
    if (!s) return false;
    uint8_t b[4];
    for (int i = 0; i < 4; i++) {
        if (*s < '0' || *s > '9') return false;
        unsigned v = 0; int digits = 0;
        while (*s >= '0' && *s <= '9') { v = v * 10 + (unsigned)(*s++ - '0'); if (++digits > 3) return false; }
        if (v > 255) return false;
        b[i] = (uint8_t)v;
        if (i < 3) { if (*s != '.') return false; s++; }
    }
    while (*s == ' ' || *s == '\r' || *s == '\t') s++;
    if (*s) return false;
    memcpy(ip_be, b, 4);
    return true;
}

bool parse_lists_blob(const char* text, size_t len, DomainSet& block, DomainSet& white, RewriteMap& rw) {
    if (!text) return false;
    block.clear(); white.clear(); rw.clear();
    char line[300];
    size_t i = 0;
    while (i < len) {
        size_t j = i;
        while (j < len && text[j] != '\n') j++;
        size_t n = j - i;
        if (n >= 3 && n < sizeof line && text[i + 1] == ' ') {
            memcpy(line, text + i, n);
            line[n] = 0;
            char kind = line[0];
            char* val = line + 2;
            if (kind == 'B') block.add(val);
            else if (kind == 'W') white.add(val);
            else if (kind == 'R') {
                char* comma = strchr(val, ',');
                uint32_t ip;
                if (comma) { *comma = 0; if (parse_ipv4(comma + 1, &ip)) rw.add(val, ip); }
            }
        }
        i = j + 1;
    }
    return true;
}

size_t serialize_lists(const DomainSet& block, const DomainSet& white, const RewriteMap& rw, char* out, size_t cap) {
    size_t pos = 0;
    bool overflow = false;
    auto put = [&](char kind, const char* s) {
        int n = snprintf(out + pos, cap > pos ? cap - pos : 0, "%c %s\n", kind, s);
        if (n < 0 || pos + (size_t)n >= cap) { overflow = true; return; }
        pos += (size_t)n;
    };
    block.each([&](const char* s) { if (!overflow) put('B', s); });
    white.each([&](const char* s) { if (!overflow) put('W', s); });
    for (size_t i = 0; i < rw.size() && !overflow; i++) {
        uint32_t ip = rw.ip_at(i);
        const uint8_t* b = (const uint8_t*)&ip;
        char v[300];
        snprintf(v, sizeof v, "%s,%u.%u.%u.%u", rw.name_at(i), b[0], b[1], b[2], b[3]);
        put('R', v);
    }
    return overflow ? 0 : pos;
}
