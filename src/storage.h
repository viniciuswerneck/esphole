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
