#include "bloom.h"
#include "xxhash64.h"
#include <cstring>

uint32_t crc32_ieee_update(uint32_t crc, const uint8_t* p, size_t n) {
    crc = ~crc;
    while (n--) {
        crc ^= *p++;
        for (int b = 0; b < 8; b++) crc = (crc >> 1) ^ (0xEDB88320u & (0u - (crc & 1u)));
    }
    return ~crc;
}
uint32_t crc32_ieee(const uint8_t* p, size_t n) { return crc32_ieee_update(0, p, n); }

uint32_t bloom_index(const char* name, size_t len, uint32_t m_bits, uint32_t i) {
    uint64_t h1 = xxh64(name, len, BLOOM_SEED1), h2 = xxh64(name, len, BLOOM_SEED2);
    return (uint32_t)((h1 + (uint64_t)i * h2) % m_bits);
}

void bloom_add(uint8_t* bits, uint32_t m_bits, uint8_t k, const char* name, size_t len) {
    uint64_t h1 = xxh64(name, len, BLOOM_SEED1), h2 = xxh64(name, len, BLOOM_SEED2);
    for (uint32_t i = 0; i < k; i++) {
        uint32_t idx = (uint32_t)((h1 + (uint64_t)i * h2) % m_bits);
        bits[idx >> 3] |= (uint8_t)(1u << (idx & 7));
    }
}

void bloom_make_header(BloomHeader& h, const uint8_t* bits, uint32_t m_bits, uint8_t k, uint32_t count, uint32_t created) {
    memset(&h, 0, sizeof h);
    memcpy(h.magic, "EHB2", 4);
    h.version = 1;
    h.k = k;
    h.m_bits = m_bits;
    h.count = count;
    h.crc32 = crc32_ieee(bits, m_bits / 8);
    h.created_unix = created;
}

bool BloomView::attach(const uint8_t* base, size_t len) {
    valid_ = false;
    bits_ = nullptr;
    if (!base || len < sizeof(BloomHeader)) return false;
    memcpy(&hdr_, base, sizeof hdr_);
    if (memcmp(hdr_.magic, "EHB2", 4) != 0 || hdr_.version != 1) return false;
    if (hdr_.k < 1 || hdr_.k > 16 || hdr_.m_bits < 64 || (hdr_.m_bits & 7)) return false;
    if ((size_t)hdr_.m_bits / 8 > len - sizeof(BloomHeader)) return false;
    const uint8_t* bits = base + sizeof(BloomHeader);
    if (crc32_ieee(bits, hdr_.m_bits / 8) != hdr_.crc32) return false;
    bits_ = bits;
    valid_ = true;
    return true;
}

bool BloomView::contains(const char* name, size_t len) const {
    if (!valid_) return false;
    uint64_t h1 = xxh64(name, len, BLOOM_SEED1), h2 = xxh64(name, len, BLOOM_SEED2);
    for (uint32_t i = 0; i < hdr_.k; i++) {
        uint32_t idx = (uint32_t)((h1 + (uint64_t)i * h2) % hdr_.m_bits);
        if (!(bits_[idx >> 3] & (1u << (idx & 7)))) return false;
    }
    return true;
}
