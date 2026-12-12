# Changelog

## 2.1.0 — 2026-12-12

**Novo**
- Atendimento DNS por **IPv6** (UDP/53) reutilizando o mesmo pipeline; IPv6 habilitado no lwIP
  com criação do link-local e SLAAC, endereço exposto em `ip6` no `/api/stats`.
- Painel de métricas no `/api/stats`: latências p50/p95/p99, pico de pendências, quedas por motivo
  (fila de estatísticas, `pending`, parser, socket cliente/upstream, `sendto`), heap e watermark de stack.
- Freio de força bruta no painel: 5 senhas erradas por IP → bloqueio de 60 s.

**Melhorias**
- Drenagem de rajadas por socket (até 16 datagramas) e forward sem cópia extra de 512 bytes.
- Tratamento explícito de saturação: `SERVFAIL` imediato em vez de silêncio.
- `Buf` do painel detecta truncamento e responde 500 em vez de JSON inválido; nomes escapados
  com teto de tamanho no histórico/top lists.
- Fila de eventos de estatísticas 64 → 96; recvmbox UDP 32 → 64.

**Correções**
- Consistência das métricas (denominador único no snapshot, contadores separados).
- IPv6 link-local criado após o netif subir e recriado a cada reconexão; `scope_id` preservado
  nas respostas a clientes link-local.
- Ordem de inicialização do OLED em relação ao painel web.

## 2.0.0

Versão anterior (painel web, bloqueio por lista Bloom, cache, pausa, OTA, portal cativo).
