# Estatísticas por aparelho — plano de implementação

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Tabela no painel com até 32 aparelhos (identificados pelo MAC), com consultas e bloqueios de hoje, visto por último e nome editável.

**Architecture:** `DeviceTable` puro em `lib/core/devices` (testado no PC). A tarefa `stats` (núcleo 0) alimenta a tabela a partir do `QueryEvent`; o MAC vem da tabela ARP do lwIP via `tcpip_api_call`. Nomes e contadores na NVS. `GET /api/devices` e `POST /api/devices/name`; cartão novo no painel.

**Tech Stack:** C++17, ESP-IDF 5 (PlatformIO, `espressif32@6.9.0`), lwIP, NVS, Unity (testes nativos), HTML/JS do painel em `web/index.html`.

**Spec:** `docs/superpowers/specs/2026-12-13-estatisticas-por-aparelho-design.md`

## Global Constraints

- RAM fixa da tabela: 32 entradas, ~1,5 KB. Nada no caminho do DNS (`dns_server.cpp` não muda).
- Identificação pelo MAC; sem MAC, pelo IP até achar.
- "Hoje" = dia local no fuso `<-03>3` (UTC−3 fixo); sem NTP, o relógio é o uptime.
- Reconsultar o MAC no máximo a cada 5 min por aparelho (`MAC_REFRESH_S = 300`).
- Nome: até 24 caracteres, NVS namespace `devnames`, chave = MAC em hexa minúsculo (12 caracteres).
- Escrita pede senha + `X-ESPHole` (`authorized(r)`); leitura sem senha.
- UI, comentários e docs em pt-BR; identificadores em inglês.

## Review Focus

- Tabela cheia (33º aparelho): substitui o visto há mais tempo, nunca trava nem cresce → `test_full_table_evicts_oldest`.
- Aparelho troca de IP (DHCP): mesmo MAC continua a mesma linha, IP atualizado → `test_same_mac_new_ip_is_same_device`.
- Virada do dia: contadores do aparelho zeram na primeira consulta do novo dia → `test_counters_reset_on_new_day`.
- Aparelho visto primeiro só pelo IP e depois com MAC: vira uma linha só → `test_ip_only_entry_gets_mac`.
- `load` com blob de tamanho errado (versão antiga/corrompida) devolve false e deixa a tabela vazia → `test_load_rejects_bad_size`.
- Nome com `"`, `<`, `\` ou controle: firmware remove; o painel escapa ao exibir → `test_sanitize_name`.

---

### Task 1: `DeviceTable` no núcleo

**Files:**
- Create: `lib/core/devices.h`, `lib/core/devices.cpp`
- Test: `test/test_devices/test_main.cpp`

**Interfaces:**
- Produces:
  ```cpp
  struct Device { uint8_t mac[6]; bool has_mac; uint32_t ip; uint32_t day, q_today, b_today, last_seen, mac_checked; };
  class DeviceTable {
  public:
      static constexpr int MAX = 32;
      static constexpr uint32_t MAC_REFRESH_S = 300;
      // Conta uma consulta. mac = nullptr se não conhecido. now = unix (ou uptime), day = dia local.
      void record(uint32_t ip, const uint8_t* mac, bool blocked, uint32_t now, uint32_t day);
      // true se vale procurar o MAC deste IP agora (IP novo, sem MAC, ou mac_checked há >= MAC_REFRESH_S).
      bool needs_mac(uint32_t ip, uint32_t now) const;
      int sorted(Device* out, int max, uint32_t day) const;   // por q_today desc; zera q/b de dias antigos na cópia
      size_t save(uint8_t* out, size_t cap) const;
      bool load(const uint8_t* in, size_t n);
      static size_t saved_size();
      int size() const;
  };
  uint32_t local_day(uint32_t unix_s);                     // (unix_s - 3*3600) / 86400
  void mac_to_hex(const uint8_t mac[6], char out[13]);
  // Copia name para out (cap ≥ 25), corta em 24, remove '"', '\\', '<', '>' e < 0x20. Retorna o tamanho.
  size_t sanitize_device_name(const char* name, char* out, size_t cap);
  ```

- [ ] **Step 1: Testes que falham** em `test/test_devices/test_main.cpp` (Unity, `main` como nos outros testes):
  - `test_counts_by_device`: `record(ip1,macA,false,..)` ×2 e `record(ip1,macA,true,..)` → `sorted` dá 1 aparelho, `q_today==3`, `b_today==1`.
  - `test_same_mac_new_ip_is_same_device`: macA com ip1 e depois ip2 → 1 aparelho, `ip==ip2`, `q_today==2`.
  - `test_ip_only_entry_gets_mac`: `record(ip1,nullptr,..)` e depois `record(ip1,macA,..)` → 1 aparelho, `has_mac`, `q_today==2`.
  - `test_counters_reset_on_new_day`: 5 consultas no dia 100, 1 no dia 101 → `q_today==1`; e `sorted(..., 101)` de aparelho só visto no dia 100 mostra `q_today==0`.
  - `test_full_table_evicts_oldest`: 32 MACs com `now` 1..32, 33º com now 33 → `size()==32` e o MAC de now=1 sumiu.
  - `test_sorted_by_queries`: 3 aparelhos com 1, 5, 3 consultas → ordem 5, 3, 1.
  - `test_needs_mac`: IP desconhecido → true; logo após `record` com MAC em now=1000 → false em 1299, true em 1300; entrada sem MAC → true.
  - `test_save_load_roundtrip` e `test_load_rejects_bad_size` (`load(buf, saved_size()-1)` → false, `size()==0`).
  - `test_local_day`: `local_day(86400 + 3*3600) == 1` e `local_day(86400 + 3*3600 - 1) == 0` (meia-noite em UTC−3); valores abaixo de 3 h dão dia 0.
  - `test_sanitize_name`: `"TV \"sala\" <b>\\"` → `"TV sala b"`; 30 caracteres → 24; `mac_to_hex({0xAA,0x0B,...})` → `"aa0b..."`.
- [ ] **Step 2:** `pio test -e native -f test_devices` → falha de compilação (sem `devices.h`).
- [ ] **Step 3:** Implementar. Busca: primeiro por MAC (se `mac`), senão entrada sem MAC com mesmo IP; uma entrada sem MAC com o IP vira a do MAC. Ao gravar um MAC, `mac_checked = now`. Formato do `save`: magic `'DEV1'` + `Device[MAX]` + `n` (tamanho fixo).
- [ ] **Step 4:** `pio test -e native` → todos passam.
- [ ] **Step 5:** commit `feat: tabela de aparelhos no núcleo (lib/core/devices)`.

### Task 2: Firmware — MAC, contagem, NVS e API

**Files:**
- Modify: `src/net.h`, `src/net.cpp` (busca do MAC), `src/app.h` + `src/main.cpp` (instância, contagem, salvar/restaurar), `src/storage.h`, `src/storage.cpp` (blob `devices`, nomes), `src/web.cpp` (rotas)

**Interfaces:**
- Consumes: Task 1 inteira.
- Produces:
  ```cpp
  bool net_mac_for_ip(uint32_t ip_netorder, uint8_t mac[6]);          // net.h; etharp_find_addr via tcpip_api_call no netif STA
  extern DeviceTable g_devices;                                         // app.h; protegido por g_stats_mu
  bool storage_devices_save(const DeviceTable& t);                      // storage.h; NVS blob "devices" no mesmo namespace de "stats"
  bool storage_devices_load(DeviceTable& t);
  bool storage_device_name_get(const uint8_t mac[6], char* out, size_t cap);   // namespace "devnames"
  bool storage_device_name_set(const uint8_t mac[6], const char* name);        // nome vazio apaga a chave
  ```

- [ ] **Step 1:** `net_mac_for_ip`: `tcpip_api_call` com struct {ip, mac, ok}; dentro, `etharp_find_addr(netif_sta, &ip, &eth, &ipret) >= 0` copia o MAC. `CONFIG_LWIP_TCPIP_CORE_LOCKING` está desligado, por isso não chamar direto.
- [ ] **Step 2:** `stats_task`: ao receber um evento com `client_ip != 0`, se `g_devices.needs_mac(ip, now)` chama `net_mac_for_ip` **fora** do `g_stats_mu` e depois `g_devices.record(ip, mac_ou_null, e.outcome == Outcome::Blocked, now, local_day(now))` dentro do mutex. Usar `e.unix_time` como `now`. Sem NTP (`!net_time_valid()`), `day = now / 86400`.
- [ ] **Step 3:** `app_save_stats()` também chama `storage_devices_save`; boot chama `storage_devices_load` logo após `storage_stats_load`.
- [ ] **Step 4:** `GET /api/devices` → `{"day":N,"devices":[{"mac":"aabb…","ip":"192.168.0.42","name":"TV","q":123,"b":45,"seen":unix}]}` (até 32, ordem de `sorted`, `name` vazio se não houver, escapado como os outros JSON). `POST /api/devices/name?mac=<12 hex>&name=<url-encoded>`: `authorized`, MAC válido (12 hex), `sanitize_device_name`, grava; 400 para MAC inválido. Registrar rotas na tabela de `web.cpp`; conferir `max_uri_handlers`.
- [ ] **Step 5:** `pio run -e esp32` → SUCCESS; `pio test -e native` → todos passam.
- [ ] **Step 6:** commit `feat: contagem por aparelho no firmware e /api/devices`.

### Task 3: Painel e documentação

**Files:**
- Modify: `web/index.html`, `README.md` (Recursos, API HTTP, Limitações), `CHANGELOG.md` (`Não lançado`)

- [ ] **Step 1:** Cartão "Aparelhos" depois de "Mais consultados/Mais bloqueados": tabela Nome (ou MAC formatado `aa:bb:…` em cinza se sem nome) | IP | Consultas hoje | Bloqueadas | Visto (“agora”, “há 5 min”, “há 2 h”). Carrega no `refresh()` junto com `/api/stats`. Clicar no nome → `prompt('Nome do aparelho', atual)` → `POST /api/devices/name` → toast "Nome salvo". Texto vindo do ESP sempre escapado (mesma função usada nas tabelas atuais).
- [ ] **Step 2:** `pio run -e esp32` (o `gzip_web.py` regera o `.gz`) → SUCCESS.
- [ ] **Step 3:** README e CHANGELOG atualizados, incluindo a limitação de IPv6.
- [ ] **Step 4:** commit `feat: cartão Aparelhos no painel`.
