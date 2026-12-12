# ESP Hole v2 — projeto

Data: 12/12/2026 · Status: rascunho para aprovação

## 1. Intenção

Escrever do zero um bloqueador de anúncios por DNS para o ESP32 do usuário, aproveitando o hardware ao máximo. Nas palavras do usuário: "uma coisa foda, feita do 0". O v1 (`~/esp32/adbloker`, fork do ESP_hole) funciona, mas tem limites na estrutura:

- atende **uma consulta por vez** e fica parado esperando a internet (0,2–4 s); os aparelhos abandonam o ESP e vão para o DNS reserva, e o painel fica vazio;
- a lista de bloqueio fica em 100 arquivos SPIFFS; cada checagem leva até ~1 s;
- só responde registros A; AAAA e outros tipos voltam vazios;
- o firmware ocupa 96% da partição de 1 MB (Arduino + WiFiManager + AsyncWebServer);
- as estatísticas se perdem a cada reinício; o IP fixo e o Wi‑Fi dependem de recompilar ou apagar a flash.

O v2 é para a rede reserva **<rede reserva>** (roteador da operadora, 192.168.0.1). A rede principal continua com Pi‑hole.

### Princípio: "mini‑max"

Pedido do usuário: **enxuto e otimizado**, usando o OLED que já está ligado. Mínimo de recursos e máximo de desempenho. Cada recurso precisa justificar o espaço e a memória que ocupa. Na dúvida, fica de fora. O que é corte deliberado está marcado em 4.1.

## 2. Hardware (fixo)

- ESP32‑WROOM‑32 (dual core 240 MHz, 520 KB SRAM, ~320 KB de heap utilizável, **4 MB de flash**, sem PSRAM), USB CP2102 em `/dev/ttyUSB0`, MAC `20:e7:c8:68:88:7c`.
- OLED SSD1306 128×64, I2C, SDA = GPIO21, SCL = GPIO22, endereço 0x3C (já ligado). O firmware precisa funcionar sem ele, se não for detectado.

## 3. Objetivos

1. **Rápido e concorrente.** Bloqueadas e cache respondidas sem acessar a rede. Consultas liberadas são repassadas ao servidor upstream sem bloquear o laço, com várias em andamento ao mesmo tempo.
2. **Transparente.** Repassar o pacote de resposta do upstream como veio: todos os tipos de registro (A, AAAA, HTTPS, MX, TXT…), EDNS e DNSSEC. Bloqueio: A → `0.0.0.0`, AAAA → `::`, outros tipos → resposta vazia (NOERROR/NODATA).
3. **Lista grande e rápida.** Filtro bloom numa partição própria da flash, mapeada em memória: checagem em microssegundos, capacidade para ~1 milhão de domínios com falso positivo ≤ 0,05%.
4. **Painel em tempo real**, em português, servido pelo próprio ESP: estatísticas, gráfico de 24 h, mais consultados/bloqueados, últimas consultas ao vivo, clientes por IP, edição das listas, pausar bloqueio, configurações, atualização de firmware e de lista pela web.
5. **Display OLED ao vivo:** IP e status, contadores, último domínio bloqueado, mini gráfico.
6. **Configuração sem recompilar.** Portal próprio no primeiro uso (Wi‑Fi, IP fixo ou DHCP, senha do admin); depois, tudo pelo painel.
7. **Persistência.** Estatísticas e configuração sobrevivem a reinícios, sem gastar a flash.
8. **Estável 24/7.** Watchdog, reconexão de Wi‑Fi, nenhum vazamento de memória, heap livre estável.

### Metas numéricas

| Medida | Meta |
|---|---|
| Checagem no bloom | < 50 µs |
| Resposta bloqueada/cache (processamento no ESP) | < 2 ms |
| Consultas repassadas ao mesmo tempo | ≥ 32 |
| Vazão sustentada | ≥ 200 consultas/s |
| Firmware | ≤ 900 KB (com OTA de duas partições) |
| Heap livre em operação | ≥ 100 KB |

## 4. Não objetivos (v1 do v2)

- DNS criptografado para o upstream (DoH/DoT). Custo de RAM e latência alto; fica para depois.
- Montar a lista de bloqueio no próprio ESP baixando listas da internet. A lista é gerada no PC (script Python) e enviada pela web ou pela USB.
- DHCP próprio, IPv6 no lado do ESP (servir DNS por IPv6) e múltiplos usuários/perfis.
- Compatibilidade com o código do v1. Só o hardware é o mesmo.

### 4.1 Cortes "mini‑max"

As seções 7.x abaixo descrevem a versão completa. **Para o enxuto, valem estes cortes e simplificações:**

| Recurso | No enxuto |
|---|---|
| DNS UDP concorrente, bloom mmap, cache, failover de upstream | **fica**: é o coração |
| Display OLED (7.10) | **fica**, com 3 telas: status/IP, contadores, último bloqueado. Mini gráfico cortado |
| Portal de configuração (7.8) | **fica**, simples: rede, senha, IP fixo opcional |
| Painel web (7.9) | **fica, mínimo**: uma página (contadores, gráfico 24 h, top 10 consultados/bloqueados, editor das listas, upstreams/IP, pausar 5/30 min, upload de firmware e de bloom). Atualiza por consulta a cada 5 s, **sem WebSocket** |
| Registro ao vivo com filtros, tabela de clientes | **cortado** (o anel das últimas 50 consultas fica só na API) |
| Login com sessão HMAC | **simplificado**: senha do admin por HTTP Basic só nas rotas que alteram algo |
| DNS por TCP/53 (7.3) | **cortado**. Respostas com TC=1 são repassadas; o aparelho refaz por TCP, falha e usa o DNS reserva. Raro em uso doméstico |
| mDNS `esphole.local` | **cortado** |
| Upstreams | **2** em vez de 3 (AdGuard e Cloudflare) |
| Rewrites (redirecionamentos) | **fica** (custo quase zero) |
| Tops | top **20** em RAM (top 10 no painel e no NVS) |
| OTA de firmware | **fica** (no IDF custa pouco e evita a USB) |
| Botões BOOT (clique, duplo, 3 s, 10 s) e EN (3 resets) — 7.10.1 | **fica** (custo quase zero) |
| Descanso do OLED (10 min) | **fica** |

Metas enxutas: firmware **≤ 700 KB** e heap livre **≥ 140 KB**. As outras metas de 3 continuam.

## 5. Anti‑objetivos (falha mesmo se "funcionar")

- **Derrubar a internet da rede.** Se nenhum upstream responder, devolver SERVFAIL rápido (≤ 1 s) para os aparelhos irem ao DNS reserva. Nunca ficar sem responder.
- **Gastar a flash:** nada de gravar log por consulta. Gravação periódica e limitada.
- **Exigir recompilar ou apagar a flash** para trocar Wi‑Fi, IP ou upstream.
- **Mexer no roteador:** o firmware nunca tenta configurar o roteador.
- Painel ou display que travem ou atrasem o DNS.

## 6. Abordagens consideradas

| | Abordagem | Prós | Contras |
|---|---|---|---|
| A | Arduino reescrito do zero (PlatformIO) | rápido de fazer; ecossistema conhecido | peso do core Arduino, menos controle de núcleos, memória e partições |
| **B** | **ESP‑IDF puro (PlatformIO, `framework = espidf`)** | controle total de FreeRTOS, núcleos, mmap da flash, `esp_http_server`, OTA nativo; firmware bem menor | mais trabalho |
| — | Otimizar o v1 | — | descartada: o usuário pediu do zero, e os gargalos são estruturais |

**Escolha: B.** O usuário deixou a escolha comigo ("se quiser deixar comigo, vou de B"); pediu só o planejamento por enquanto. É a única opção que aproveita de verdade o hardware (dois núcleos, flash mapeada, binário enxuto).

## 7. Arquitetura

### 7.1 Tarefas e núcleos

- **Núcleo 1, tarefa `dns` (prioridade alta):** recebe na UDP/53, decide, responde ou repassa, e recebe as respostas do upstream. Laço com `select()` em dois sockets: clientes e upstream. Nenhuma chamada bloqueante.
- **Núcleo 0:** Wi‑Fi/lwIP (padrão do IDF), `esp_http_server`, tarefa `stats` (agrega eventos e persiste), tarefa `oled` (atualiza a cada ~1 s) e servidor DNS TCP/53.
- Comunicação `dns → stats` por fila sem bloqueio (`xQueueSend` com timeout 0). Se a fila encher, descarta o evento e conta o descarte. O DNS nunca espera.

### 7.2 Caminho de uma consulta (UDP)

1. Valida o cabeçalho (QR=0, OPCODE=0, QDCOUNT=1, aceita ARCOUNT ≤ 1 com OPT/EDNS) e normaliza o nome (minúsculas, sem ponto final).
2. **Pausa ativa?** Se sim, vai direto ao passo 6.
3. **Whitelist** (domínio exato ou sufixo, ver 7.4): se casar, passo 6.
4. **Rewrites:** se casar, responde A com o IP configurado (AAAA → NODATA).
5. **Blocklist manual**, depois **bloom**, testando o domínio e seus pais (`a.b.ads.com`, `b.ads.com`, `ads.com`), sem o TLD sozinho. Se casar, responde bloqueado (objetivo 2).
6. **Cache** por (nome, tipo, classe): se tiver resposta válida, copia o pacote, troca o ID, ajusta os TTLs pelo tempo decorrido e responde.
7. **Repassa:** reserva uma entrada na tabela de pendentes (≥ 32), troca o ID por um ID novo aleatório, envia ao upstream ativo e guarda cliente, porta, ID original, nome/tipo e o horário.
8. Quando a resposta do upstream chega: confere ID e nome da pergunta (contra envenenamento), restaura o ID, devolve ao cliente e guarda no cache se RCODE for NOERROR ou NXDOMAIN e TC=0.
9. **Timeout** (~1,5 s): tenta o segundo upstream uma vez; se falhar de novo, responde SERVFAIL e marca o upstream como suspeito.
10. Respostas com TC=1 são repassadas como vieram; o cliente refaz por TCP (7.3).

Tamanho de pacote: buffer de 1232 bytes para UDP (tamanho EDNS recomendado), repassando a OPT do cliente.

### 7.3 DNS por TCP/53

Servidor TCP simples no núcleo 0: no máximo 4 conexões, uma consulta por vez em cada. Aplica as mesmas regras de bloqueio e repassa ao upstream por TCP. Necessário para respostas grandes.

### 7.4 Regras de bloqueio

- **Bloom:** contém domínios das listas. A busca por pais faz `ads.exemplo.com` bloquear `x.ads.exemplo.com`, como o Pi‑hole faz com listas de domínio.
- **Blocklist/whitelist manuais:** guardadas em LittleFS como texto; carregadas em RAM numa tabela hash de strings. Limite de 2.000 entradas cada. Um item `*.dominio.com` casa o domínio e todos os subdomínios; sem `*`, só o nome exato.
- **Padrões fixos** do v1 (`ads.`, `analytics.`…) **não entram**: geram falso positivo. Se o usuário quiser, a blocklist manual com `*.` cobre isso.

### 7.5 Filtro bloom

- Partição `bloom` (tipo data, subtipo próprio) de 2 MB = 16.777.216 bits. Com ~1 milhão de domínios e k = 11, o falso positivo fica em ~0,03%.
- Cabeçalho de 64 bytes: magic `EHB2`, versão, `m` (bits), `k`, número de domínios, semente, CRC32 dos dados e data de geração. Os dados vêm logo depois.
- Hash: **xxHash64** do domínio normalizado com dupla hashing (`h1 + i·h2`, com h1/h2 derivados de duas sementes) para os k índices. O script Python e o firmware usam a mesma implementação, conferida por vetores de teste.
- Leitura: `esp_partition_mmap` da partição inteira (2 MB cabe no espaço de dados mapeável do ESP32 junto com o rodata do app; conferir no boot). **Plano B,** se o mmap de 2 MB falhar: mapear janelas de 64 KB sob demanda com cache LRU de 8 janelas, ou `esp_partition_read` de 1 byte (~10–20 µs).
- Atualização: upload pelo painel em pedaços (apaga e grava a partição em fluxo, valida o CRC no fim e só então troca o cabeçalho para "válido"), ou gravação pela USB com `esptool write_flash`.
- Script `tools/build_bloom.py`: baixa as listas (configuráveis; padrão: as mesmas fontes do v1), normaliza, remove duplicatas, calcula k ótimo e gera `bloom.bin`. Mostra domínios, tamanho e falso positivo estimado.

### 7.6 Cache

- LRU com tabela hash, limite de ~96 KB de RAM (configurável). Guarda o pacote de resposta inteiro, o instante de entrada e o menor TTL.
- TTL mínimo de 30 s e máximo de 1 h. NXDOMAIN usa o TTL do SOA, limitado a 5 min.
- Bloqueios não ocupam o cache (a checagem já é instantânea).

### 7.7 Upstreams

- Até 3 servidores, configuráveis. Padrão: `94.140.14.14` (AdGuard), `1.1.1.1`, `9.9.9.9`.
- Usa o primeiro saudável. Troca após 3 timeouts seguidos e volta a testar o principal a cada 60 s.

### 7.8 Rede e provisionamento

- **Primeiro uso** (sem Wi‑Fi salvo, ou falha por 2 min no boot): modo AP `ESP-Hole-Setup` com senha padrão `<senha em src/secrets.h>` (trocável). O DNS responde tudo com 192.168.4.1 (portal cativo), e a página de configuração em português pede: rede (com varredura), senha, IP fixo opcional (IP/máscara/gateway) e senha do admin. Salva no NVS e reinicia.
- **IP:** DHCP ou estático, configurável no portal e no painel. A instalação atual migra para estático `192.168.0.200/24`, gateway `192.168.0.1`.
- **mDNS:** `esphole.local`.
- **Hora:** SNTP (`pool.ntp.org`, fuso America/Sao_Paulo), para o gráfico de 24 h e os horários do registro.
- Wi‑Fi sem economia de energia (`WIFI_PS_NONE`), para menor latência. Reconexão automática com backoff.
- **Botão BOOT (GPIO0)** segurado por 10 s em funcionamento: apaga o Wi‑Fi e volta ao modo de configuração.

### 7.9 Painel web

- `esp_http_server` com arquivos embutidos no firmware e comprimidos com gzip (HTML/CSS/JS sem bibliotecas externas; gráfico em `<canvas>`, como no painel atual em português).
- **Ao vivo** por WebSocket (`/ws`): contadores a cada segundo e as consultas conforme acontecem.
- **API JSON:** `/api/stats`, `/api/queries` (últimas 200), `/api/top`, `/api/clients`, `/api/lists/{block,white,rewrite}`, `/api/settings`, `/api/pause`, `/api/ota`, `/api/bloom`.
- **Telas:**
  - **Início:** consultas, bloqueadas, %, cache hit, tempo médio, gráfico de 24 h, mais consultados, mais bloqueados e clientes;
  - **Registro ao vivo:** filtros por status e cliente, botão bloquear/liberar por linha;
  - **Listas:** bloquear, liberar e redirecionar;
  - **Configurações:** Wi‑Fi, IP, upstreams, senhas, tamanho do cache;
  - **Sistema:** heap, uptime, versão, firmware OTA, upload do bloom, reiniciar.
- **Segurança:** leitura aberta na rede local. Ações que mudam algo (listas, configurações, OTA, pausar) exigem a senha do admin (cookie de sessão HMAC, expira em 24 h).
- **Pausar bloqueio:** 5 min, 30 min ou até reativar.

### 7.10 Display OLED

Driver SSD1306 próprio e mínimo sobre o driver I2C do IDF (sem bibliotecas Arduino). As telas alternam a cada 5 s:

1. "ESP Hole", IP, status (ativo / pausado / sem Wi‑Fi / sem upstream);
2. consultas e bloqueadas de hoje, % e consultas por segundo;
3. último domínio bloqueado (rolando se for longo) e o cliente;
4. mini gráfico das últimas 2 h.

No modo de configuração, mostra o nome da rede do portal, a senha e `192.168.4.1`. Se o display não for detectado no boot, a tarefa não é criada.

**Descanso da tela:** o OLED apaga depois de 10 min sem uso, para não marcar a tela. Um clique no BOOT acende. Eventos importantes (Wi‑Fi caiu, sem upstream, modo de configuração) acendem o display sozinhos por 30 s.

### 7.10.1 Botões e LED

A placa tem só o LED vermelho de energia, **sem LED controlável**: nada de LED no firmware. Opcional e futuro: LED externo num pino livre, desligado por padrão na configuração.

**BOOT (GPIO0)**, lido com debounce (~30 ms) numa tarefa leve do núcleo 0, sem atrapalhar o DNS:

| Ação | Resultado |
|---|---|
| Clique | próxima tela do OLED (se o display estiver apagado, só acende) |
| Clique duplo (< 400 ms) | pausa o bloqueio por 5 min, ou reativa se já estiver pausado; o OLED confirma |
| Segurar 3 s | tela de sistema: IP, uptime, heap, versão, upstream ativo |
| Segurar 10 s | contagem regressiva no OLED; ao final, apaga o Wi‑Fi e entra no modo de configuração |

**EN (reset de hardware, o firmware não lê):** **3 resets em menos de 5 s** entram no modo de configuração. Implementação: contador em memória RTC (`RTC_NOINIT_ATTR`), zerado depois de 5 s de funcionamento normal. É útil se o BOOT estiver de difícil acesso.

O GPIO0 é pino de boot (strapping): se ele estiver segurado no momento do reset, o chip entra em modo de gravação. Isso é normal e não interfere, porque a leitura do botão só começa depois do boot.

### 7.11 Estatísticas e persistência

- RAM: contadores totais, 24 buckets por hora (consultas, bloqueadas, cache, tempo médio), top 100 domínios consultados e bloqueados (Space‑Saving), top clientes e anel com as últimas 200 consultas.
- NVS: contadores, buckets por hora e tops resumidos (top 20), gravados a cada 15 min e no reinício controlado. Fica em ~100 gravações por dia, aceitável para a vida da flash com o wear leveling do NVS.
- Configuração no NVS. Listas manuais em LittleFS.

### 7.12 Mapa de partições (4 MB)

| Nome | Tipo | Tamanho | Observação |
|---|---|---|---|
| nvs | data/nvs | 24 KB | config e estatísticas |
| otadata | data/ota | 8 KB | |
| phy_init | data/phy | 4 KB | |
| ota_0 | app | 960 KB | |
| ota_1 | app | 960 KB | OTA pelo painel |
| bloom | data/0x40 | 2 MB | filtro, mmap |
| littlefs | data/littlefs | ~76 KB (o que sobrar) | listas manuais |

Se o firmware passar de 960 KB, o construtor pode reduzir o bloom para 1,75 MB (falso positivo ~0,05% com 1 M de domínios).

## 8. Ferramentas e estrutura

- PlatformIO (já instalado em `~/.local/bin/pio`), `framework = espidf`, ESP‑IDF 5.x, C++17 sem exceções e sem RTTI. Componentes: `dns_engine`, `bloom`, `cache`, `lists`, `stats`, `netcfg`, `webui`, `oled`.
- Pasta nova: `~/esp32/esphole` *(minha escolha: o v1 em `adbloker` fica intacto como referência e reserva)*.
- **Testes no PC** (`pio test -e native`): parser/construtor de DNS, bloom (incluindo os vetores de teste cruzados com o Python), cache LRU/TTL, casamento de listas e sufixos, tabela de pendentes/timeout.
- **Testes na placa:** benchmark de checagem do bloom, carga com `dnsperf` ou um script Python (≥ 200 consultas/s), teste de 24 h de estabilidade do heap, OTA de ida e volta.

## 9. Migração

1. Gerar o `bloom.bin` com o script novo.
2. Gravar o firmware, as partições e o bloom pela USB.
3. Configurar pelo portal: <rede reserva> e IP fixo 192.168.0.200.

O DNS do roteador já aponta para 192.168.0.200, então nada muda no roteador. Para voltar atrás, regravar o v1 a partir de `adbloker`.

## 10. Decididos pelo usuário

- Versão nova do zero, "uma coisa foda", para este ESP32.
- Por enquanto, só planejamento.
- Uso na rede reserva; a principal fica com Pi‑hole.
- **Enxuto e otimizado ("mini‑max"), usando o OLED já ligado.**
- Usar os recursos físicos da placa: botões BOOT e EN (7.10.1). A placa só tem LED de energia; sem LED no firmware.

## 11. Minhas escolhas (o usuário pode corrigir)

- ESP‑IDF puro (B), que o usuário delegou.
- Upstreams padrão AdGuard, Cloudflare e Quad9.
- Bloqueio por sufixo nas listas.
- Retirada dos padrões fixos do v1.
- OLED com 4 telas.
- Senha de admin para ações.
- Pasta nova `esphole`.
- Sem DoH/DoT nesta versão.

- Senha do admin: se não for definida no portal, é a mesma do portal (`<senha em src/secrets.h>`).
- "Hoje" no OLED e no painel = últimas 24 h (janela móvel dos 24 buckets), sem depender de virar o dia.
- O bloom do v1 não é reaproveitado (hash diferente); o script novo gera o arquivo do zero.

## 12. Fica com o construtor

- Estrutura interna dos módulos e nomes de funções.
- Limites exatos de buffers e filas, dentro das metas.
- O visual do painel, seguindo o estilo escuro do painel atual em português.
- As fontes de lista padrão do script.
- Fallback do mmap, se necessário (7.5).
