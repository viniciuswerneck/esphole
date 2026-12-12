# Execução — itens 1–7 + dívidas do item 0

Continuação do `docs/PLANO.md`. Baseline já capturado no firmware atual (2.0.0, antes destas mudanças):
`tools/dnsbench.py --server 192.168.0.200 --qps 50 --seconds 15` → 750/750 respostas, p50 6,0 ms, p95 13,2 ms, p99 120,5 ms, max 324,2 ms; heap livre 39 KB.

Verificação global: `pio test -e native` e `pio run -e esp32`.

## Task 1: consistência das métricas e dívidas do review

- `lib/core/metrics.*`: `percentile_with_count` (snapshot usa um único `n`); renomear campo para `latency_samples` no JSON; split `drop_socket` em cliente/upstream; contador `setup` para o portal cativo (reconciliar com `queries`).
- `src/web.cpp`: `Buf` detecta truncamento e `send_json` devolve 500 em vez de JSON inválido; chave `latency_samples`; watermarks com unidade explícita (bytes livres).
- `src/main.cpp`: log de métricas em duas linhas (menos stack), switch/default no `emit`, handles.
- `src/oled.cpp`/`main.cpp`: iniciar OLED antes do web server (elimina corrida do handle).
- Testes: `test_metrics` para `percentile_with_count` e contadores novos; actualizar expectativas.

Passos: teste RED → implementar → `pio test -e native` → `pio run -e esp32` → commit.

## Task 2: vazão e RAM do caminho DNS

- `src/dns_server.cpp`: drenar até 16 datagramas por socket após cada `select`; eliminar cópia no `forward` (envia `p->query` com id trocado); `on_timeout` idem.
- `src/main.cpp`: fila de eventos 64 → 128 (com `CONFIG_LOG`? só heap).
- Testes: suíte nativa completa; loop de sockets validado por build ESP32 (glue ESP-only).

Passos: testes RED quando houver lógica de core → implementar → testar → build → commit.

## Task 3: IPv6 de ponta a ponta

- `lib/core/pending.*`: guardar endereço de cliente v4/v6 (com teste nativo).
- `sdkconfig.defaults`: `CONFIG_LWIP_IPV6=y` (+ SLAAC/autoconfig), mantendo o resto enxuto.
- `src/dns_server.cpp`: socket UDP `AF_INET6:53` (`IPV6_V6ONLY=1`) ao lado do v4; mesmo pipeline; resposta pelo socket/endereço de origem; upstream continua v4; portal cativo só para v4.
- `src/net.*`: expor endereço IPv6 link-local/global para o painel.
- `src/web.cpp`: `ip6` no `/api/stats`.
- `README.md`: instruções de RDNSS/DHCPv6 e limitação de upstream v4.
- Testes: `test_pending` cobre armazenamento de endereço v6; build ESP32 valida o resto.

Passos: implementar em passos pequenos → testar → build → commit.

## Task 4: segurança e limites de entrada

- `src/web.cpp`: throttle simples por IP para falhas de autenticação (janela + bloqueio temporário), sem estado dinâmico no hot path.
- Testes de borda em `test_dns_msg`/`test_pending`: consulta truncada/malformada, nome máximo, pending cheio, TTL extremo.
- Auditar `read_body`, upload de listas e campos de config (limites já existentes) e registrar no ledger.

Passos: testes RED → implementar → suíte → build → commit.

## Task 5: lwIP/build e fechamento

- `sdkconfig.defaults`: ajustes conservadores de buffers UDP (recvmbox 32 → 64) e documentar que TCP fica como está por RAM.
- Marcar checkboxes concluídos no `docs/PLANO.md`, actualizar README se necessário.
- Rodar benchmark pós-OTA (quando autorizado) e comparar com o baseline; anotar resultado.
- Suíte nativa + build final; revisão de branch.

Passos: aplicar → testar → build → commit.
