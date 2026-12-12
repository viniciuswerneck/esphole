# Execução — Item 0: baseline e métricas

Objetivo (do `PLANO.md`): instrumentar o hot path do DNS com contadores de queda por motivo, latência p50/p95/p99, pico de pendências, heap mínimo e watermarks de stack, expondo no `/api/stats` e no log periódico.

Escopo: somente instrumentação/observabilidade. Nenhuma mudança de comportamento de bloqueio/forwarding.

Verificação global: `pio test -e native` (todos os testes) e `pio run -e esp32` (compilação do firmware).

## Task 1: módulo de métricas no core

Criar `lib/core/metrics.h` e `lib/core/metrics.cpp`:

- `LatencyHist` com 16 buckets por limites `{1,2,4,8,16,32,64,128,256,512,1024,2048,4096,8192,16384,32768}` ms:
  - `add(uint32_t ms)`: incrementa o primeiro bucket cujo limite >= ms (0 cai no bucket `1`).
  - `percentile(double p)` (0..100): rank = ceil(p/100*count), clamp [1,count]; retorna o limite superior do bucket que contém o rank; `count()==0` ou `p<=0` → 0.
  - `reset()`, `count()`.
- `Metrics` com contadores atômicos (`std::atomic<uint32_t>`):
  - `inc_queries`, `inc_blocked`, `inc_cached`, `inc_forwarded`, `inc_rewritten`, `inc_failed`
  - `inc_drop_parse`, `inc_drop_pending`, `inc_drop_statsq`, `inc_drop_socket`
  - `inc_upstream_timeout`
  - `latency(uint32_t ms)`
  - `observe_pending(int used)` (pico monotônico)
  - `snapshot()` → `MetricsSnapshot` com todos os contadores, `pending_peak`, `p50_ms`, `p95_ms`, `p99_ms`, `latency_samples`
  - `reset()`
- Instância global `extern Metrics g_metrics;`.

Testes (escrever antes): `test/test_metrics/test_main.cpp` no estilo Unity dos outros testes.
Casos: contadores zerados/incremento; `reset` limpa; bucket de 0→1, 5→8, 100→128; percentis com distribuição conhecida; `pending_peak` não regride; snapshot reflete os contadores.

Passos:
1. Escrever `test/test_metrics/test_main.cpp` e adicionar ao `main()` do teste.
2. Rodar `pio test -e native -f test_metrics` e ver falhar por ausência de `metrics.h`.
3. Implementar `lib/core/metrics.h`/`.cpp` mínimo.
4. Rodar `pio test -e native -f test_metrics` → passar.
5. Rodar `pio test -e native` → tudo passar.
6. Commit: `feat: módulo de métricas do DNS no core`.

## Task 2: instrumentar o servidor DNS

Em `src/dns_server.cpp` (e `src/dns_server.h`):

- `handle_client`: `g_metrics.inc_queries()` na entrada.
- `ParseResult::Drop` e `FormErr`: `g_metrics.inc_drop_parse()`.
- Falha de alocação de `Pending` (sem upstream/tabela cheia): `g_metrics.inc_drop_pending()`.
- `emit(...)`: mapear `Outcome` para `inc_blocked/inc_cached/inc_forwarded/inc_rewritten/inc_failed`; registrar `g_metrics.latency(lat)`; quando a fila de stats estiver cheia, `g_metrics.inc_drop_statsq()`.
- `on_timeout`: `g_metrics.inc_upstream_timeout()` a cada timeout de upstream.
- `recvfrom` com retorno negativo: `g_metrics.inc_drop_socket()`.
- No loop do `dns_task`, após processar eventos: `g_metrics.observe_pending(s_pending.used())`.
- Expor `TaskHandle_t dns_task_handle();` (preenchido no `xTaskCreatePinnedToCore`).

Passos:
1. Aplicar a instrumentação.
2. Rodar `pio test -e native` → tudo passar.
3. Rodar `pio run -e esp32` → compilar.
4. Commit: `feat: instrumentar métricas no servidor DNS`.

## Task 3: watermarks, log periódico e `/api/stats`

- `src/oled.cpp`/`oled.h`: guardar o handle da task e expor `TaskHandle_t oled_task_handle();`.
- `src/main.cpp`/`app.h`: guardar o handle da task de stats e expor `TaskHandle_t stats_task_handle();`.
- `src/main.cpp` (`stats_task`): no bloco de gravação a cada 15 min, logar `ESP_LOGI` com heap livre/mínimo, watermarks (`uxTaskGetStackHighWaterMark`) de dns/stats/oled e snapshot de métricas (queries, drops por motivo, p50/p95/p99, pending_peak, upstream_timeouts).
- `src/web.cpp` (`h_stats`): incluir no JSON `"metrics":{...}` com os campos do snapshot e `"stacks":{"dns":..,"stats":..,"oled":..}` e `"heap_min":...`; aumentar `Buf` para 8192.
- Web roda na task interna do httpd (sem handle próprio) — registrar essa limitação no ledger.

Passos:
1. Aplicar as mudanças.
2. Rodar `pio test -e native` → tudo passar.
3. Rodar `pio run -e esp32` → compilar.
4. Commit: `feat: expor métricas e watermarks no painel e no log`.
