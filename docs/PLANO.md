# Plano de melhorias / otimização (ESP32)

Consolidado da análise do projeto (v2, ESP32-WROOM-32 4 MB, ESP-IDF). Objetivo: extrair mais do ESP32, aumentar vazão/confiabilidade e fechar lacunas conhecidas. Sem implementar aqui — este é o roteiro.

## 0) Baseline e medição (fazer primeiro)
- [x] Definir benchmark reprodutível (`tools/dnsbench.py`): cache-hit, domínio bloqueado, forwarding, upstream lento/fora.
- [x] Instrumentar o hot path (`src/dns_server.cpp`): latência p50/p95/p99 (cliente→resposta), pico de `pending` usado, pendências esgotadas, timeouts/failover de upstream.
- [x] Expor contadores de queda por motivo: fila de stats cheia (`s_drops`), pending cheio, parse/drop, erros de socket (cliente/upstream separados).
- [x] Medir memória em runtime: heap livre/mínimo e watermark de stack (`uxTaskGetStackHighWaterMark`) das tasks DNS/stats/OLED (web roda na task interna do httpd, sem handle exposto).
- [x] Registrar métricas periódicas no log e expor em `/api/stats`.
- **Critério:** identificar o teto real (CPU, RAM/lwIP, Wi-Fi, contenção de tarefa/fila) antes de otimizar.

## 1) Throughput do DNS (100+ q/s)
- [x] Revisar o loop de `dns_server`: `select` com timeout curto + dreno de até 16 datagramas por socket (rajadas).
- [x] Tratar saturação explicitamente: quando `PendingTable` (32) lotar, responder **SERVFAIL imediato** (falha rápida) em vez de drop silencioso.
- [x] Reduzir trabalho por pacote: nome normalizado 1x no parser; decisão cedo (AP/setup → rewrite/local → whitelist → bloom → cache → forward).
- [x] Minimizar cópias de buffer no forward: envia direto de `p->query` trocando/restaurando o id (sem `memcpy`).
- [ ] Avaliar prioridade/afinidade das tasks (DNS vs Wi-Fi/TCPIP vs web/stats) com medição; só fixar núcleo se o perfil justificar.

## 2) RAM / heap (margem ~120 KB pós-boot)
- [x] Stacks conferidos com watermark real: dns 4,7 KB livres de 6 KB, stats 2,7/4 KB, oled 2,0/3 KB — sem necessidade de ajuste.
- [x] `cache_kb` mantido em 64: com ~86 KB de `heap_min`, o cache atual não pressiona o lwIP (hit rate estável no benchmark).
- [x] Fila de eventos (`g_stats_q`): 64 → 128; contadores de queda por fila cheia já expostos.
- [x] Limitar/visibilizar tamanho de listas próprias: `DomainSet` 2000, `RewriteMap` 200, partição de listas fixa.
- [x] Manter zero alocação dinâmica no hot path (cache/estado alocados no boot; pendências estáticas).

## 3) Rede / lwIP / Wi-Fi
- [x] Tunar buffers lwIP/socket UDP: `RECVMBOX` 32 → 64; TCP mantido enxuto por causa da RAM livre (~39 KB).
- [x] Confirmar que logging no caminho quente não derruba vazão (nenhum log por consulta; só boot/listas/erros).
- [x] Buffers de socket auditados: `SO_RCVBUF` não está habilitado no lwIP (`CONFIG_LWIP_SO_RCVBUF=n`); a fila efetiva é o recvmbox de 64.

## 4) Bloom / lookup
- [x] Manter ordem que poupa trabalho: whitelist/rewrite antes do Bloom; cache depois (bloqueio nunca é cacheado).
- [x] Parâmetros do gerador (`tools/build_bloom.py`) mantidos (metas não mudaram).
- [x] Não micro-otimizar bit-test: custo fixo em `k`; foco em quantas vezes o Bloom é consultado.
- [x] `dns_bloom_detach/attach` preservados ao remapear/atualizar a lista.

## 5) Build / binário
- [x] Perfil de release confirmado: `-Os` (SIZE); sem opção de LTO no IDF usado; binário em 77% da partição.
- [x] Log verboso no hot path: não existe (nenhum log por consulta).
- [x] Partições mantidas (2 MB bloom + OTA duplo).

## 6) Confiabilidade / segurança (LAN)
- [x] Auditar limites de entrada: nomes DNS (label ≤63, ≤253), corpos HTTP (512/4096), upload limitado pela partição, campos de formulário (200 B).
- [x] Rate limit / brute force no admin: 5 falhas por IP → bloqueio de 60 s (`FailThrottle`, sem alocação).
- [x] Postura “LAN-only” mantida (HTTP, sem exposição à internet).
- [x] Testes de estresse/borda: pending cheio, nome raiz/máximo, label vazio/64, truncado, compressão, TTL extremo, upstream intermitente.

## 7) IPv6 — fechar bypass de DNS (problema citado)
**Problema:** o ESP atende DNS só por IPv4 (UDP/53). Se o roteador anunciar DNS por IPv6 (RA/RDNSS/DHCPv6), clientes podem resolver por IPv6 e contornar o bloqueio.

- [ ] **Contorno imediato (sem firmware):** desativar anúncio de DNS por IPv6 no roteador e anunciar apenas o DNS IPv4 do ESP.
- [x] **Solução completa (firmware):**
  - [x] Adicionar listener UDP IPv6 (`AF_INET6`, porta 53) em `src/dns_server.cpp`.
  - [x] Reutilizar o mesmo pipeline (parse → listas/bloom → cache → forward → resposta).
  - [x] Habilitar IPv6 no lwIP/ESP-IDF (`CONFIG_LWIP_IPV6` + autoconfig) e expor endereço link-local/global (`ip6` no `/api/stats`).
  - [x] Upstream mantido em IPv4 por desenho, com transporte de resposta v4/v6.
  - [x] Documentar configuração do roteador (RDNSS/DHCPv6) no README.
  - [x] Medido no hardware (USB): link-local `fe80::22e7:c8ff:fe68:887c` e global SLAAC criados; consultas A por v4, link-local v6 e global v6 respondem; bloqueio (`0.0.0.0`) e cache funcionam por v6; `heap_min` ~85 KB e `send_errors`=0.

## Ordem sugerida
1. Medição + benchmark reprodutível (item 0).
2. Tunagem lwIP/buffers + prioridades/stacks (itens 2, 3).
3. Endurecer loop DNS para saturação (item 1).
4. Afinar cache/fila (item 2).
5. IPv6 (item 7) — contorno no roteador já; firmware depois.
6. Micro-otimizações de CPU só se o perfil mostrar CPU como teto.
