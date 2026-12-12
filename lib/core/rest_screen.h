#pragma once
#include <cstddef>
#include <cstdint>

// Modo descanso do OLED: uma linha curta com brilho mínimo que muda de lugar
// para não marcar a tela. Só lógica pura (testável no PC); o desenho fica em oled.cpp.
constexpr int REST_SCREEN_W = 128, REST_SCREEN_H = 64, REST_CHAR_W = 6, REST_CHAR_H = 8, REST_DOT_GAP = 3,
              REST_DOT_W = 3;
constexpr size_t REST_LINE_MAX = 19;   // 19×6 + 3 + 3 = 120 px ≤ 128

// "<status>  <n> bloq"; se não couber em REST_LINE_MAX, vira "<status> <n>" e depois só
// "<status>" (cortado). Nunca corta um número no meio. Retorna o comprimento escrito.
size_t rest_line(char* out, size_t cap, const char* status, uint32_t blocked_24h);

// Largura do bloco: texto + espaço + ponto de "vida".
int rest_block_width(size_t chars);

struct RestPos { int x, y; };

// Posição do bloco derivada da semente; sempre dentro da tela (x=0/y=0 se não couber).
RestPos rest_position(uint32_t seed, int block_w, int block_h);
