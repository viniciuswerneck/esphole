# Estatísticas por aparelho — design curto

## Por quê
Saber quais aparelhos da casa mais consultam e mais são bloqueados ("por que a TV faz tanta
consulta?"). Também é a base do bloqueio por horário/grupo (próximo projeto), que precisa
reconhecer cada aparelho.

## Metas / não metas
- Meta: tabela no painel com até 32 aparelhos: nome, IP atual, consultas e bloqueios de hoje,
  visto por último. Nome editável no painel.
- Meta: os IPs mudam na casa (sem reserva no roteador) → o aparelho é identificado pelo **MAC**.
- Não meta: domínios por aparelho, gráfico 24 h por aparelho (versão B, fica para depois).
- Antimeta: deixar o DNS mais lento ou gastar RAM de forma relevante.

## Abordagens consideradas
- **A. Mínima (escolhida):** contadores por aparelho, ~1,5 KB de RAM.
- B. Com gráfico 24 h por aparelho: ~6 KB. Adiada.
- C. Com domínios por aparelho: 30 KB ou mais. Descartada (RAM).

## Como fica
- `lib/core/devices.{h,cpp}` (testável no PC): `DeviceTable` com 32 entradas
  `{mac[6], has_mac, ip, day, q_today, b_today, last_seen}`. `record(ip, mac|null, blocked, now, day)`
  acha pelo MAC (ou pelo IP se ainda sem MAC), zera os contadores quando o dia local muda e,
  cheia, substitui o aparelho visto há mais tempo. `save/load` para persistir.
- Contagem na tarefa `stats` (núcleo 0), junto de `g_stats.record`: o caminho do DNS não muda.
- MAC: `etharp_find_addr` executado na tarefa do lwIP (`tcpip_api_call`, porque o core locking está
  desligado). Só para IP novo ou a cada 5 min por aparelho. Como o ESP acabou de responder ao
  aparelho, o par IP→MAC está na tabela ARP (10 entradas do lwIP; não precisa aumentar).
- Dia local: `localtime` com o fuso já configurado (`<-03>3`). Sem NTP, usa o uptime.
- Nomes: NVS, namespace `devnames`, chave = MAC em hexa (12 caracteres), até 24 caracteres.
  Lidos só quando o painel pede (sem RAM fixa).
- Contadores salvos na NVS (blob `devices`) junto com as estatísticas, a cada 15 min, e
  restaurados no boot.
- API: `GET /api/devices` (sem senha, como `/api/stats`); `POST /api/devices/name?mac=…&name=…`
  (com senha e `X-ESPHole`, como as outras escritas; nome escapado no painel).
- Painel: cartão "Aparelhos" com a tabela, ordenada por consultas de hoje; clicar no nome renomeia.

## Limitações aceitas
- Consultas que chegam por IPv6 não entram na tabela (o `QueryEvent` só leva IPv4 hoje).
- Celular com MAC que troca periodicamente aparece como aparelho novo de vez em quando.
- Aparelho que nunca recebeu resposta não tem MAC: fica identificado pelo IP até ter.

## Decisões do construtor
- Nome sanitizado no firmware (sem `"`, `\`, `<`, controle) além do escape no painel.
- Intervalo de 5 min para reconsultar o MAC.
