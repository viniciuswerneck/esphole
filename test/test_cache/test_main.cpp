#include <unity.h>
#include <cstring>
#include <string>
#include <vector>
#include "cache.h"

void setUp() {}
void tearDown() {}

using Bytes = std::vector<uint8_t>;
static void u16(Bytes& b, uint16_t v) { b.push_back(v >> 8); b.push_back(v & 0xFF); }
static void u32(Bytes& b, uint32_t v) { u16(b, v >> 16); u16(b, v & 0xFFFF); }
static uint32_t r32(const uint8_t* p) { return ((uint32_t)p[0] << 24) | (p[1] << 16) | (p[2] << 8) | p[3]; }
static void name(Bytes& b, const std::string& s) {
    size_t i = 0;
    while (i < s.size()) { size_t j = s.find('.', i); if (j == std::string::npos) j = s.size();
        b.push_back(j - i); b.insert(b.end(), s.begin() + i, s.begin() + j); i = j + 1; }
    b.push_back(0);
}
static Bytes query(const std::string& n) {
    Bytes b; u16(b, 0x1111); u16(b, 0x0100); u16(b, 1); u16(b, 0); u16(b, 0); u16(b, 0);
    name(b, n); u16(b, QT_A); u16(b, 1); return b;
}
static Bytes resp(const std::string& n, uint32_t ttl, uint8_t rcode = 0, uint16_t pad = 0, bool tc = false) {
    Bytes b; u16(b, 0x9999); u16(b, 0x8180 | rcode | (tc ? 0x0200 : 0)); u16(b, 1); u16(b, 1); u16(b, 0); u16(b, 0);
    name(b, n); u16(b, QT_A); u16(b, 1);
    u16(b, 0xC00C); u16(b, pad ? 16 : QT_A); u16(b, 1); u32(b, ttl);
    uint16_t rdlen = pad ? pad : 4; u16(b, rdlen); for (int i = 0; i < rdlen; i++) b.push_back(1);
    return b;
}
static Question qof(const std::string& n) { Bytes b = query(n); Question q; parse_query(b.data(), b.size(), q); return q; }
static size_t ttl_off(const std::string& n) { return 12 + n.size() + 2 + 4 + 6; }

void test_hit_sets_id_and_ages_ttl() {
    DnsCache c(96 * 1024); Question q = qof("x.com"); Bytes r = resp("x.com", 300);
    c.put(q, r.data(), r.size(), 0);
    uint8_t out[DNS_BUF];
    size_t n = c.get(q, 0xABCD, 100, out, sizeof out);
    TEST_ASSERT_EQUAL(r.size(), n);
    TEST_ASSERT_EQUAL_HEX16(0xABCD, get_id(out));
    TEST_ASSERT_EQUAL(200, r32(out + ttl_off("x.com")));
    TEST_ASSERT_EQUAL(1, c.hits());
    TEST_ASSERT_EQUAL(0, c.get(qof("y.com"), 1, 100, out, sizeof out));
    TEST_ASSERT_EQUAL(1, c.misses());
}
void test_expire() {
    DnsCache c(96 * 1024); Question q = qof("x.com"); Bytes r = resp("x.com", 300);
    c.put(q, r.data(), r.size(), 0); uint8_t out[DNS_BUF];
    TEST_ASSERT_EQUAL(0, c.get(q, 1, 300, out, sizeof out));
    TEST_ASSERT_EQUAL(0, c.entries());
}
void test_min_ttl_clamp_30() {
    DnsCache c(96 * 1024); Question q = qof("x.com"); Bytes r = resp("x.com", 5);
    c.put(q, r.data(), r.size(), 0); uint8_t out[DNS_BUF];
    TEST_ASSERT_TRUE(c.get(q, 1, 20, out, sizeof out) > 0);
    TEST_ASSERT_EQUAL(0, c.get(q, 1, 30, out, sizeof out));
}
void test_max_ttl_clamp() {
    DnsCache c(96 * 1024); Question q = qof("x.com"); Bytes r = resp("x.com", 86400);
    c.put(q, r.data(), r.size(), 0); uint8_t out[DNS_BUF];
    TEST_ASSERT_TRUE(c.get(q, 1, 3599, out, sizeof out) > 0);
    TEST_ASSERT_EQUAL(0, c.get(q, 1, 3600, out, sizeof out));
}
void test_budget_evicts_lru() {
    DnsCache c(1024); uint8_t out[DNS_BUF];
    Question a = qof("a.com"), b = qof("b.com"), d = qof("d.com");
    Bytes ra = resp("a.com", 300, 0, 360), rb = resp("b.com", 300, 0, 360), rd = resp("d.com", 300, 0, 360);
    TEST_ASSERT_TRUE(ra.size() >= 390 && ra.size() <= 410);
    c.put(a, ra.data(), ra.size(), 0); c.put(b, rb.data(), rb.size(), 0);
    TEST_ASSERT_EQUAL(2, c.entries());
    TEST_ASSERT_TRUE(c.get(a, 1, 1, out, sizeof out) > 0);   // renova "a"
    c.put(d, rd.data(), rd.size(), 1);
    TEST_ASSERT_TRUE(c.bytes() <= 1024);
    TEST_ASSERT_EQUAL(0, c.get(b, 1, 2, out, sizeof out));    // "b" era o LRU
    TEST_ASSERT_TRUE(c.get(a, 1, 2, out, sizeof out) > 0);
    TEST_ASSERT_TRUE(c.get(d, 1, 2, out, sizeof out) > 0);
}
void test_skip_servfail_and_tc() {
    DnsCache c(96 * 1024); Question q = qof("x.com");
    Bytes sf = resp("x.com", 300, RC_SERVFAIL); c.put(q, sf.data(), sf.size(), 0);
    Bytes tc = resp("x.com", 300, 0, 0, true); c.put(q, tc.data(), tc.size(), 0);
    TEST_ASSERT_EQUAL(0, c.entries());
}
void test_replace_same_key() {
    DnsCache c(96 * 1024); Question q = qof("x.com"); uint8_t out[DNS_BUF];
    Bytes r1 = resp("x.com", 300), r2 = resp("x.com", 600);
    c.put(q, r1.data(), r1.size(), 0); c.put(q, r2.data(), r2.size(), 0);
    TEST_ASSERT_EQUAL(1, c.entries());
    c.get(q, 1, 0, out, sizeof out);
    TEST_ASSERT_EQUAL(600, r32(out + ttl_off("x.com")));
}
void test_get_respects_cap() {
    DnsCache c(96 * 1024); Question q = qof("x.com"); Bytes r = resp("x.com", 300); uint8_t out[8];
    c.put(q, r.data(), r.size(), 0);
    TEST_ASSERT_EQUAL(0, c.get(q, 1, 0, out, sizeof out));
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_hit_sets_id_and_ages_ttl); RUN_TEST(test_expire); RUN_TEST(test_min_ttl_clamp_30);
    RUN_TEST(test_max_ttl_clamp); RUN_TEST(test_budget_evicts_lru); RUN_TEST(test_skip_servfail_and_tc);
    RUN_TEST(test_replace_same_key); RUN_TEST(test_get_respects_cap);
    return UNITY_END();
}
