#pragma once
#include <cstdint>

// Contas das telas do OLED (testáveis no PC).

// Altura de cada barra (0..max_h) escalada pelo maior valor; valor > 0 vira pelo menos 1 px.
void bar_heights(const uint32_t* vals, int n, uint8_t max_h, uint8_t* out);
// Igual, mas com a escala dada (para desenhar uma parte dentro da barra total).
void bar_heights_scaled(const uint32_t* vals, int n, uint8_t max_h, uint32_t scale_max, uint8_t* out);
// Barras de sinal Wi-Fi 0..4 a partir do RSSI em dBm (0 = sem conexão).
int rssi_bars(int rssi);
// part*100/whole sem estouro; 0 se whole == 0.
uint32_t percent(uint32_t part, uint32_t whole);
