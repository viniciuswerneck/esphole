#include "pending.h"

Pending* PendingTable::alloc(uint32_t now_ms, uint16_t (*rng)()) {
    Pending* slot = nullptr;
    for (auto& p : slots_) if (!p.used) { slot = &p; break; }
    if (!slot) return nullptr;
    uint16_t id = 0;
    for (int attempt = 0; attempt < 64; attempt++) {
        id = rng();
        if (!find(id)) break;
        id = 0;
    }
    if (!id || find(id)) {                       // gerador ruim: varre até achar um livre
        for (uint32_t c = 1; c <= 0xFFFF; c++) if (!find((uint16_t)c)) { id = (uint16_t)c; break; }
    }
    slot->used = true;
    slot->up_id = id;
    slot->sent_ms = slot->first_ms = now_ms;
    slot->tries = 0;
    slot->upstream = 0;
    slot->query_len = 0;
    used_++;
    if (used_ > peak_) peak_ = used_;
    return slot;
}

Pending* PendingTable::find(uint16_t up_id) {
    for (auto& p : slots_) if (p.used && p.up_id == up_id) return &p;
    return nullptr;
}

void UpstreamSet::set(const uint32_t* ips, int n) {
    n_ = 0;
    for (int i = 0; i < n && n_ < MAX; i++) if (ips[i]) ips_[n_++] = ips[i];
    for (auto& f : fails_) f = 0;
    active_ = 0;
}

int UpstreamSet::index_of(uint32_t ip) const {
    for (int i = 0; i < n_; i++) if (ips_[i] == ip) return i;
    return -1;
}

void UpstreamSet::on_success(int i, uint32_t) {
    if (i >= 0 && i < n_) fails_[i] = 0;
}

void UpstreamSet::on_timeout(int i, uint32_t now_ms) {
    if (i < 0 || i >= n_) return;
    if (fails_[i] < 255) fails_[i]++;
    if (i == active_ && fails_[i] >= FAILS_TO_SWITCH && n_ > 1) {
        active_ = next_after(i);
        switched_ms_ = now_ms;
    }
}

void UpstreamSet::tick(uint32_t now_ms) {
    if (active_ != 0 && n_ > 1 && (uint32_t)(now_ms - switched_ms_) >= PRIMARY_RETRY_MS) {
        active_ = 0;
        fails_[0] = 0;
    }
}

bool UpstreamSet::all_down() const {
    if (!n_) return true;
    for (int i = 0; i < n_; i++) if (fails_[i] < FAILS_TO_SWITCH) return false;
    return true;
}
