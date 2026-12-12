#pragma once
#include <cstddef>
#include <cstdint>

static constexpr uint64_t BLOOM_SEED1 = 0x45534850ULL;  // "ESHP"
static constexpr uint64_t BLOOM_SEED2 = 0x484F4C45ULL;  // "HOLE"

struct BloomHeader {
    char magic[4];          // "EHB2"
    uint16_t version;       // 1
    uint8_t k;
    uint8_t pad;
    uint32_t m_bits;
    uint32_t count;
    uint32_t crc32;         // CRC32 IEEE dos m_bits/8 bytes de dados
    uint32_t created_unix;
    uint8_t reserved[40];
};
static_assert(sizeof(BloomHeader) == 64, "BloomHeader precisa ter 64 bytes");

uint32_t crc32_ieee(const uint8_t* p, size_t n);
uint32_t crc32_ieee_update(uint32_t crc, const uint8_t* p, size_t n);  // crc inicial 0
uint32_t bloom_index(const char* name, size_t len, uint32_t m_bits, uint32_t i);
void bloom_add(uint8_t* bits, uint32_t m_bits, uint8_t k, const char* name, size_t len);
void bloom_make_header(BloomHeader& h, const uint8_t* bits, uint32_t m_bits, uint8_t k, uint32_t count, uint32_t created);

class BloomView {
public:
    bool attach(const uint8_t* base, size_t len);
    bool valid() const { return valid_; }
    bool contains(const char* name, size_t len) const;
    const BloomHeader& header() const { return hdr_; }
private:
    BloomHeader hdr_{};
    const uint8_t* bits_ = nullptr;
    bool valid_ = false;
};
