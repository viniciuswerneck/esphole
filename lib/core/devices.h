#pragma once
#include <cstddef>
#include <cstdint>

// Aparelhos da rede: quem consulta e quanto, identificado pelo MAC (os IPs mudam).
// Testável no PC; o firmware alimenta pela tarefa de estatísticas, fora do caminho do DNS.

struct Device {
    uint8_t mac[6];
    bool has_mac;
    uint32_t ip;            // último IPv4 visto (ordem de rede)
    uint32_t day;           // dia local dos contadores
    uint32_t q_today, b_today;
    uint32_t last_seen;     // unix (ou uptime sem NTP)
    uint32_t mac_checked;   // última busca do MAC (com ou sem sucesso)
};

class DeviceTable {
public:
    static constexpr int MAX = 32;
    static constexpr uint32_t MAC_REFRESH_S = 300;   // aparelho com MAC: confere se o IP mudou de dono
    static constexpr uint32_t MAC_RETRY_S = 10;      // aparelho sem MAC: nova tentativa
    // Conta uma consulta. mac = nullptr se não conhecido. now = unix (ou uptime), day = dia local.
    void record(uint32_t ip, const uint8_t* mac, bool blocked, uint32_t now, uint32_t day);
    // true se vale procurar o MAC deste IP agora.
    bool needs_mac(uint32_t ip, uint32_t now) const;
    // A busca do MAC deste IP falhou agora: adia a próxima.
    void mac_lookup_failed(uint32_t ip, uint32_t now);
    // Cópia ordenada por consultas de hoje (desc); contadores de dias antigos saem zerados.
    int sorted(Device* out, int max, uint32_t day) const;
    size_t save(uint8_t* out, size_t cap) const;   // 0 se não couber
    bool load(const uint8_t* in, size_t n);        // false (e tabela vazia) se inválido
    static size_t saved_size();
    int size() const { return n_; }
private:
    Device* by_ip(uint32_t ip);
    const Device* by_ip(uint32_t ip) const;
    Device* slot(uint32_t now);
    Device dev_[MAX] = {};
    int n_ = 0;
};

uint32_t local_day(uint32_t unix_s);   // dia em UTC−3 (fuso fixo do aparelho)
void mac_to_hex(const uint8_t mac[6], char out[13]);
// Copia name para out, até 24 caracteres, sem '"', '\\', '<', '>' nem controle. Retorna o tamanho.
size_t sanitize_device_name(const char* name, char* out, size_t cap);
