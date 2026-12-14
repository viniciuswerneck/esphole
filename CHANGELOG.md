# Changelog

## Não lançado

**Novo**
- Estatísticas por aparelho: cartão "Aparelhos" no painel com consultas e bloqueios de hoje,
  IP atual e visto por último, para até 32 aparelhos. Cada aparelho é reconhecido pelo MAC
  (tabela ARP), então continua o mesmo quando o roteador troca o IP. Nome editável no painel,
  gravado na NVS; contadores salvos junto com as estatísticas. A contagem roda na tarefa de
  estatísticas, fora do caminho do DNS (~1 KB de RAM). Novas rotas `GET /api/devices` e
  `POST /api/devices/name`. Lógica em `lib/core/devices`, com testes no PC.

**Corrigido**
- Pausar ou reativar o bloqueio pelo painel agora muda o OLED na hora: a tarefa do display é
  acordada e vai direto para a tela de status ("Pausado, volta em …" ou "Ativo"), acendendo o
  display por 30 s mesmo no modo descanso. Vale também para o clique duplo e para o fim
  automático da pausa. Enquanto pausado, a rotação para na tela de status (o clique ainda troca
  de tela). Lógica em `lib/core/carousel`, com testes no PC.

## 2.1.0 — 2026-12-12

**Novo**
- Atendimento DNS por **IPv6** (UDP/53) reutilizando o mesmo pipeline; IPv6 habilitado no lwIP
  com criação do link-local e SLAAC, endereço exposto em `ip6` no `/api/stats`.
- Painel de métricas no `/api/stats`: latências p50/p95/p99, pico de pendências, quedas por motivo
  (fila de estatísticas, `pending`, parser, socket cliente/upstream, `sendto`), heap e watermark de stack.
- Freio de força bruta no painel: 5 senhas erradas por IP → bloqueio de 60 s.
- Suporte inicial a cartão SD (SDSPI no SPI3: MOSI 23, MISO 19, CLK 18, CS 5), montado em
  `/sdcard`; sem cartão o boot segue normalmente.
- Modo descanso do OLED: em vez de apagar após 10 min, mostra status, bloqueios e um ponto
  piscando com brilho mínimo, mudando de lugar a cada minuto.
- Telas novas no OLED: ícone do estado, barras de sinal Wi-Fi, bloqueios com porcentagem e
  gráfico de barras das últimas 24 h.
- Telas do OLED redesenhadas para o display de duas cores: título na faixa amarela, conteúdo
  na azul, ícones 16×16, letra grande suavizada (Scale2x/Scale3x), nomes bloqueados quebrados
  nos pontos e tela de sistema com sinal e motivo do último reinício.
- Desenho das telas em `lib/core/screens` com testes de layout no PC e prévia colorida
  (`tools/oled_preview.py`).
- Licença MIT.
- Motivo do último reinício no painel (Sistema), em `/api/stats` (`reset_reason`,
  `reset_problem`) e no log do boot.

**Melhorias**
- Drenagem de rajadas por socket (até 16 datagramas) e forward sem cópia extra de 512 bytes.
- Tratamento explícito de saturação: `SERVFAIL` imediato em vez de silêncio.
- `Buf` do painel detecta truncamento e responde 500 em vez de JSON inválido; nomes escapados
  com teto de tamanho no histórico/top lists.
- Fila de eventos de estatísticas 64 → 96; recvmbox UDP 32 → 64.
- Tabela de pendências 32 → 44 vagas com a mesma RAM (buffer por consulta 512 → 320 bytes).
- OLED acorda na hora ao clicar no BOOT (antes podia levar até 1 s no descanso).

**Correções**
- Consistência das métricas (denominador único no snapshot, contadores separados).
- IPv6 link-local criado após o netif subir e recriado a cada reconexão; `scope_id` preservado
  nas respostas a clientes link-local.
- Ordem de inicialização do OLED em relação ao painel web.
- Portal de configuração voltou a funcionar com IPv6 ligado: o IP do cliente no painel agora é
  lido também de endereços IPv4 mapeados (`::ffff:a.b.c.d`).
- Freio de senhas conta só requisições que trazem credencial e separa clientes IPv6.
- Barramento SPI do SD é liberado quando a montagem falha.
- OLED se recupera sozinho de falhas no I²C (reset do barramento + reinicialização, com intervalo
  de 1 s a 60 s); logs repetidos do driver silenciados e stack da tarefa do OLED 3 → 4 KB.

## 2.0.0

Versão anterior (painel web, bloqueio por lista Bloom, cache, pausa, OTA, portal cativo).
