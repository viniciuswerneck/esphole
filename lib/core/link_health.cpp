#include "link_health.h"

bool LinkHealth::fail(uint32_t now_ms) {
    consecutive_++;
    if (!degraded_) {
        if (consecutive_ < FAILS_TO_RECOVER) return false;
        degraded_ = true;
        backoff_ = BACKOFF_MIN_MS;
        next_try_ = now_ms + backoff_;
        recoveries_++;
        return true;
    }
    // Uma tentativa de recuperação falhou: espera o dobro (até o teto).
    backoff_ = backoff_ * 2 > BACKOFF_MAX_MS ? BACKOFF_MAX_MS : backoff_ * 2;
    next_try_ = now_ms + backoff_;
    recoveries_++;
    return false;
}

void LinkHealth::ok() {
    consecutive_ = 0;
    degraded_ = false;
    backoff_ = 0;
}

bool LinkHealth::should_try(uint32_t now_ms) const {
    return !degraded_ || (int32_t)(now_ms - next_try_) >= 0;
}
