#pragma once
#include <cstdint>

// Desenho no framebuffer do SSD1306 (128×64, 1 bit, páginas de 8 linhas). Sem IDF: testável no PC.
//
// O display é de duas cores: linhas 0..15 amarelas, 16..63 azuis. As telas desenham o
// cabeçalho na faixa amarela, chamam begin_content() e desenham o resto a partir de CONTENT_TOP.
constexpr int OLED_W = 128, OLED_H = 64, YELLOW_H = 16, CONTENT_TOP = 17, TITLE_Y = 4;

class Canvas {
public:
    explicit Canvas(uint8_t* fb);   // limpa o buffer
    void clear();
    void pixel(int x, int y);
    void hline(int x0, int x1, int y);
    void vline(int x, int y0, int y1);
    void dotted_hline(int x0, int x1, int y);
    void fill_rect(int x, int y, int w, int h);
    // Texto na fonte 5×7; escala 2 e 3 são suavizadas (Scale2x/Scale3x) para não ficarem em blocos.
    // Acentos do português viram a letra sem acento. Retorna o x logo após o texto.
    int text(int x, int y, const char* s, int scale = 1, bool smooth = true);
    int text_width(const char* s, int scale = 1) const;   // sem o espaço depois do último caractere
    void center(int y, const char* s, int scale = 1);
    void right(int y, const char* s, int scale = 1);
    // Arte em texto: h linhas de '#' (aceso) e '.' (apagado), todas com a mesma largura.
    void art(int x, int y, const char* const* rows, int h);
    void begin_content() { content_ = true; }

    // Diagnóstico para os testes de layout.
    int clipped() const { return clipped_; }
    int band_violations() const { return band_; }

private:
    uint8_t* fb_;
    int clipped_ = 0, band_ = 0;
    bool content_ = false;
};

// Copia s para out cortando no máximo de caracteres que cabem em max_w pixels na escala dada.
void fit_text(char* out, int cap, const char* s, int max_w, int scale = 1);
