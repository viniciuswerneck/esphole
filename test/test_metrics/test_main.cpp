#include <unity.h>
#include "metrics.h"

void setUp() {}
void tearDown() {}

void test_initial_snapshot_is_zero() {
    Metrics m;
    MetricsSnapshot s = m.snapshot();
    TEST_ASSERT_EQUAL_UINT32(0, s.queries);
    TEST_ASSERT_EQUAL_UINT32(0, s.blocked);
    TEST_ASSERT_EQUAL_UINT32(0, s.cached);
    TEST_ASSERT_EQUAL_UINT32(0, s.forwarded);
    TEST_ASSERT_EQUAL_UINT32(0, s.rewritten);
    TEST_ASSERT_EQUAL_UINT32(0, s.failed);
    TEST_ASSERT_EQUAL_UINT32(0, s.drop_parse);
    TEST_ASSERT_EQUAL_UINT32(0, s.drop_pending);
    TEST_ASSERT_EQUAL_UINT32(0, s.drop_statsq);
    TEST_ASSERT_EQUAL_UINT32(0, s.drop_socket);
    TEST_ASSERT_EQUAL_UINT32(0, s.drop_socket_client);
    TEST_ASSERT_EQUAL_UINT32(0, s.drop_socket_upstream);
    TEST_ASSERT_EQUAL_UINT32(0, s.setup);
    TEST_ASSERT_EQUAL_UINT32(0, s.send_errors);
    TEST_ASSERT_EQUAL_UINT32(0, s.upstream_timeouts);
    TEST_ASSERT_EQUAL_UINT32(0, s.pending_peak);
    TEST_ASSERT_EQUAL_UINT32(0, s.p50_ms);
    TEST_ASSERT_EQUAL_UINT32(0, s.p95_ms);
    TEST_ASSERT_EQUAL_UINT32(0, s.p99_ms);
    TEST_ASSERT_EQUAL_UINT32(0, s.latency_samples);
}

void test_counters_increment() {
    Metrics m;
    m.inc_queries(); m.inc_queries();
    m.inc_blocked();
    m.inc_cached();
    m.inc_forwarded();
    m.inc_rewritten();
    m.inc_failed();
    m.inc_drop_parse();
    m.inc_drop_pending();
    m.inc_drop_statsq();
    m.inc_drop_socket_client();
    m.inc_drop_socket_upstream();
    m.inc_setup();
    m.inc_send_error();
    m.inc_upstream_timeout();
    MetricsSnapshot s = m.snapshot();
    TEST_ASSERT_EQUAL_UINT32(2, s.queries);
    TEST_ASSERT_EQUAL_UINT32(1, s.blocked);
    TEST_ASSERT_EQUAL_UINT32(1, s.cached);
    TEST_ASSERT_EQUAL_UINT32(1, s.forwarded);
    TEST_ASSERT_EQUAL_UINT32(1, s.rewritten);
    TEST_ASSERT_EQUAL_UINT32(1, s.failed);
    TEST_ASSERT_EQUAL_UINT32(1, s.drop_parse);
    TEST_ASSERT_EQUAL_UINT32(1, s.drop_pending);
    TEST_ASSERT_EQUAL_UINT32(1, s.drop_statsq);
    TEST_ASSERT_EQUAL_UINT32(2, s.drop_socket);
    TEST_ASSERT_EQUAL_UINT32(1, s.drop_socket_client);
    TEST_ASSERT_EQUAL_UINT32(1, s.drop_socket_upstream);
    TEST_ASSERT_EQUAL_UINT32(1, s.setup);
    TEST_ASSERT_EQUAL_UINT32(1, s.send_errors);
    TEST_ASSERT_EQUAL_UINT32(1, s.upstream_timeouts);
}

void test_reset_clears_all() {
    Metrics m;
    m.inc_queries();
    m.inc_blocked();
    m.inc_drop_parse();
    m.inc_upstream_timeout();
    m.inc_setup();
    m.inc_send_error();
    m.inc_drop_socket_client();
    m.inc_drop_socket_upstream();
    m.latency(10);
    m.observe_pending(5);
    m.reset();
    MetricsSnapshot s = m.snapshot();
    TEST_ASSERT_EQUAL_UINT32(0, s.queries);
    TEST_ASSERT_EQUAL_UINT32(0, s.blocked);
    TEST_ASSERT_EQUAL_UINT32(0, s.drop_parse);
    TEST_ASSERT_EQUAL_UINT32(0, s.upstream_timeouts);
    TEST_ASSERT_EQUAL_UINT32(0, s.setup);
    TEST_ASSERT_EQUAL_UINT32(0, s.send_errors);
    TEST_ASSERT_EQUAL_UINT32(0, s.drop_socket);
    TEST_ASSERT_EQUAL_UINT32(0, s.drop_socket_client);
    TEST_ASSERT_EQUAL_UINT32(0, s.drop_socket_upstream);
    TEST_ASSERT_EQUAL_UINT32(0, s.pending_peak);
    TEST_ASSERT_EQUAL_UINT32(0, s.latency_samples);
    TEST_ASSERT_EQUAL_UINT32(0, s.p50_ms);
}

void test_latency_bucket_edges() {
    LatencyHist h;
    h.add(0);
    TEST_ASSERT_EQUAL_UINT32(1, h.percentile(50));
    h.reset();
    h.add(5);
    TEST_ASSERT_EQUAL_UINT32(8, h.percentile(50));
    h.reset();
    h.add(100);
    TEST_ASSERT_EQUAL_UINT32(128, h.percentile(50));
    h.reset();
    h.add(100000);
    TEST_ASSERT_EQUAL_UINT32(32768, h.percentile(50));
    TEST_ASSERT_EQUAL_UINT32(1, h.count());
}

void test_percentile_with_known_distribution() {
    LatencyHist h;
    for (int i = 0; i < 50; i++) h.add(1);
    for (int i = 0; i < 50; i++) h.add(1000);
    TEST_ASSERT_EQUAL_UINT32(100, h.count());
    TEST_ASSERT_EQUAL_UINT32(0, h.percentile(0));
    TEST_ASSERT_EQUAL_UINT32(1, h.percentile(50));
    TEST_ASSERT_EQUAL_UINT32(1024, h.percentile(95));
    TEST_ASSERT_EQUAL_UINT32(1024, h.percentile(99));
    TEST_ASSERT_EQUAL_UINT32(1024, h.percentile(100));
}

void test_single_sample_all_percentiles() {
    LatencyHist h;
    h.add(300);
    TEST_ASSERT_EQUAL_UINT32(512, h.percentile(50));
    TEST_ASSERT_EQUAL_UINT32(512, h.percentile(99));
}

void test_pending_peak_does_not_regress() {
    Metrics m;
    m.observe_pending(5);
    TEST_ASSERT_EQUAL_UINT32(5, m.snapshot().pending_peak);
    m.observe_pending(3);
    TEST_ASSERT_EQUAL_UINT32(5, m.snapshot().pending_peak);
    m.observe_pending(9);
    TEST_ASSERT_EQUAL_UINT32(9, m.snapshot().pending_peak);
}

void test_snapshot_reflects_latency() {
    Metrics m;
    m.latency(5);
    m.latency(5);
    m.latency(5);
    MetricsSnapshot s = m.snapshot();
    TEST_ASSERT_EQUAL_UINT32(3, s.latency_samples);
    TEST_ASSERT_EQUAL_UINT32(8, s.p50_ms);
    TEST_ASSERT_EQUAL_UINT32(8, s.p99_ms);
}

void test_percentile_with_explicit_count() {
    LatencyHist h;
    for (int i = 0; i < 10; i++) h.add(1);
    for (int i = 0; i < 10; i++) h.add(1000);
    TEST_ASSERT_EQUAL_UINT32(1, h.percentile_with_count(95, 10));
    TEST_ASSERT_EQUAL_UINT32(1024, h.percentile_with_count(95, 20));
    TEST_ASSERT_EQUAL_UINT32(1024, h.percentile_with_count(100, 20));
    TEST_ASSERT_EQUAL_UINT32(0, h.percentile_with_count(50, 0));
    TEST_ASSERT_EQUAL_UINT32(0, h.percentile_with_count(0, 20));
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_initial_snapshot_is_zero);
    RUN_TEST(test_counters_increment);
    RUN_TEST(test_reset_clears_all);
    RUN_TEST(test_latency_bucket_edges);
    RUN_TEST(test_percentile_with_known_distribution);
    RUN_TEST(test_single_sample_all_percentiles);
    RUN_TEST(test_pending_peak_does_not_regress);
    RUN_TEST(test_snapshot_reflects_latency);
    RUN_TEST(test_percentile_with_explicit_count);
    return UNITY_END();
}
