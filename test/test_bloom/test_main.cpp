#include <unity.h>
#include <cstring>
#include <vector>
#include "xxhash64.h"
#include "bloom.h"
#include "vectors.h"

void setUp() {}
void tearDown() {}

static std::vector<uint8_t> make_filter(uint32_t m, uint8_t k, std::vector<const char*> names) {
    std::vector<uint8_t> buf(64 + m / 8, 0);
    for (auto n : names) bloom_add(buf.data() + 64, m, k, n, strlen(n));
    BloomHeader h;
    bloom_make_header(h, buf.data() + 64, m, k, names.size(), 0);
    memcpy(buf.data(), &h, 64);
    return buf;
}

void test_xxh64_vectors() {
    TEST_ASSERT_EQUAL_HEX64(0xEF46DB3751D8E999ULL, xxh64("", 0, 0));
    TEST_ASSERT_EQUAL_HEX64(0xD24EC4F1A98C6E5BULL, xxh64("a", 1, 0));
    TEST_ASSERT_EQUAL_HEX64(0x44BC2CF5AD770999ULL, xxh64("abc", 3, 0));
    const char* s = "Nobody inspects the spammish repetition";  // > 32 bytes: caminho longo
    TEST_ASSERT_EQUAL_HEX64(0xFBCEA83C8A378BF1ULL, xxh64(s, strlen(s), 0));
}

void test_bloom_roundtrip() {
    auto f = make_filter(8192, 7, {"doubleclick.net", "ads.x.com"});
    BloomView v;
    TEST_ASSERT_TRUE(v.attach(f.data(), f.size()));
    TEST_ASSERT_TRUE(v.contains("doubleclick.net", 15));
    TEST_ASSERT_TRUE(v.contains("ads.x.com", 9));
    TEST_ASSERT_FALSE(v.contains("github.com", 10));
    TEST_ASSERT_EQUAL(2, v.header().count);
}

void test_bloom_rejects_bad_magic() {
    auto f = make_filter(8192, 7, {"doubleclick.net"});
    memcpy(f.data(), "XXXX", 4);
    BloomView v;
    TEST_ASSERT_FALSE(v.attach(f.data(), f.size()));
    TEST_ASSERT_FALSE(v.valid());
    TEST_ASSERT_FALSE(v.contains("doubleclick.net", 15));
}

void test_bloom_rejects_bad_crc() {
    auto f = make_filter(8192, 7, {"doubleclick.net"});
    f[100] ^= 0x55;
    BloomView v;
    TEST_ASSERT_FALSE(v.attach(f.data(), f.size()));
}

void test_bloom_rejects_short_buffer() {
    auto f = make_filter(8192, 7, {"doubleclick.net"});
    BloomView v;
    TEST_ASSERT_FALSE(v.attach(f.data(), 64 + 100));
    TEST_ASSERT_FALSE(v.attach(f.data(), 10));
}

void test_bloom_python_vectors() {
    for (size_t t = 0; t < sizeof(VECTORS) / sizeof(VECTORS[0]); t++) {
        const BloomVector& bv = VECTORS[t];
        for (uint32_t i = 0; i < VEC_K; i++)
            TEST_ASSERT_EQUAL_UINT32_MESSAGE(bv.idx[i], bloom_index(bv.name, strlen(bv.name), VEC_M, i), bv.name);
    }
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_xxh64_vectors);
    RUN_TEST(test_bloom_roundtrip);
    RUN_TEST(test_bloom_rejects_bad_magic);
    RUN_TEST(test_bloom_rejects_bad_crc);
    RUN_TEST(test_bloom_rejects_short_buffer);
    RUN_TEST(test_bloom_python_vectors);
    return UNITY_END();
}
