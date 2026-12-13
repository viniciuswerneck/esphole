#pragma once
#include <cstdint>
#include "oled_gfx.h"

// Layout das telas do OLED, a partir de dados já prontos (o firmware lê estado e estatísticas;
// aqui só se desenha). Cabeçalho na faixa amarela, conteúdo na azul.

enum class StatusKind : uint8_t { Ok, Paused, Warn, Wait };

struct StatusModel {
    StatusKind kind;
    const char* status;      // palavra curta em letra grande ("Ativo", "Pausado", "Offline"…)
    const char* detail;      // linha menor embaixo: IP, tempo de pausa, motivo
    int rssi;                // dBm; 0 = sem Wi-Fi
    uint32_t day_queries, day_blocked;
};

struct ChartModel {
    const uint32_t* queries;   // [hours], o último é a hora atual
    const uint32_t* blocked;
    int hours;                 // até 24
    uint32_t day_queries, day_blocked, qps;
};

struct SystemModel {
    const char* ip;
    uint32_t uptime_s;
    uint32_t heap_kb;
    int rssi;
    const char* version;
    const char* reset_reason;   // curto: "energia", "watchdog"…
};

void draw_status(Canvas& c, const StatusModel& m);
void draw_chart(Canvas& c, const ChartModel& m);
// Nomes longos quebram nos pontos e rolam de linha em linha conforme now_ms.
void draw_last_blocked(Canvas& c, const char* name, uint32_t day_blocked, uint32_t now_ms);
void draw_system(Canvas& c, const SystemModel& m);
void draw_setup(Canvas& c, const char* ssid, const char* pass);
void draw_countdown(Canvas& c, int seconds);
void draw_toast(Canvas& c, const char* msg);
void draw_splash(Canvas& c);
