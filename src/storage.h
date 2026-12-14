#pragma once
#include <cstddef>
#include <cstdint>
#include "bloom.h"
#include "stats.h"

bool storage_bloom_map(BloomView& out);     // mapeia a partição "bloom" e valida
void storage_bloom_unmap();
bool storage_bloom_begin_write(size_t total_len);
bool storage_bloom_write(const uint8_t* data, size_t len);
bool storage_bloom_end_write();             // grava o cabeçalho por último
void storage_bloom_abort();

static constexpr size_t LISTS_MAX = 64 * 1024 - 4;
bool storage_lists_map(const char** text, size_t* len);   // aponta para a flash (sem cópia)
void storage_lists_unmap();
bool storage_lists_load(char* buf, size_t cap, size_t* len);
bool storage_lists_save(const char* text, size_t len);

bool storage_stats_save(const Stats& s);
bool storage_stats_load(Stats& s);

#include "devices.h"
bool storage_devices_save(const DeviceTable& t);
bool storage_devices_load(DeviceTable& t);
// Nome dado no painel, na NVS (namespace "devnames", chave = MAC em hexa). Nome vazio apaga.
bool storage_device_name_get(const uint8_t mac[6], char* out, size_t cap);
bool storage_device_name_set(const uint8_t mac[6], const char* name);
