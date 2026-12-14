#include <unity.h>
#include <cstring>
#include "devices.h"

void setUp() {}
void tearDown() {}

static const uint8_t MAC_A[6] = {0xAA, 0x0B, 0x01, 0x02, 0x03, 0x04};
static const uint8_t MAC_B[6] = {0xAA, 0x0B, 0x01, 0x02, 0x03, 0x05};
static const uint32_t IP1 = 0x2A00A8C0, IP2 = 0x2B00A8C0, IP3 = 0x2C00A8C0;   // 192.168.0.42/43/44 (ordem de rede)
static const uint32_t DAY = 100;

static void mac_n(uint8_t* m, int n) { memcpy(m, MAC_A, 6); m[4] = (uint8_t)(n >> 8); m[5] = (uint8_t)n; }

void test_counts_by_device() {
    DeviceTable t;
    t.record(IP1, MAC_A, false, 10, DAY);
    t.record(IP1, MAC_A, false, 11, DAY);
    t.record(IP1, MAC_A, true, 12, DAY);
    Device d[DeviceTable::MAX];
    TEST_ASSERT_EQUAL_INT(1, t.sorted(d, DeviceTable::MAX, DAY));
    TEST_ASSERT_EQUAL_UINT32(3, d[0].q_today);
    TEST_ASSERT_EQUAL_UINT32(1, d[0].b_today);
    TEST_ASSERT_EQUAL_UINT32(12, d[0].last_seen);
}

void test_same_mac_new_ip_is_same_device() {
    DeviceTable t;
    t.record(IP1, MAC_A, false, 10, DAY);
    t.record(IP2, MAC_A, false, 20, DAY);
    Device d[DeviceTable::MAX];
    TEST_ASSERT_EQUAL_INT(1, t.sorted(d, DeviceTable::MAX, DAY));
    TEST_ASSERT_EQUAL_UINT32(IP2, d[0].ip);
    TEST_ASSERT_EQUAL_UINT32(2, d[0].q_today);
}

void test_ip_only_entry_gets_mac() {
    DeviceTable t;
    t.record(IP1, nullptr, false, 10, DAY);
    t.record(IP1, MAC_A, false, 11, DAY);
    Device d[DeviceTable::MAX];
    TEST_ASSERT_EQUAL_INT(1, t.sorted(d, DeviceTable::MAX, DAY));
    TEST_ASSERT_TRUE(d[0].has_mac);
    TEST_ASSERT_EQUAL_MEMORY(MAC_A, d[0].mac, 6);
    TEST_ASSERT_EQUAL_UINT32(2, d[0].q_today);
}

void test_ip_reused_by_other_mac_is_other_device() {   // o roteador deu o IP da TV para o celular
    DeviceTable t;
    t.record(IP1, MAC_A, false, 10, DAY);
    t.record(IP1, MAC_B, false, 20, DAY);
    TEST_ASSERT_EQUAL_INT(2, t.size());
}

void test_counters_reset_on_new_day() {
    DeviceTable t;
    for (int i = 0; i < 5; i++) t.record(IP1, MAC_A, true, 10 + i, DAY);
    t.record(IP2, MAC_B, false, 20, DAY);
    t.record(IP1, MAC_A, false, 90000, DAY + 1);
    Device d[DeviceTable::MAX];
    TEST_ASSERT_EQUAL_INT(2, t.sorted(d, DeviceTable::MAX, DAY + 1));
    TEST_ASSERT_EQUAL_MEMORY(MAC_A, d[0].mac, 6);
    TEST_ASSERT_EQUAL_UINT32(1, d[0].q_today);
    TEST_ASSERT_EQUAL_UINT32(0, d[0].b_today);
    TEST_ASSERT_EQUAL_UINT32(0, d[1].q_today);   // só visto ontem: aparece zerado
}

void test_full_table_evicts_oldest() {
    DeviceTable t;
    uint8_t m[6];
    for (int i = 1; i <= DeviceTable::MAX + 1; i++) { mac_n(m, i); t.record(IP1 + i, m, false, (uint32_t)i, DAY); }
    TEST_ASSERT_EQUAL_INT(DeviceTable::MAX, t.size());
    Device d[DeviceTable::MAX];
    int n = t.sorted(d, DeviceTable::MAX, DAY);
    mac_n(m, 1);
    for (int i = 0; i < n; i++) TEST_ASSERT_FALSE(memcmp(d[i].mac, m, 6) == 0);
}

void test_sorted_by_queries() {
    DeviceTable t;
    uint8_t m[6];
    const int counts[3] = {1, 5, 3};
    for (int k = 0; k < 3; k++) { mac_n(m, k); for (int i = 0; i < counts[k]; i++) t.record(IP1 + k, m, false, 10, DAY); }
    Device d[DeviceTable::MAX];
    TEST_ASSERT_EQUAL_INT(3, t.sorted(d, DeviceTable::MAX, DAY));
    TEST_ASSERT_EQUAL_UINT32(5, d[0].q_today);
    TEST_ASSERT_EQUAL_UINT32(3, d[1].q_today);
    TEST_ASSERT_EQUAL_UINT32(1, d[2].q_today);
    TEST_ASSERT_EQUAL_INT(2, t.sorted(d, 2, DAY));   // respeita max
}

void test_needs_mac() {
    DeviceTable t;
    TEST_ASSERT_TRUE(t.needs_mac(IP1, 1000));
    t.record(IP1, MAC_A, false, 1000, DAY);
    TEST_ASSERT_FALSE(t.needs_mac(IP1, 1299));
    TEST_ASSERT_TRUE(t.needs_mac(IP1, 1300));
    t.record(IP3, nullptr, false, 1000, DAY);   // sem MAC (busca falhou): tenta de novo a cada 10 s
    TEST_ASSERT_FALSE(t.needs_mac(IP3, 1009));
    TEST_ASSERT_TRUE(t.needs_mac(IP3, 1010));
    t.mac_lookup_failed(IP3, 1010);
    TEST_ASSERT_FALSE(t.needs_mac(IP3, 1015));
    t.mac_lookup_failed(IP1, 1300);             // com MAC e a busca falhou: espera mais 5 min
    TEST_ASSERT_FALSE(t.needs_mac(IP1, 1500));
}

void test_save_load_roundtrip() {
    DeviceTable t;
    t.record(IP1, MAC_A, true, 10, DAY);
    t.record(IP2, MAC_B, false, 11, DAY);
    uint8_t buf[4096];
    size_t n = t.save(buf, sizeof buf);
    TEST_ASSERT_EQUAL_size_t(DeviceTable::saved_size(), n);
    DeviceTable u;
    TEST_ASSERT_TRUE(u.load(buf, n));
    TEST_ASSERT_EQUAL_INT(2, u.size());
    Device d[DeviceTable::MAX];
    u.sorted(d, DeviceTable::MAX, DAY);
    TEST_ASSERT_EQUAL_UINT32(1, d[0].b_today + d[1].b_today);
}

void test_load_rejects_bad_size() {
    DeviceTable t;
    t.record(IP1, MAC_A, false, 10, DAY);
    uint8_t buf[4096];
    size_t n = t.save(buf, sizeof buf);
    DeviceTable u;
    TEST_ASSERT_FALSE(u.load(buf, n - 1));
    TEST_ASSERT_EQUAL_INT(0, u.size());
    buf[0] ^= 0xFF;   // magic errado
    TEST_ASSERT_FALSE(u.load(buf, n));
    TEST_ASSERT_EQUAL_INT(0, u.size());
    TEST_ASSERT_EQUAL_size_t(0, t.save(buf, n - 1));   // buffer pequeno
}

void test_local_day() {
    TEST_ASSERT_EQUAL_UINT32(1, local_day(86400 + 3 * 3600));       // meia-noite em UTC−3
    TEST_ASSERT_EQUAL_UINT32(0, local_day(86400 + 3 * 3600 - 1));
    TEST_ASSERT_EQUAL_UINT32(0, local_day(100));
}

void test_sanitize_name() {
    char out[32];
    TEST_ASSERT_EQUAL_size_t(9, sanitize_device_name("TV \"sala\" <b>\\", out, sizeof out));
    TEST_ASSERT_EQUAL_STRING("TV sala b", out);
    sanitize_device_name("123456789012345678901234567890", out, sizeof out);
    TEST_ASSERT_EQUAL_STRING("123456789012345678901234", out);
    sanitize_device_name("a\tb\nc", out, sizeof out);
    TEST_ASSERT_EQUAL_STRING("abc", out);
    char hex[13];
    mac_to_hex(MAC_A, hex);
    TEST_ASSERT_EQUAL_STRING("aa0b01020304", hex);
}

void test_sanitize_keeps_utf8_whole() {   // "ã" = 2 bytes: o corte em 24 não parte o caractere
    char out[32];
    TEST_ASSERT_EQUAL_STRING("Quarto do Jo\xc3\xa3o", (sanitize_device_name("Quarto do Jo\xc3\xa3o", out, sizeof out), out));
    size_t n = sanitize_device_name("12345678901234567890123\xc3\xa3", out, sizeof out);   // 23 + 2 bytes
    TEST_ASSERT_EQUAL_size_t(23, n);
    TEST_ASSERT_EQUAL_STRING("12345678901234567890123", out);
}

void test_older_day_never_resets_counts() {   // reinício: dados restaurados não são zerados por um dia "anterior"
    DeviceTable t;
    for (int i = 0; i < 3; i++) t.record(IP1, MAC_A, false, 10, DAY);
    t.record(IP1, MAC_A, false, 20, 0);
    Device d[DeviceTable::MAX];
    t.sorted(d, DeviceTable::MAX, DAY);
    TEST_ASSERT_EQUAL_UINT32(4, d[0].q_today);
    TEST_ASSERT_EQUAL_INT(1, t.sorted(d, DeviceTable::MAX, 0));
    TEST_ASSERT_EQUAL_UINT32(4, d[0].q_today);   // olhar com um dia anterior também não zera
}

void test_ip_only_row_merges_into_known_mac() {   // aparelho conhecido trocou de IP e a 1ª busca do MAC falhou
    DeviceTable t;
    t.record(IP1, MAC_A, true, 10, DAY);
    t.record(IP2, nullptr, true, 20, DAY);
    t.record(IP2, nullptr, false, 21, DAY);
    t.record(IP2, MAC_A, false, 40, DAY);
    TEST_ASSERT_EQUAL_INT(1, t.size());
    Device d[DeviceTable::MAX];
    t.sorted(d, DeviceTable::MAX, DAY);
    TEST_ASSERT_EQUAL_UINT32(4, d[0].q_today);
    TEST_ASSERT_EQUAL_UINT32(2, d[0].b_today);
    TEST_ASSERT_EQUAL_UINT32(IP2, d[0].ip);
}

int main(int, char**) {
    UNITY_BEGIN();
    RUN_TEST(test_counts_by_device);
    RUN_TEST(test_same_mac_new_ip_is_same_device);
    RUN_TEST(test_ip_only_entry_gets_mac);
    RUN_TEST(test_ip_reused_by_other_mac_is_other_device);
    RUN_TEST(test_counters_reset_on_new_day);
    RUN_TEST(test_full_table_evicts_oldest);
    RUN_TEST(test_sorted_by_queries);
    RUN_TEST(test_needs_mac);
    RUN_TEST(test_save_load_roundtrip);
    RUN_TEST(test_load_rejects_bad_size);
    RUN_TEST(test_local_day);
    RUN_TEST(test_sanitize_name);
    RUN_TEST(test_sanitize_keeps_utf8_whole);
    RUN_TEST(test_older_day_never_resets_counts);
    RUN_TEST(test_ip_only_row_merges_into_known_mac);
    return UNITY_END();
}
