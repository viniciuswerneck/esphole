# Modo descanso do OLED — plano de implementação

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Trocar o desligamento total do OLED após 10 min por um modo descanso de brilho mínimo que mostra status + bloqueios e um ponto piscando, mudando de posição a cada 60 s.

**Architecture:** A lógica pura (texto da linha e sorteio de posição) vai para um módulo novo em `lib/core/` com testes nativos (Unity). `src/oled.cpp` usa esse módulo: no lugar de `power(false)` entra `rest_render()` com contraste mínimo.

**Tech Stack:** ESP-IDF 5 / PlatformIO (`esp32` e `native`), C++17, Unity, SSD1306 por I²C.

**Spec:** `docs/superpowers/specs/2026-12-12-oled-descanso-design.md`

## Global Constraints

- Tela 128×64; fonte 5×7 com avanço de 6 px (`text()` em `oled.cpp`).
- Entrada no descanso: `SLEEP_MS` atual (10 min sem uso). Sem desligamento total em uso normal.
- Contraste: cheio `0xCF` (valor atual do init), descanso `0x01` (comando `0x81`).
- Reposição a cada 60 s; redesenho 1×/s no descanso; ponto alterna a cada 1 s.
- Sem acentos no OLED (o `fold()` já converte). UI/comentários em pt-BR, identificadores em inglês.

## Review Focus

- Status longo (`Pausado 59m59s`) + contagem grande (ex. 4 294 967 295): a linha precisa caber em 128 px com o ponto → `rest_line` trunca. Teste em Task 1.
- Posição sorteada nunca pode cortar texto na borda direita/inferior. Teste em Task 1 (varre muitas sementes).
- Texto mais largo que a tela (largura > 128): posição x = 0, sem underflow. Teste em Task 1.
- Problema novo (Wi-Fi/internet caindo) durante o descanso precisa voltar ao modo normal com brilho cheio — já coberto por `oled_wake(30)`; conferir na placa (Task 2, passo de verificação).
- Clique no BOOT no descanso: primeiro clique só acorda (`oled_is_on()` deve retornar `false` no descanso). Conferir na placa (Task 2).

---

### Task 1: Módulo `rest_screen` no core

**Files:**
- Create: `lib/core/rest_screen.h`, `lib/core/rest_screen.cpp`
- Test: `test/test_rest_screen/test_main.cpp`

**Interfaces:**
- Produces:
  - `constexpr int REST_SCREEN_W = 128, REST_SCREEN_H = 64, REST_CHAR_W = 6, REST_CHAR_H = 8, REST_DOT_GAP = 3, REST_DOT_W = 3;`
  - `constexpr size_t REST_LINE_MAX = 19;` (19×6 + 3 + 3 = 120 ≤ 128)
  - `size_t rest_line(char* out, size_t cap, const char* status, uint32_t blocked_24h);` — formato `"<status>  <n> bloq"`; se passar de `REST_LINE_MAX` caracteres, trunca no fim; retorna o comprimento.
  - `int rest_block_width(size_t chars);` — `chars*REST_CHAR_W + REST_DOT_GAP + REST_DOT_W`.
  - `struct RestPos { int x, y; };`
  - `RestPos rest_position(uint32_t seed, int block_w, int block_h);` — x em `[0, max(0, 128-block_w)]`, y em `[0, max(0, 64-block_h)]`, derivados da semente (ex.: xorshift32); mesma semente → mesma posição.

- [ ] **Step 1: Write the failing tests** em `test/test_rest_screen/test_main.cpp` (mesmo esqueleto de `test/test_ratelimit`):
  - `test_line_format`: `rest_line(b, sizeof b, "Ativo", 1234)` → `"Ativo  1234 bloq"`, retorno 16.
  - `test_line_truncates`: `rest_line(b, sizeof b, "Pausado 59m59s", 4294967295u)` → `strlen(b) == REST_LINE_MAX` e retorno igual.
  - `test_line_small_cap`: `cap = 6` → `strlen(b) == 5`, sem estouro.
  - `test_block_width`: `rest_block_width(19) == 120`.
  - `test_position_in_bounds`: para `seed` de 0 a 9999 com `block_w = 120, block_h = 8`: `0 <= x <= 8`, `0 <= y <= 56`.
  - `test_position_varies`: entre as sementes 0..99 aparecem pelo menos 5 valores distintos de `y`.
  - `test_position_deterministic`: mesma semente → mesmo `RestPos`.
  - `test_position_wider_than_screen`: `block_w = 200` → `x == 0`.

- [ ] **Step 2: Run to verify it fails**
  Run: `pio test -e native -f test_rest_screen`
  Expected: FAIL (`rest_screen.h` não existe).

- [ ] **Step 3: Implement** `rest_screen.h/.cpp` com as assinaturas acima (sem alocação, sem dependência de IDF).

- [ ] **Step 4: Run to verify it passes**
  Run: `pio test -e native` → todos os testes passam (83 antigos + 8 novos).

- [ ] **Step 5: Commit**
  ```bash
  git add lib/core/rest_screen.h lib/core/rest_screen.cpp test/test_rest_screen/test_main.cpp
  git commit -m "feat: lógica do modo descanso do OLED (linha e posição)"
  ```

### Task 2: Integrar o descanso no `oled.cpp` + docs

**Files:**
- Modify: `src/oled.cpp` (constantes ~linha 22, `power()` ~45, `oled_task` ~210, `oled_is_on` ~265)
- Modify: `README.md` (seção **OLED**, frase "O display apaga depois de 10 min…"), `CHANGELOG.md`

**Interfaces:**
- Consumes: `rest_line`, `rest_block_width`, `rest_position`, `RestPos`, constantes `REST_*` da Task 1.
- Produces: nenhuma API pública nova; `oled_is_on()` passa a significar "modo normal" (retorna `false` no descanso, para o BOOT continuar só acordando).

- [ ] **Step 1: Implement no `oled.cpp`**
  - `static bool s_rest = false;` e `static void set_rest(bool on)` — envia `{0x81, on ? 0x01 : 0xCF}` só quando muda; garante display ligado (`power(true)`).
  - `static void rest_render(uint32_t now)` — `clear()`; status via `status_text`; bloqueios via `g_stats.day_blocked()` sob `g_stats_mu`; `rest_line`; posição `rest_position(now / 60000 * 2654435761u, rest_block_width(len), 7)` (troca a cada 60 s); `text(x, y, linha)`; ponto 3×3 em `x + len*6 + 3, y + 2` só quando `(now / 1000) % 2 == 0`; `flush()`.
  - Em `oled_task`: `awake` → `set_rest(false); render();` atraso 250 ms; senão → `set_rest(true); rest_render(now);` atraso 1000 ms. Remover o `power(false)` dessa rotina.
  - `oled_is_on()` → `return s_on && !s_rest;`

- [ ] **Step 2: Build**
  Run: `pio run -e esp32` → `SUCCESS`, sem warnings em `oled.cpp`.

- [ ] **Step 3: Testes**
  Run: `pio test -e native` → todos passam.

- [ ] **Step 4: Docs**
  - README, seção OLED: substituir a frase do apagamento por: depois de 10 min sem uso o display entra em **modo descanso** — brilho mínimo, uma linha com status e bloqueios das últimas 24 h e um ponto piscando (se o ponto parar, o ESP travou); a linha muda de lugar a cada minuto para não marcar a tela; clique no BOOT volta ao normal; problemas de Wi-Fi/internet acendem por 30 s.
  - CHANGELOG, em `## 2.1.0` → **Novo**: "Modo descanso do OLED: em vez de apagar após 10 min, mostra status, bloqueios e um ponto piscando com brilho mínimo, mudando de lugar a cada minuto."

- [ ] **Step 5: Gravar e conferir na placa** (encerrar antes qualquer monitor serial que esteja usando `/dev/ttyUSB0`)
  Run: `pio run -e esp32 -t upload`
  Conferir: para testar sem esperar 10 min, compilar temporariamente com `SLEEP_MS = 20 * 1000` e **voltar para 10 min antes do commit**. Verificar: entra no descanso, ponto pisca, brilho baixo; clique no BOOT volta ao normal com brilho cheio; segundo clique troca de tela.

- [ ] **Step 6: Commit**
  ```bash
  git add src/oled.cpp README.md CHANGELOG.md docs/superpowers/specs/2026-12-12-oled-descanso-design.md docs/superpowers/plans/2026-12-12-oled-descanso.md
  git commit -m "feat: modo descanso do OLED em vez de apagar a tela"
  ```
