#pragma once
#include <cstdint>

// Saúde de um enlace que pode travar (ex.: I²C do OLED). Falhas seguidas levam ao estado
// "degradado": aí o chamador só tenta de novo (com recuperação completa) depois de um
// intervalo que dobra a cada tentativa frustrada, para não martelar o barramento nem o log.
class LinkHealth {
public:
    static constexpr uint32_t FAILS_TO_RECOVER = 3;
    static constexpr uint32_t BACKOFF_MIN_MS = 1000;
    static constexpr uint32_t BACKOFF_MAX_MS = 60000;

    // Registra uma falha; true só na transição para degradado (bom momento para logar).
    bool fail(uint32_t now_ms);
    void ok();
    // Pode usar o enlace agora? Sempre true quando saudável.
    bool should_try(uint32_t now_ms) const;
    bool degraded() const { return degraded_; }
    uint32_t recoveries() const { return recoveries_; }   // tentativas de recuperação agendadas

private:
    uint32_t consecutive_ = 0, backoff_ = 0, next_try_ = 0, recoveries_ = 0;
    bool degraded_ = false;
};
