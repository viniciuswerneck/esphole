#include <unity.h>
#include <cstring>
#include <string>
#include <vector>
#include "dns_msg.h"

void setUp() {}
void tearDown() {}

using Bytes = std::vector<uint8_t>;
static void u16(Bytes& b, uint16_t v) { b.push_back(v >> 8); b.push_back(v & 0xFF); }
static void u32(Bytes& b, uint32_t v) { u16(b, v >> 16); u16(b, v & 0xFFFF); }
static uint16_t r16(const uint8_t* p) { return (p[0] << 8) | p[1]; }
static uint32_t r32(const uint8_t* p) { return ((uint32_t)r16(p) << 16) | r16(p + 2); }
static void name(Bytes& b, const std::string& s) {
    size_t i = 0;
    while (i < s.size()) {
        size_t j = s.find('.', i);
        if (j == std::string::npos) j = s.size();
        b.push_back((uint8_t)(j - i));
        b.insert(b.end(), s.begin() + i, s.begin() + j);
        i = j + 1;
    }
    b.push_back(0);
}
static Bytes header(uint16_t id, uint16_t flags, uint16_t qd, uint16_t an, uint16_t ns, uint16_t ar) {
    Bytes b; u16(b, id); u16(b, flags); u16(b, qd); u16(b, an); u16(b, ns); u16(b, ar); return b;
}
static Bytes query(const std::string& n, uint16_t qtype, bool edns = false) {
    Bytes b = header(0x1234, 0x0100, 1, 0, 0, edns ? 1 : 0);
    name(b, n); u16(b, qtype); u16(b, 1);
    if (edns) { b.push_back(0); u16(b, QT_OPT); u16(b, 1232); u32(b, 0); u16(b, 0); }
    return b;
}
static ParseResult parse(const Bytes& b, Question& q) { return parse_query(b.data(), b.size(), q); }

void test_parse_simple_a() {
    Question q; Bytes b = query("GitHub.COM", QT_A);
    TEST_ASSERT_TRUE(parse(b, q) == ParseResult::Ok);
    TEST_ASSERT_EQUAL_STRING("github.com", q.name);
    TEST_ASSERT_EQUAL(10, q.name_len);
    TEST_ASSERT_EQUAL(QT_A, q.qtype);
    TEST_ASSERT_EQUAL(1, q.qclass);
    TEST_ASSERT_EQUAL(12 + 12 + 4, q.end);
}
void test_parse_accepts_edns() { Question q; TEST_ASSERT_TRUE(parse(query("a.com", QT_A, true), q) == ParseResult::Ok); }
void test_parse_drop_truncated() { Question q; Bytes b = query("a.com", QT_A); b.resize(11); TEST_ASSERT_TRUE(parse(b, q) == ParseResult::Drop); }
void test_parse_drop_truncated_qtype() { Question q; Bytes b = query("a.com", QT_A); b.resize(b.size() - 2); TEST_ASSERT_TRUE(parse(b, q) == ParseResult::Drop); }
void test_parse_drop_label_64() { Question q; TEST_ASSERT_TRUE(parse(query(std::string(64, 'a') + ".com", QT_A), q) == ParseResult::Drop); }
void test_parse_drop_compression_in_question() {
    Question q; Bytes b = header(1, 0x0100, 1, 0, 0, 0); b.push_back(0xC0); b.push_back(0x0C); u16(b, 1); u16(b, 1);
    TEST_ASSERT_TRUE(parse(b, q) == ParseResult::Drop);
}
void test_parse_drop_no_terminator() {
    Question q; Bytes b = header(1, 0x0100, 1, 0, 0, 0); b.push_back(3); b.insert(b.end(), {'a', 'b', 'c'});
    TEST_ASSERT_TRUE(parse(b, q) == ParseResult::Drop);
}
void test_parse_drop_response() { Question q; Bytes b = query("a.com", QT_A); b[2] |= 0x80; TEST_ASSERT_TRUE(parse(b, q) == ParseResult::Drop); }
void test_parse_root_name_ok() {
    Question q; Bytes b = header(1, 0x0100, 1, 0, 0, 0);
    b.push_back(0); u16(b, QT_A); u16(b, 1);
    TEST_ASSERT_TRUE(parse(b, q) == ParseResult::Ok);
    TEST_ASSERT_EQUAL(0, q.name_len);
    TEST_ASSERT_EQUAL_STRING("", q.name);
}
void test_parse_drop_qdcount0() {
    Question q; Bytes b = header(1, 0x0100, 0, 0, 0, 0);   // sem pergunta: drop silencioso
    TEST_ASSERT_TRUE(parse(b, q) == ParseResult::Drop);
}
void test_parse_drop_name_with_empty_label() {
    Question q; Bytes b = header(1, 0x0100, 1, 0, 0, 0); b.push_back(0);  // raiz seguida de tipo/classe
    u16(b, QT_A); u16(b, 1);
    // raiz é Ok; um label vazio no meio é inválido
    Bytes c = header(1, 0x0100, 1, 0, 0, 0); c.push_back(2); c.insert(c.end(), {'a','b'}); c.push_back(0); c.push_back(0);
    TEST_ASSERT_TRUE(parse(c, q) == ParseResult::Drop);
}
void test_parse_formerr_qdcount2() { Question q; Bytes b = query("a.com", QT_A); b[5] = 2; TEST_ASSERT_TRUE(parse(b, q) == ParseResult::FormErr); }
void test_parse_max_name_253() {
    Question q;
    std::string l63(63, 'a');
    std::string n253 = l63 + "." + l63 + "." + l63 + "." + std::string(61, 'b');
    std::string n254 = l63 + "." + l63 + "." + l63 + "." + std::string(62, 'b');
    TEST_ASSERT_EQUAL(253, n253.size());
    TEST_ASSERT_TRUE(parse(query(n253, QT_A), q) == ParseResult::Ok);
    TEST_ASSERT_EQUAL(253, q.name_len);
    TEST_ASSERT_TRUE(parse(query(n254, QT_A), q) == ParseResult::Drop);
}
void test_header_only_formerr() {
    Bytes b = query("a.com", QT_A); uint8_t out[DNS_BUF];
    size_t n = build_header_only(b.data(), RC_FORMERR, out, sizeof out);
    TEST_ASSERT_EQUAL(12, n);
    TEST_ASSERT_EQUAL(RC_FORMERR, get_rcode(out));
    TEST_ASSERT_EQUAL(0, r16(out + 4));
    TEST_ASSERT_EQUAL_HEX16(0x1234, get_id(out));
}

static size_t blocked(const std::string& n, uint16_t t, uint8_t* out, bool edns = false) {
    Bytes b = query(n, t, edns); Question q; parse(b, q);
    return build_blocked(b.data(), q, out, DNS_BUF);
}
void test_blocked_a() {
    uint8_t out[DNS_BUF]; size_t n = blocked("ads.com", QT_A, out, true);
    TEST_ASSERT_EQUAL(12 + 13 + 16, n);
    TEST_ASSERT_EQUAL_HEX16(0x1234, get_id(out));
    TEST_ASSERT_TRUE(out[2] & 0x80);   // QR
    TEST_ASSERT_TRUE(out[2] & 0x01);   // RD copiado
    TEST_ASSERT_TRUE(out[3] & 0x80);   // RA
    TEST_ASSERT_EQUAL(0, get_rcode(out));
    TEST_ASSERT_EQUAL(1, r16(out + 4)); TEST_ASSERT_EQUAL(1, r16(out + 6));
    TEST_ASSERT_EQUAL(0, r16(out + 8)); TEST_ASSERT_EQUAL(0, r16(out + 10));
    const uint8_t* a = out + 25;
    TEST_ASSERT_EQUAL_HEX16(0xC00C, r16(a)); TEST_ASSERT_EQUAL(QT_A, r16(a + 2));
    TEST_ASSERT_EQUAL(60, r32(a + 6)); TEST_ASSERT_EQUAL(4, r16(a + 10));
    TEST_ASSERT_EQUAL(0, r32(a + 12));
}
void test_blocked_aaaa() {
    uint8_t out[DNS_BUF]; size_t n = blocked("ads.com", QT_AAAA, out);
    TEST_ASSERT_EQUAL(12 + 13 + 12 + 16, n);
    TEST_ASSERT_EQUAL(16, r16(out + 25 + 10));
    for (int i = 0; i < 16; i++) TEST_ASSERT_EQUAL(0, out[25 + 12 + i]);
}
void test_blocked_other_nodata() {
    uint8_t out[DNS_BUF]; size_t n = blocked("ads.com", 65, out);
    TEST_ASSERT_EQUAL(25, n); TEST_ASSERT_EQUAL(0, r16(out + 6)); TEST_ASSERT_EQUAL(0, get_rcode(out));
}
void test_blocked_respects_cap() {
    Bytes b = query("ads.com", QT_A); Question q; parse(b, q); uint8_t out[20];
    TEST_ASSERT_EQUAL(0, build_blocked(b.data(), q, out, sizeof out));
}
void test_rewrite_a() {
    Bytes b = query("nas.casa", QT_A); Question q; parse(b, q); uint8_t out[DNS_BUF];
    size_t n = build_rewrite(b.data(), q, 0x0A000005u /* bytes copiados como estão na memória (ordem de rede, como lwIP) */, out, sizeof out);
    (void)n;
    const uint8_t* rd = out + q.end + 12;
    uint8_t ip[4]; uint32_t be = 0x0A000005u; memcpy(ip, &be, 4);
    TEST_ASSERT_EQUAL_UINT8_ARRAY(ip, rd, 4);
    Bytes b6 = query("nas.casa", QT_AAAA); parse(b6, q);
    n = build_rewrite(b6.data(), q, be, out, sizeof out);
    TEST_ASSERT_EQUAL(0, r16(out + 6));
}
void test_servfail_keeps_question() {
    Bytes b = query("x.com", QT_A, true); Question q; parse(b, q); uint8_t out[DNS_BUF];
    size_t n = build_rcode(b.data(), q, RC_SERVFAIL, out, sizeof out);
    TEST_ASSERT_EQUAL(q.end, n);
    TEST_ASSERT_EQUAL(RC_SERVFAIL, get_rcode(out));
    TEST_ASSERT_EQUAL(1, r16(out + 4)); TEST_ASSERT_EQUAL(0, r16(out + 10));
}

static Bytes response(const std::string& n, uint16_t qtype, uint8_t rcode, std::vector<uint32_t> an_ttls, bool soa = false,
                      uint32_t soa_ttl = 3600, uint32_t soa_min = 900, bool opt = true) {
    Bytes b = header(0x4321, 0x8180 | rcode, 1, an_ttls.size(), soa ? 1 : 0, opt ? 1 : 0);
    name(b, n); u16(b, qtype); u16(b, 1);
    for (uint32_t t : an_ttls) { u16(b, 0xC00C); u16(b, QT_A); u16(b, 1); u32(b, t); u16(b, 4); u32(b, 0x01020304); }
    if (soa) {
        u16(b, 0xC00C); u16(b, QT_SOA); u16(b, 1); u32(b, soa_ttl);
        Bytes rd; name(rd, "ns.x.com"); name(rd, "h.x.com"); u32(rd, 1); u32(rd, 2); u32(rd, 3); u32(rd, 4); u32(rd, soa_min);
        u16(b, rd.size()); b.insert(b.end(), rd.begin(), rd.end());
    }
    if (opt) { b.push_back(0); u16(b, QT_OPT); u16(b, 1232); u32(b, 0x00008000); u16(b, 0); }
    return b;
}
void test_min_ttl_and_age() {
    Bytes r = response("x.com", QT_A, 0, {300, 120});
    bool ok = false;
    TEST_ASSERT_EQUAL(120, min_ttl(r.data(), r.size(), &ok)); TEST_ASSERT_TRUE(ok);
    age_ttls(r.data(), r.size(), 100);
    TEST_ASSERT_EQUAL(20, min_ttl(r.data(), r.size(), &ok));
    size_t first = 12 + 7 + 4;
    TEST_ASSERT_EQUAL(200, r32(r.data() + first + 6));
    TEST_ASSERT_EQUAL_HEX32(0x00008000, r32(r.data() + r.size() - 6));   // OPT intocado
    age_ttls(r.data(), r.size(), 500);
    TEST_ASSERT_EQUAL(0, r32(r.data() + first + 6));                      // não passa de zero
}
void test_min_ttl_nxdomain_soa() {
    Bytes r = response("nx.x.com", QT_A, RC_NXDOMAIN, {}, true, 3600, 900);
    bool ok = false;
    TEST_ASSERT_EQUAL(900, min_ttl(r.data(), r.size(), &ok)); TEST_ASSERT_TRUE(ok);
}
void test_min_ttl_malformed() {
    Bytes r = response("x.com", QT_A, 0, {300}); r.resize(r.size() - 20);
    bool ok = true; min_ttl(r.data(), r.size(), &ok); TEST_ASSERT_FALSE(ok);
}
void test_response_matches() {
    Bytes b = query("x.com", QT_A); Question q; parse(b, q);
    Bytes r = response("X.com", QT_A, 0, {60});
    TEST_ASSERT_TRUE(response_matches(r.data(), r.size(), q));
    Bytes r2 = response("y.com", QT_A, 0, {60});
    TEST_ASSERT_FALSE(response_matches(r2.data(), r2.size(), q));
    Bytes r3 = response("x.com", QT_AAAA, 0, {60});
    TEST_ASSERT_FALSE(response_matches(r3.data(), r3.size(), q));
    TEST_ASSERT_FALSE(response_matches(b.data(), b.size(), q));   // QR=0
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_parse_simple_a); RUN_TEST(test_parse_accepts_edns); RUN_TEST(test_parse_drop_truncated);
    RUN_TEST(test_parse_drop_truncated_qtype); RUN_TEST(test_parse_drop_label_64);
    RUN_TEST(test_parse_drop_compression_in_question); RUN_TEST(test_parse_drop_no_terminator);
    RUN_TEST(test_parse_drop_response); RUN_TEST(test_parse_root_name_ok); RUN_TEST(test_parse_drop_qdcount0); RUN_TEST(test_parse_drop_name_with_empty_label); RUN_TEST(test_parse_formerr_qdcount2); RUN_TEST(test_parse_max_name_253);
    RUN_TEST(test_header_only_formerr);
    RUN_TEST(test_blocked_a); RUN_TEST(test_blocked_aaaa); RUN_TEST(test_blocked_other_nodata); RUN_TEST(test_blocked_respects_cap);
    RUN_TEST(test_rewrite_a); RUN_TEST(test_servfail_keeps_question);
    RUN_TEST(test_min_ttl_and_age); RUN_TEST(test_min_ttl_nxdomain_soa); RUN_TEST(test_min_ttl_malformed);
    RUN_TEST(test_response_matches);
    return UNITY_END();
}
