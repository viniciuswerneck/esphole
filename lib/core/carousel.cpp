#include "carousel.h"

bool carousel_tick(Carousel& c, uint32_t now_ms, bool paused, uint32_t rotate_ms, int count) {
    if (paused != c.paused) {
        c.paused = paused;
        c.screen = 0;
        c.changed_ms = now_ms;
        return true;
    }
    if (paused && c.screen == 0) return false;   // pausado: fica no status
    if (now_ms - c.changed_ms >= rotate_ms) carousel_next(c, now_ms, count);
    return false;
}

void carousel_next(Carousel& c, uint32_t now_ms, int count) {
    c.screen = (c.screen + 1) % count;
    c.changed_ms = now_ms;
}
