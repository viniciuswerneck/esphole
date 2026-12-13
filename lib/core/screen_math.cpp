#include "screen_math.h"

void bar_heights_scaled(const uint32_t* vals, int n, uint8_t max_h, uint32_t scale_max, uint8_t* out) {
    for (int i = 0; i < n; i++) {
        if (!scale_max || !vals[i]) { out[i] = 0; continue; }
        uint64_t h = (uint64_t)vals[i] * max_h / scale_max;
        if (h == 0) h = 1;
        if (h > max_h) h = max_h;
        out[i] = (uint8_t)h;
    }
}

void bar_heights(const uint32_t* vals, int n, uint8_t max_h, uint8_t* out) {
    uint32_t mx = 0;
    for (int i = 0; i < n; i++) if (vals[i] > mx) mx = vals[i];
    bar_heights_scaled(vals, n, max_h, mx, out);
}

int rssi_bars(int rssi) {
    if (rssi >= 0) return 0;
    if (rssi >= -55) return 4;
    if (rssi >= -67) return 3;
    if (rssi >= -77) return 2;
    return 1;
}

uint32_t percent(uint32_t part, uint32_t whole) {
    return whole ? (uint32_t)((uint64_t)part * 100 / whole) : 0;
}
