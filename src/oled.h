#pragma once
#include <cstdint>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

bool oled_start();                     // false se não houver display em 0x3C (aí nada é criado)
void oled_wake(uint32_t seconds);      // acende por N s (0 = até o descanso normal de 10 min)
bool oled_is_on();
TaskHandle_t oled_task_handle();
void oled_next_screen();
void oled_show_system();               // tela de sistema por 10 s
void oled_countdown(int seconds);      // <0 cancela
void oled_toast(const char* msg);      // mensagem curta por 2 s
void oled_pause_changed();            // pausa/reativação: mostra a tela de status na hora
// Cópia do último quadro enviado ao display (128×64, páginas de 8 linhas) e um resumo do estado,
// para diagnóstico pelo painel (/api/oled). Retorna false se não houver display.
bool oled_snapshot(uint8_t* out1024, char* state, int cap);
