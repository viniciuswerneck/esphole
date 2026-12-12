#include <unity.h>
#include <cstdio>
#include <cstring>
#include <vector>
#include "stats.h"

void setUp() {}
void tearDown() {}

static QueryEvent ev(const char* n, Outcome o, uint16_t lat = 10, uint32_t t = 1000) {
    QueryEvent e{}; snprintf(e.name, sizeof e.name, "%s", n); e.outcome = o; e.latency_ms = lat; e.unix_time = t; return e;
}

void test_counts_and_percent() {
    Stats s;
    s.record(ev("a.com", Outcome::Forwarded, 20)); s.record(ev("ads.com", Outcome::Blocked, 0));
    s.record(ev("a.com", Outcome::Cached, 2)); s.record(ev("x.com", Outcome::Failed, 900));
    TEST_ASSERT_EQUAL(4, s.total()); TEST_ASSERT_EQUAL(1, s.blocked()); TEST_ASSERT_EQUAL(1, s.cached());
    TEST_ASSERT_EQUAL(1, s.failed());
    TEST_ASSERT_FLOAT_WITHIN(0.01, 230.5, s.avg_latency_ms());
    TEST_ASSERT_EQUAL(4, s.day_queries()); TEST_ASSERT_EQUAL(1, s.day_blocked());
    TEST_ASSERT_EQUAL_STRING("ads.com", s.last_blocked());
}
void test_hour_rollover() {
    Stats s;
    for (uint32_t h = 0; h < 25; h++) { s.tick_hour(1000 + h); s.record(ev("a.com", Outcome::Blocked, 0, (1000 + h) * 3600)); }
    TEST_ASSERT_EQUAL(1, s.hours()[Stats::HOURS - 1].q);
    TEST_ASSERT_EQUAL(1, s.hours()[0].q);
    TEST_ASSERT_EQUAL(24, s.day_queries());
    TEST_ASSERT_EQUAL(25, s.total());
    s.tick_hour(1000 + 24 + 30);                 // salto maior que 24 h zera tudo
    TEST_ASSERT_EQUAL(0, s.day_queries());
}
void test_space_saving_top() {
    Stats s; char buf[32];
    for (int i = 0; i < 1000; i++) {
        snprintf(buf, sizeof buf, "u%d.com", i);
        s.record(ev(buf, Outcome::Forwarded));
        if (i % 5 == 0) s.record(ev("popular.com", Outcome::Forwarded));
    }
    TopItem top[10]; int n = s.top_queried(top, 10);
    TEST_ASSERT_EQUAL(10, n);
    TEST_ASSERT_EQUAL_STRING("popular.com", top[0].name);
    for (int i = 1; i < n; i++) TEST_ASSERT_TRUE(top[i - 1].count >= top[i].count);
    TEST_ASSERT_EQUAL(0, s.top_blocked(top, 10));
}
void test_long_name_truncated() {
    Stats s; char longname[200]; memset(longname, 'a', 199); longname[199] = 0;
    QueryEvent e{}; snprintf(e.name, sizeof e.name, "%s", longname); e.outcome = Outcome::Blocked;
    s.record(e);
    TEST_ASSERT_EQUAL(95, strlen(s.last_blocked()));
}
void test_ring_50() {
    Stats s; char buf[32];
    for (int i = 0; i < 60; i++) { snprintf(buf, sizeof buf, "d%d.com", i); s.record(ev(buf, Outcome::Forwarded)); }
    QueryEvent out[60]; int n = s.recent(out, 60);
    TEST_ASSERT_EQUAL(50, n);
    TEST_ASSERT_EQUAL_STRING("d59.com", out[0].name);
    TEST_ASSERT_EQUAL_STRING("d10.com", out[49].name);
    TEST_ASSERT_EQUAL(5, s.recent(out, 5));
}
void test_qps() {
    Stats s;
    for (int i = 0; i < 7; i++) s.record(ev("a.com", Outcome::Cached, 1, 500));
    for (int i = 0; i < 3; i++) s.record(ev("a.com", Outcome::Cached, 1, 501));
    TEST_ASSERT_EQUAL(7, s.qps());
    s.record(ev("a.com", Outcome::Cached, 1, 510));   // segundo anterior (509) sem consultas
    TEST_ASSERT_EQUAL(0, s.qps());
}
void test_save_load_roundtrip() {
    Stats s; s.tick_hour(5000);
    for (int i = 0; i < 30; i++) s.record(ev("ads.com", Outcome::Blocked, 0, 5000 * 3600));
    s.record(ev("a.com", Outcome::Forwarded, 40, 5000 * 3600));
    std::vector<uint8_t> buf(Stats::saved_size());
    size_t n = s.save(buf.data(), buf.size());
    TEST_ASSERT_EQUAL(Stats::saved_size(), n);
    TEST_ASSERT_EQUAL(0, s.save(buf.data(), 10));
    Stats t; TEST_ASSERT_TRUE(t.load(buf.data(), n));
    TEST_ASSERT_EQUAL(31, t.total()); TEST_ASSERT_EQUAL(30, t.blocked());
    TEST_ASSERT_EQUAL(31, t.day_queries());
    TopItem top[5]; TEST_ASSERT_EQUAL(1, t.top_blocked(top, 5));
    TEST_ASSERT_EQUAL_STRING("ads.com", top[0].name); TEST_ASSERT_EQUAL(30, top[0].count);
    TEST_ASSERT_FLOAT_WITHIN(0.01, s.avg_latency_ms(), t.avg_latency_ms());
}
void test_load_replaces_existing_state() {
    Stats a; a.record(ev("x.com", Outcome::Blocked)); std::vector<uint8_t> buf(Stats::saved_size());
    size_t n = a.save(buf.data(), buf.size());
    Stats b; for (int i = 0; i < 5; i++) b.record(ev("y.com", Outcome::Cached));
    TEST_ASSERT_TRUE(b.load(buf.data(), n));
    TEST_ASSERT_EQUAL(1, b.total()); TEST_ASSERT_EQUAL(0, b.cached());
    QueryEvent out[5]; TEST_ASSERT_EQUAL(0, b.recent(out, 5));
}
void test_load_rejects_bad_version() {
    Stats s; std::vector<uint8_t> buf(Stats::saved_size());
    size_t n = s.save(buf.data(), buf.size());
    buf[4] = 99;                                   // versão
    Stats t; TEST_ASSERT_FALSE(t.load(buf.data(), n));
    TEST_ASSERT_FALSE(t.load(buf.data(), n - 1));
    TEST_ASSERT_FALSE(t.load(nullptr, 0));
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_counts_and_percent); RUN_TEST(test_hour_rollover); RUN_TEST(test_space_saving_top);
    RUN_TEST(test_long_name_truncated); RUN_TEST(test_ring_50); RUN_TEST(test_qps);
    RUN_TEST(test_save_load_roundtrip); RUN_TEST(test_load_replaces_existing_state); RUN_TEST(test_load_rejects_bad_version);
    return UNITY_END();
}
