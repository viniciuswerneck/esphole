# Plano de melhorias / otimização (ESP32)

Consolidado da análise do projeto (v2, ESP32-WROOM-32 4 MB, ESP-IDF). Objetivo: extrair mais do ESP32, aumentar vazão/confiabilidade e fechar lacunas conhecidas. Sem implementar aqui — este é o roteiro.

## 0) Baseline e medição (fazer primeiro)
- [ ] Definir benchmark reprodutível (`tools/dnsbench.py`): cache-hit, domínio bloqueado, forwarding, upstream lento/fora.
- [ ] Instrumentar o hot path (`src/dns_server.cpp`): latência p50/p95/p99 (cliente→resposta), pico de `pending` usado, pendências esgotadas, timeouts/failover de upstream.
- [ ] Expor contadores de queda por motivo: fila de stats cheia (`s_drops`), pending cheio, parse/drop, erros de socket.
- [ ] Medir memória em runtime: heap livre/mínimo, watermark de stack (`uxTaskGetStackHighWaterMark`) das tasks DNS/stats/web/OLED.
- [ ] Registrar métricas periódicas no log e/ou expor em `/status`.
- **Critério:** identificar o teto real (CPU, RAM/lwIP, Wi-Fi, contenção de tarefa/fila) antes de otimizar.

## 1) Throughput do DNS (100+ q/s)
- [ ] Revisar o loop de `dns_server`: garantir I/O não bloqueante (`select`/timeout curto) e ciclo claro (recebe cliente → recebe upstream → expira/reenvia pendências).
- [ ] Tratar saturação explicitamente: quando `PendingTable` (32) lotar, responder **SERVFAIL imediato** (falha rápida) em vez de drop silencioso.
- [ ] Reduzir trabalho por pacote: normalizar nome 1x; decidir cedo (AP/setup → rewrite/local → whitelist → bloom → cache → forward).
- [ ] Minimizar cópias de buffer (`s_rx/s_tx`) no forward quando seguro.
- [ ] Avaliar prioridade/afinidade das tasks (DNS vs Wi-Fi/TCPIP vs web/stats) com medição; só fixar núcleo se o perfil justificar.

## 2) RAM / heap (margem ~120 KB pós-boot)
- [ ] Ajustar stacks das tasks com base no watermark medido (não no chute).
- [ ] Afinar `cache_kb` padrão/teto pelo hit rate vs bytes/entradas (`lib/core/cache.*`); cache pequeno e eficiente > cache grande pressionando lwIP.
- [ ] Fila de eventos (`g_stats_q`, 64): sob carga perde eventos; aumentar levemente ou agregar contadores quando cheia (sem perder totais).
- [ ] Limitar/visibilizar tamanho de listas próprias (`DomainSet`/`RewriteMap`) para evitar fragmentação.
- [ ] Manter zero alocação dinâmica no hot path.

## 3) Rede / lwIP / Wi-Fi
- [ ] Tunar buffers lwIP/socket UDP (`sdkconfig.defaults`, `CONFIG_LWIP_*`, RX/TX) dentro da RAM disponível; validar com benchmark.
- [ ] Confirmar que logging no caminho quente não derruba vazão (nível menor em release para consultas).
- [ ] Verificar buffers `SO_RCVBUF/SNDBUF` dos sockets DNS/upstream conforme necessidade.

## 4) Bloom / lookup
- [ ] Manter ordem que poupa trabalho: whitelist/rewrite/cache antes do Bloom (evita k acessos aleatórios à flash mmap).
- [ ] Revisar parâmetros do gerador (`tools/build_bloom.py`) apenas se mudar metas (falso positivo/contagem/tamanho).
- [ ] Não micro-otimizar bit-test: custo é fixo em `k`; otimizar quantas vezes o Bloom é consultado.
- [ ] Preservar `dns_bloom_detach/attach` ao remapear/atualizar a lista (já existe).

## 5) Build / binário
- [ ] Confirmar perfil de otimização de release e avaliar LTO (tamanho/ICache) com medição de latência.
- [ ] Reduzir log verboso no hot path em build de produção.
- [ ] Revisar partições apenas se necessário (hoje 2 MB bloom + OTA duplo).

## 6) Confiabilidade / segurança (LAN)
- [ ] Auditar limites de entrada: nomes DNS, payloads HTTP, upload/tamanho de lista, campos de config.
- [ ] Rate limit simples / proteção contra brute force no admin (mesmo em LAN).
- [ ] Manter postura explícita “LAN-only” (HTTP, sem exposição à internet).
- [ ] Adicionar testes de estresse/borda: pending cheio, fila cheia, resposta malformada, TTL extremo, upstream intermitente.

## 7) IPv6 — fechar bypass de DNS (problema citado)
**Problema:** o ESP atende DNS só por IPv4 (UDP/53). Se o roteador anunciar DNS por IPv6 (RA/RDNSS/DHCPv6), clientes podem resolver por IPv6 e contornar o bloqueio.

- [ ] **Contorno imediato (sem firmware):** desativar anúncio de DNS por IPv6 no roteador e anunciar apenas o DNS IPv4 do ESP.
- [ ] **Solução completa (firmware):**
  - [ ] Adicionar listener UDP IPv6 (`AF_INET6`, porta 53) em `src/dns_server.cpp`.
  - [ ] Reutilizar o mesmo pipeline (parse → listas/bloom → cache → forward → resposta).
  - [ ] Habilitar/validar IPv6 no lwIP/ESP-IDF (`sdkconfig`) e obter endereço IPv6 do ESP (link-local/global).
  - [ ] Suportar upstream IPv6 (ou manter upstream v4 com transporte v6 conforme desenho).
  - [ ] Documentar configuração do roteador para anunciar o IPv6 do ESP (RDNSS/DHCPv6).
  - [ ] Medir impacto em RAM/sockets/latência e cobrir com testes.

## Ordem sugerida
1. Medição + benchmark reprodutível (item 0).
2. Tunagem lwIP/buffers + prioridades/stacks (itens 2, 3).
3. Endurecer loop DNS para saturação (item 1).
4. Afinar cache/fila (item 2).
5. IPv6 (item 7) — contorno no roteador já; firmware depois.
6. Micro-otimizações de CPU só se o perfil mostrar CPU como teto.
