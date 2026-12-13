#include "oled_gfx.h"
#include <cstring>
#include "font6x8.h"

Canvas::Canvas(uint8_t* fb) : fb_(fb) { clear(); }

void Canvas::clear() { memset(fb_, 0, OLED_W * OLED_H / 8); }

void Canvas::pixel(int x, int y) {
    if (x < 0 || x >= OLED_W || y < 0 || y >= OLED_H) { clipped_++; return; }
    if (content_ && y < CONTENT_TOP) band_++;
    fb_[(y >> 3) * OLED_W + x] |= 1 << (y & 7);
}
void Canvas::hline(int x0, int x1, int y) { for (int x = x0; x <= x1; x++) pixel(x, y); }
void Canvas::vline(int x, int y0, int y1) { for (int y = y0; y <= y1; y++) pixel(x, y); }
void Canvas::dotted_hline(int x0, int x1, int y) { for (int x = x0; x <= x1; x += 2) pixel(x, y); }
void Canvas::fill_rect(int x, int y, int w, int h) { for (int j = 0; j < h; j++) hline(x, x + w - 1, y + j); }

// UTF‑8 → ASCII (acentos do português viram a letra sem acento)
static char fold(const char*& s) {
    uint8_t c = (uint8_t)*s++;
    if (c < 0x80) return (c >= 32 && c <= 126) ? (char)c : '?';
    if (c != 0xC3 || !*s) { while ((uint8_t)*s >= 0x80 && (uint8_t)*s < 0xC0) s++; return '?'; }
    uint8_t d = (uint8_t)*s++;
    static const char map[] = "AAAAAAACEEEEIIII" "DNOOOOOxOUUUUYPs" "aaaaaaaceeeeiiii" "dnooooo/ouuuuypy";
    return (d >= 0x80 && d <= 0xBF) ? map[d - 0x80] : '?';
}

static int char_count(const char* s) {
    int n = 0;
    while (*s) { fold(s); n++; }
    return n;
}

namespace {
struct Glyph {
    const uint8_t* g;
    bool at(int x, int y) const { return x >= 0 && x < 5 && y >= 0 && y < 7 && (g[x] >> y) & 1; }
};
}

// Scale2x (EPX): cada pixel vira 2×2 e os cantos seguem as diagonais dos vizinhos.
static void glyph2x(Canvas& c, int x0, int y0, const Glyph& gl) {
    for (int y = 0; y < 7; y++)
        for (int x = 0; x < 5; x++) {
            bool P = gl.at(x, y), A = gl.at(x, y - 1), B = gl.at(x + 1, y), C = gl.at(x - 1, y), D = gl.at(x, y + 1);
            bool e[4] = {P, P, P, P};
            if (C == A && C != D && A != B) e[0] = A;
            if (A == B && A != C && B != D) e[1] = B;
            if (D == C && D != B && C != A) e[2] = C;
            if (B == D && B != A && D != C) e[3] = D;
            for (int i = 0; i < 4; i++)
                if (e[i]) c.pixel(x0 + x * 2 + (i & 1), y0 + y * 2 + (i >> 1));
        }
}

// Scale3x: mesma ideia em 3×3.
static void glyph3x(Canvas& c, int x0, int y0, const Glyph& gl) {
    for (int y = 0; y < 7; y++)
        for (int x = 0; x < 5; x++) {
            bool A = gl.at(x - 1, y - 1), B = gl.at(x, y - 1), C = gl.at(x + 1, y - 1);
            bool D = gl.at(x - 1, y), E = gl.at(x, y), F = gl.at(x + 1, y);
            bool G = gl.at(x - 1, y + 1), H = gl.at(x, y + 1), I = gl.at(x + 1, y + 1);
            bool e[9];
            for (bool& v : e) v = E;
            if (B != H && D != F) {
                e[0] = D == B ? D : E;
                e[1] = (D == B && E != C) || (B == F && E != A) ? B : E;
                e[2] = B == F ? F : E;
                e[3] = (D == B && E != G) || (D == H && E != A) ? D : E;
                e[5] = (B == F && E != I) || (H == F && E != C) ? F : E;
                e[6] = D == H ? D : E;
                e[7] = (D == H && E != I) || (H == F && E != G) ? H : E;
                e[8] = H == F ? F : E;
            }
            for (int i = 0; i < 9; i++)
                if (e[i]) c.pixel(x0 + x * 3 + i % 3, y0 + y * 3 + i / 3);
        }
}

int Canvas::text(int x, int y, const char* s, int scale, bool smooth) {
    while (*s) {
        Glyph gl{FONT5X7[fold(s) - 32]};
        if (smooth && scale == 2) glyph2x(*this, x, y, gl);
        else if (smooth && scale == 3) glyph3x(*this, x, y, gl);
        else
            for (int col = 0; col < 5; col++)
                for (int row = 0; row < 7; row++)
                    if (gl.at(col, row)) fill_rect(x + col * scale, y + row * scale, scale, scale);
        x += 6 * scale;
    }
    return x;
}

int Canvas::text_width(const char* s, int scale) const {
    int n = char_count(s);
    return n ? (n * 6 - 1) * scale : 0;
}

void Canvas::center(int y, const char* s, int scale) { text((OLED_W - text_width(s, scale)) / 2, y, s, scale); }
void Canvas::right(int y, const char* s, int scale) { text(OLED_W - text_width(s, scale), y, s, scale); }

void Canvas::art(int x, int y, const char* const* rows, int h) {
    for (int r = 0; r < h; r++)
        for (int c = 0; rows[r][c]; c++)
            if (rows[r][c] == '#') pixel(x + c, y + r);
}

void fit_text(char* out, int cap, const char* s, int max_w, int scale) {
    int max_chars = (max_w / scale + 1) / 6;   // n caracteres ocupam (6n - 1) px
    int n = 0, o = 0;
    while (*s && n < max_chars) {
        const char* start = s;
        fold(s);
        int len = (int)(s - start);
        if (o + len >= cap) break;
        memcpy(out + o, start, len);
        o += len;
        n++;
    }
    out[o] = 0;
}
