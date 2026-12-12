#pragma once
#include <cstdint>

// Freio simples para tentativas de senha erradas no painel (LAN).
// Sem alocação: algumas entradas fixas, uma por IP.
class FailThrottle {
public:
    static constexpr int SLOTS = 4;
    static constexpr uint32_t MAX_FAILS = 5;
    static constexpr uint32_t BLOCK_MS = 60000;    // bloqueio após MAX_FAILS
    static constexpr uint32_t WINDOW_MS = 60000;   // falhas isoladas expiram

    bool blocked(uint32_t ip, uint32_t now_ms) const;
    bool fail(uint32_t ip, uint32_t now_ms);        // true se começou um bloqueio
    void success(uint32_t ip);

private:
    struct Slot { uint32_t ip = 0, until = 0, last = 0; uint8_t fails = 0; bool used = false; };
    Slot& slot_for(uint32_t ip, uint32_t now_ms);
    const Slot* find(uint32_t ip) const;
    Slot slots_[SLOTS];
};
