#include <unity.h>
#include <arpa/inet.h>
#include <cstring>
#include <set>
#include "pending.h"

void setUp() {}
void tearDown() {}

static uint32_t seed = 1;
static uint16_t rng() { seed = seed * 1103515245u + 12345u; return (uint16_t)(seed >> 16); }
static uint16_t bad_rng() { static uint16_t v = 0; return (uint16_t)(v++ % 3); }   // força colisões

// Picos de navegação lotavam 32 vagas; a tabela cresce sem gastar mais RAM (fica estática no .bss).
void test_capacity_covers_bursts() { TEST_ASSERT_TRUE(PendingTable::N >= 44); }
void test_ram_budget() { TEST_ASSERT_TRUE(sizeof(PendingTable) <= 28 * 1024); }
void test_query_max_still_fits_long_names() { TEST_ASSERT_TRUE(PENDING_QUERY_MAX >= 12 + 255 + 4 + 11 + 12); }   // header+nome+tipo+OPT+cookie

void test_alloc_unique_ids() {
    PendingTable t; std::set<uint16_t> ids;
    for (int i = 0; i < PendingTable::N; i++) { Pending* p = t.alloc(0, rng); TEST_ASSERT_NOT_NULL(p); ids.insert(p->up_id); }
    TEST_ASSERT_EQUAL(PendingTable::N, ids.size());
    TEST_ASSERT_EQUAL(PendingTable::N, t.used());
    TEST_ASSERT_NULL(t.alloc(0, rng));            // além da capacidade: o servidor responde SERVFAIL
}
void test_used_peak_tracks_transient_max() {
    PendingTable t;
    TEST_ASSERT_EQUAL(0, t.peak());
    Pending* ps[PendingTable::N];
    for (int i = 0; i < PendingTable::N; i++) { ps[i] = t.alloc(0, rng); TEST_ASSERT_NOT_NULL(ps[i]); }
    TEST_ASSERT_EQUAL(PendingTable::N, t.peak());
    for (int i = 0; i < 16; i++) t.release(ps[i]);
    TEST_ASSERT_EQUAL(PendingTable::N - 16, t.used());
    TEST_ASSERT_EQUAL(PendingTable::N, t.peak());   // pico não regride
    t.release(ps[16]);
    Pending* again = t.alloc(0, rng);
    TEST_ASSERT_NOT_NULL(again);
    TEST_ASSERT_EQUAL(PendingTable::N, t.peak());
}

void test_pending_client_address_v6() {
    PendingTable t;
    Pending* p = t.alloc(0, rng);
    p->client.family = 6;
    p->client.zone = 7;
    p->client.port = htons(5353);
    const uint8_t a[16] = {0xfe, 0x80, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1};
    memcpy(p->client.addr, a, 16);
    Pending* f = t.find(p->up_id);
    TEST_ASSERT_EQUAL_UINT8(6, f->client.family);
    TEST_ASSERT_EQUAL_UINT32(7, f->client.zone);
    TEST_ASSERT_EQUAL_UINT16(htons(5353), f->client.port);
    TEST_ASSERT_EQUAL_UINT8_ARRAY(a, f->client.addr, 16);
}

void test_alloc_unique_with_colliding_rng() {
    PendingTable t;
    Pending* a = t.alloc(0, bad_rng); Pending* b = t.alloc(0, bad_rng); Pending* c = t.alloc(0, bad_rng);
    TEST_ASSERT_NOT_NULL(a); TEST_ASSERT_NOT_NULL(b); TEST_ASSERT_NOT_NULL(c);
    TEST_ASSERT_TRUE(a->up_id != b->up_id && b->up_id != c->up_id && a->up_id != c->up_id);
}
void test_find_unknown_id_null() {
    PendingTable t; Pending* p = t.alloc(0, rng);
    TEST_ASSERT_EQUAL_PTR(p, t.find(p->up_id));
    TEST_ASSERT_NULL(t.find((uint16_t)(p->up_id + 1)));
    t.release(p);
    TEST_ASSERT_NULL(t.find(p->up_id));
    TEST_ASSERT_EQUAL(0, t.used());
}
void test_expire_calls_callback_after_450ms() {
    PendingTable t; t.alloc(0, rng); int calls = 0;
    t.expire(449, UPSTREAM_TIMEOUT_MS, [&](Pending*) { calls++; });
    TEST_ASSERT_EQUAL(0, calls);
    t.expire(450, UPSTREAM_TIMEOUT_MS, [&](Pending* p) { calls++; t.release(p); });
    TEST_ASSERT_EQUAL(1, calls);
    TEST_ASSERT_EQUAL(0, t.used());
}
void test_failover_after_3_timeouts() {
    UpstreamSet u; uint32_t ips[2] = {1, 2}; u.set(ips, 2);
    TEST_ASSERT_EQUAL(0, u.active());
    u.on_timeout(0, 0); u.on_timeout(0, 0);
    TEST_ASSERT_EQUAL(0, u.active());
    u.on_timeout(0, 0);
    TEST_ASSERT_EQUAL(1, u.active());
    TEST_ASSERT_FALSE(u.all_down());
    u.on_timeout(1, 0); u.on_timeout(1, 0); u.on_timeout(1, 0);
    TEST_ASSERT_TRUE(u.all_down());
    u.on_success(1, 10);
    TEST_ASSERT_FALSE(u.all_down());
}
void test_success_resets_fail_count() {
    UpstreamSet u; uint32_t ips[2] = {1, 2}; u.set(ips, 2);
    u.on_timeout(0, 0); u.on_timeout(0, 0); u.on_success(0, 0); u.on_timeout(0, 0); u.on_timeout(0, 0);
    TEST_ASSERT_EQUAL(0, u.active());
}
void test_retry_primary_after_60s() {
    UpstreamSet u; uint32_t ips[2] = {1, 2}; u.set(ips, 2);
    for (int i = 0; i < 3; i++) u.on_timeout(0, 1000);
    TEST_ASSERT_EQUAL(1, u.active());
    u.tick(1000 + 59999); TEST_ASSERT_EQUAL(1, u.active());
    u.tick(1000 + 60000); TEST_ASSERT_EQUAL(0, u.active());
}
void test_index_of() {
    UpstreamSet u; uint32_t ips[2] = {111, 222}; u.set(ips, 2);
    TEST_ASSERT_EQUAL(1, u.index_of(222)); TEST_ASSERT_EQUAL(-1, u.index_of(333));
}
void test_two_tries_total_under_1s() {
    PendingTable t; UpstreamSet u; uint32_t ips[2] = {1, 2}; u.set(ips, 2);
    Pending* p = t.alloc(0, rng); p->first_ms = 0; p->tries = 1; p->upstream = 0;
    uint32_t gave_up_at = 0;
    for (uint32_t now = 0; now <= 2000 && t.used(); now += 50) {
        t.expire(now, UPSTREAM_TIMEOUT_MS, [&](Pending* x) {
            u.on_timeout(x->upstream, now);
            if (x->tries < MAX_TRIES) { x->tries++; x->upstream = u.next_after(x->upstream); x->sent_ms = now; }
            else { gave_up_at = now - x->first_ms; t.release(x); }
        });
    }
    TEST_ASSERT_EQUAL(900, gave_up_at);
    TEST_ASSERT_TRUE(gave_up_at < 1000);
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_alloc_unique_ids); RUN_TEST(test_used_peak_tracks_transient_max); RUN_TEST(test_pending_client_address_v6); RUN_TEST(test_alloc_unique_with_colliding_rng); RUN_TEST(test_find_unknown_id_null);
    RUN_TEST(test_expire_calls_callback_after_450ms); RUN_TEST(test_failover_after_3_timeouts);
    RUN_TEST(test_success_resets_fail_count); RUN_TEST(test_retry_primary_after_60s); RUN_TEST(test_index_of);
    RUN_TEST(test_two_tries_total_under_1s);
    RUN_TEST(test_capacity_covers_bursts); RUN_TEST(test_ram_budget); RUN_TEST(test_query_max_still_fits_long_names);
    return UNITY_END();
}
