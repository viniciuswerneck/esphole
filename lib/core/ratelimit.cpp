#include "ratelimit.h"

const FailThrottle::Slot* FailThrottle::find(uint32_t ip) const {
    for (const auto& s : slots_) if (s.used && s.ip == ip) return &s;
    return nullptr;
}

FailThrottle::Slot& FailThrottle::slot_for(uint32_t ip, uint32_t now_ms) {
    for (auto& s : slots_) if (s.used && s.ip == ip) return s;
    for (auto& s : slots_) if (!s.used) { s = Slot{}; s.used = true; s.ip = ip; return s; }
    // Sem vaga: reaproveita a entrada mais antiga (nunca deixa o atacante sem freio).
    Slot* oldest = &slots_[0];
    for (auto& s : slots_) {
        int32_t d = (int32_t)(now_ms - s.last);
        int32_t od = (int32_t)(now_ms - oldest->last);
        if (d > od) oldest = &s;
    }
    *oldest = Slot{};
    oldest->used = true;
    oldest->ip = ip;
    return *oldest;
}

bool FailThrottle::blocked(uint32_t ip, uint32_t now_ms) const {
    const Slot* s = find(ip);
    if (!s || !s->until) return false;
    return (int32_t)(s->until - now_ms) > 0;
}

bool FailThrottle::fail(uint32_t ip, uint32_t now_ms) {
    Slot& s = slot_for(ip, now_ms);
    if (s.until) {
        if ((int32_t)(s.until - now_ms) > 0) return true;   // já bloqueado
        s.until = 0;
        s.fails = 0;                                       // bloqueio expirou: recomeça
    }
    if (s.fails && (uint32_t)(now_ms - s.last) > WINDOW_MS) s.fails = 0;
    s.last = now_ms;
    if (++s.fails >= MAX_FAILS) {
        s.until = now_ms + BLOCK_MS;
        return true;
    }
    return false;
}

void FailThrottle::success(uint32_t ip) {
    for (auto& s : slots_) if (s.used && s.ip == ip) { s = Slot{}; return; }
}
