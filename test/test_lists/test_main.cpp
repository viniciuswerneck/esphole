#include <unity.h>
#include <cstring>
#include <cstdio>
#include <vector>
#include "lists.h"

void setUp() {}
void tearDown() {}

void test_exact() {
    DomainSet s; TEST_ASSERT_TRUE(s.add("Ads.com"));
    TEST_ASSERT_TRUE(s.matches("ads.com"));
    TEST_ASSERT_FALSE(s.matches("x.ads.com"));
    TEST_ASSERT_FALSE(s.matches("ads.co"));
}
void test_wildcard() {
    DomainSet s; TEST_ASSERT_TRUE(s.add("*.ads.com"));
    TEST_ASSERT_TRUE(s.matches("ads.com"));
    TEST_ASSERT_TRUE(s.matches("a.b.ads.com"));
    TEST_ASSERT_FALSE(s.matches("badads.com"));
    TEST_ASSERT_FALSE(s.matches("com"));
}
void test_invalid_entries() {
    DomainSet s;
    TEST_ASSERT_FALSE(s.add(""));
    TEST_ASSERT_FALSE(s.add("*."));
    TEST_ASSERT_FALSE(s.add("a b.com"));
    TEST_ASSERT_TRUE(s.add("ok.com"));
    TEST_ASSERT_FALSE(s.add("ok.com"));   // duplicada não conta
    TEST_ASSERT_EQUAL(1, s.size());
}
void test_limit_2000() {
    DomainSet s; char buf[32];
    for (int i = 0; i < 2000; i++) { snprintf(buf, sizeof buf, "d%d.com", i); TEST_ASSERT_TRUE(s.add(buf)); }
    TEST_ASSERT_FALSE(s.add("d2000.com"));
    TEST_ASSERT_EQUAL(2000, s.size());
    TEST_ASSERT_TRUE(s.matches("d1999.com"));
    s.clear(); TEST_ASSERT_EQUAL(0, s.size()); TEST_ASSERT_FALSE(s.matches("d1.com"));
}
void test_rewrite_lookup() {
    RewriteMap m; uint32_t ip;
    TEST_ASSERT_TRUE(parse_ipv4("192.168.0.10", &ip));
    TEST_ASSERT_TRUE(m.add("NAS.casa", ip));
    uint32_t got = 0;
    TEST_ASSERT_TRUE(m.lookup("nas.casa", &got)); TEST_ASSERT_EQUAL_HEX32(ip, got);
    const uint8_t* b = (const uint8_t*)&got;
    TEST_ASSERT_EQUAL(192, b[0]); TEST_ASSERT_EQUAL(10, b[3]);
    TEST_ASSERT_FALSE(m.lookup("x.nas.casa", &got));
    TEST_ASSERT_FALSE(parse_ipv4("300.1.1.1", &ip));
    TEST_ASSERT_FALSE(parse_ipv4("1.2.3", &ip));
}
void test_parents_bloom() {
    const uint32_t m = 8192; std::vector<uint8_t> f(64 + m / 8, 0);
    bloom_add(f.data() + 64, m, 7, "ads.exemplo.com", 15);
    bloom_add(f.data() + 64, m, 7, "com", 3);              // mesmo se o TLD estiver no filtro, não pode casar
    BloomHeader h; bloom_make_header(h, f.data() + 64, m, 7, 2, 0); memcpy(f.data(), &h, 64);
    BloomView v; TEST_ASSERT_TRUE(v.attach(f.data(), f.size()));
    TEST_ASSERT_TRUE(bloom_match_with_parents(v, "x.y.ads.exemplo.com"));
    TEST_ASSERT_TRUE(bloom_match_with_parents(v, "ads.exemplo.com"));
    TEST_ASSERT_FALSE(bloom_match_with_parents(v, "exemplo.com"));
    TEST_ASSERT_FALSE(bloom_match_with_parents(v, "github.com"));
}
void test_blob_roundtrip() {
    const char* txt = "B *.ads.com\nW ok.ads.com\nR nas.casa,192.168.0.10\nlixo\nB \nR semip.com\nB track.net\r\n";
    DomainSet b, w; RewriteMap r;
    TEST_ASSERT_TRUE(parse_lists_blob(txt, strlen(txt), b, w, r));
    TEST_ASSERT_EQUAL(2, b.size()); TEST_ASSERT_EQUAL(1, w.size()); TEST_ASSERT_EQUAL(1, r.size());
    TEST_ASSERT_TRUE(b.matches("track.net"));
    char out[1024]; size_t n = serialize_lists(b, w, r, out, sizeof out);
    TEST_ASSERT_TRUE(n > 0);
    DomainSet b2, w2; RewriteMap r2;
    TEST_ASSERT_TRUE(parse_lists_blob(out, n, b2, w2, r2));
    TEST_ASSERT_EQUAL(2, b2.size()); TEST_ASSERT_EQUAL(1, w2.size()); TEST_ASSERT_EQUAL(1, r2.size());
    TEST_ASSERT_TRUE(b2.matches("x.ads.com")); TEST_ASSERT_TRUE(w2.matches("ok.ads.com"));
    TEST_ASSERT_EQUAL(0, serialize_lists(b, w, r, out, 10));   // não cabe → 0
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_exact); RUN_TEST(test_wildcard); RUN_TEST(test_invalid_entries); RUN_TEST(test_limit_2000);
    RUN_TEST(test_rewrite_lookup); RUN_TEST(test_parents_bloom); RUN_TEST(test_blob_roundtrip);
    return UNITY_END();
}
