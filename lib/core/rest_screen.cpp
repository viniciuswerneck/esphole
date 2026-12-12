#include "rest_screen.h"
#include <cstdio>
#include <cstring>

size_t rest_line(char* out, size_t cap, const char* status, uint32_t blocked_24h) {
    if (!out || !cap) return 0;
    char tmp[64];
    size_t limit = cap - 1 < REST_LINE_MAX ? cap - 1 : REST_LINE_MAX;
    int n = snprintf(tmp, sizeof tmp, "%s  %u bloq", status, (unsigned)blocked_24h);
    if (n < 0 || (size_t)n > limit) n = snprintf(tmp, sizeof tmp, "%s %u", status, (unsigned)blocked_24h);
    if (n < 0 || (size_t)n > limit) n = snprintf(tmp, sizeof tmp, "%s", status);
    size_t len = n < 0 ? 0 : (size_t)n;
    if (len > limit) len = limit;
    if (len > sizeof tmp - 1) len = sizeof tmp - 1;
    memcpy(out, tmp, len);
    out[len] = 0;
    return len;
}

int rest_block_width(size_t chars) { return (int)chars * REST_CHAR_W + REST_DOT_GAP + REST_DOT_W; }

RestPos rest_position(uint32_t seed, int block_w, int block_h) {
    uint32_t s = seed * 2654435761u + 0x9E3779B9u;   // espalha sementes vizinhas
    s ^= s << 13; s ^= s >> 17; s ^= s << 5;          // xorshift32
    int max_x = REST_SCREEN_W - block_w, max_y = REST_SCREEN_H - block_h;
    RestPos p;
    p.x = max_x > 0 ? (int)(s % (uint32_t)(max_x + 1)) : 0;
    p.y = max_y > 0 ? (int)((s >> 16) % (uint32_t)(max_y + 1)) : 0;
    return p;
}
