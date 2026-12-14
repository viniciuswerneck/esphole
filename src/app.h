#pragma once
// Estado compartilhado entre as tarefas (dono: main.cpp).
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "config.h"
#include "stats.h"
#include "devices.h"

#define ESPHOLE_VERSION "2.1.0"
extern Config g_cfg;
extern Stats g_stats;
extern DeviceTable g_devices;      // aparelhos da rede; protegido por g_stats_mu
extern SemaphoreHandle_t g_stats_mu;
uint32_t uptime_s();
uint32_t now_unix_or_uptime();
uint32_t device_day(uint32_t now);   // dia local (UTC−3) de um horário unix
void app_save_stats();             // grava estatísticas na NVS (usa o mutex)
void app_restart();                // salva estatísticas e reinicia
TaskHandle_t stats_task_handle();
// No ESP-IDF (Xtensa) o retorno é em BYTES livres, não em words; 0 = handle ausente.
static inline unsigned task_stack_wm(TaskHandle_t h) { return h ? (unsigned)uxTaskGetStackHighWaterMark(h) : 0; }
