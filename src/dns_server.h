#pragma once
#include <cstdint>
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include "bloom.h"
#include "config.h"

struct DnsHealth { bool alive; bool upstream_ok; bool bloom_ok; int pending; uint32_t drops; uint32_t cache_entries; uint32_t cache_kb; };

void dns_start(const Config& c, const BloomView* bloom, QueueHandle_t stats_q);
void dns_pause(uint32_t seconds);              // 0 = reativa
uint32_t dns_pause_remaining();                // segundos
void dns_reload_lists();                       // relê a partição "lists" (aplicado pela tarefa DNS)
void dns_set_setup_mode(bool on);              // portal: todo A responde 192.168.4.1
void dns_set_upstreams(const uint32_t* ips, int n);
void dns_bloom_detach();                       // antes de regravar/remapear o bloom
void dns_bloom_attach(const BloomView* b);
DnsHealth dns_health();
TaskHandle_t dns_task_handle();
