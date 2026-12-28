# ESP Hole v2

**Bloqueador de anúncios e rastreadores por DNS para ESP32: um "Pi-hole de bolso" que custa uns trocados e consome menos de 1 W.**

Escrito do zero em ESP-IDF, cabe num ESP32-WROOM-32 comum (4 MB de flash, sem PSRAM). Bloqueia cerca de **520 mil domínios**, atende várias consultas ao mesmo tempo e tem painel web em português, display OLED e atalhos no botão da placa.

> *English summary:* DNS-based ad/tracker blocker for a plain ESP32-WROOM-32 (4 MB, no PSRAM), written from scratch on ESP-IDF. ~520k blocked domains in a 2 MB memory-mapped Bloom filter, concurrent async forwarding, RAM cache, web dashboard and captive setup portal, OTA updates, optional SSD1306 OLED and BOOT-button shortcuts. UI and docs are in Brazilian Portuguese.

<p align="center">
  <img src="docs/img/produto.webp" alt="ESP Hole montado numa caixa branca impressa em 3D, com o OLED mostrando ESP Hole, o IP 192.168.0.200 e o status Ativo, e os botões BOOT e RST" width="720">
</p>

<p align="center">
  <img src="docs/img/placa.jpg" alt="ESP32 DevKit ligado a um OLED mostrando ESP Hole, o IP e o status Ativo" width="720">
</p>

<p align="center">
  <img src="docs/img/painel.png" alt="Painel web: consultas e bloqueios das últimas 24 horas, gráfico por hora e mais bloqueados" width="720">
</p>

---

## Sumário

- [Por que](#por-que)
- [Recursos](#recursos)
- [Números medidos](#números-medidos)
- [Hardware](#hardware)
- [Instalação](#instalação)
- [Primeira configuração](#primeira-configuração)
- [Usando no dia a dia](#usando-no-dia-a-dia)
- [Lista de bloqueio](#lista-de-bloqueio)
- [API HTTP](#api-http)
- [Como funciona por dentro](#como-funciona-por-dentro)
- [Estrutura do projeto](#estrutura-do-projeto)
- [Desenvolvimento e testes](#desenvolvimento-e-testes)
- [Segurança](#segurança)
- [Problemas comuns](#problemas-comuns)
- [Limitações](#limitações)
- [Créditos](#créditos)
- [Licença](#licença)

---

## Por que

Um Pi-hole precisa de um Raspberry Pi, cartão SD e manutenção. Um ESP32 custa bem menos, liga direto numa porta USB e só faz uma coisa. O desafio é caber nele: 520 KB de RAM e 4 MB de flash para o firmware, a lista e as configurações.

A primeira versão deste projeto atendia uma consulta por vez e travava esperando a internet. Os aparelhos percebiam a demora e trocavam para o DNS secundário, e os anúncios voltavam. O v2 foi reescrito para nunca ser o gargalo da rede, e se algo der errado ele responde rápido com erro em vez de deixar o aparelho esperando.

## Recursos

**DNS**
- Bloqueio por nome e por **domínio pai**: bloquear `ads.exemplo.com` também pega `x.ads.exemplo.com`.
- Resposta bloqueada é `0.0.0.0` para A e `::` para AAAA; outros tipos recebem resposta vazia. Navegadores desistem na hora, sem esperar timeout.
- Encaminhamento **assíncrono**: até 32 consultas em andamento ao mesmo tempo, num núcleo dedicado.
- **Cache** das respostas na RAM, respeitando o TTL (entre 30 s e 1 h).
- Dois DNS externos (upstreams) com **troca automática** depois de 3 falhas seguidas e volta ao principal a cada 60 s.
- Se a internet cair, o aparelho recebe **SERVFAIL em menos de 1 s**.
- Suporte a EDNS(0): a consulta segue intacta para o upstream.

**Listas**
- Lista principal com cerca de 520 mil domínios, gerada a partir de listas públicas (AdGuard, HaGeZi, EasyList e outras).
- Listas próprias: bloquear, liberar e redirecionar nomes (ex.: `nas.casa → 192.168.0.10`), com curinga `*.dominio`.

**Painel e operação**
- Painel web em português:
  - consultas e bloqueios das últimas 24 h, gráfico por hora;
  - mais consultados e mais bloqueados, com botões *Bloquear* e *Liberar*;
  - consultas recentes;
  - **aparelhos da rede**: consultas e bloqueios de hoje por aparelho, com nome que você escolhe;
  - pausa do bloqueio por 5 min, 30 min ou 1 h.
- **Portal cativo** para configurar o Wi‑Fi pelo celular, com busca de redes e IP fixo opcional.
- **Atualização de firmware pelo navegador**, com volta automática para a versão anterior se a nova não funcionar.
- Troca da lista de bloqueio pelo navegador, sem regravar o firmware.
- Estatísticas salvas a cada 15 min e restauradas no boot.

**Hardware**
- OLED SSD1306 opcional, com 3 telas que alternam e descanso de tela.
- Botão BOOT: clique, clique duplo, segurar 3 s ou 10 s (veja [Botões](#botões)).

## Números medidos

Medidos num ESP32-D0WD-V3 a 240 MHz, com o firmware `2.1.0` e a lista completa.

| Métrica | Valor |
|---|---|
| Checagem na lista (520 mil domínios) | **13,7 µs** por consulta |
| Resposta vinda do cache, medida pelo Wi‑Fi | 5–6 ms (p50) |
| Vazão sustentada (benchmark UDP) | **300 consultas/s, 0 perdas**, p95 12 ms, p99 28 ms |
| Sobrevivência a rajada acima da fila | `SERVFAIL` imediato, 0 timeout |
| Tamanho do firmware | 758 KB (de 960 KB disponíveis) |
| RAM livre depois do boot | ~100 KB (`heap_min` ~66 KB sob carga) |
| Taxa de falso positivo da lista | < 0,001 % (estimada) |
| Tempo até SERVFAIL com a internet fora | ~950 ms (2 tentativas de 450 ms) |

> O uso doméstico fica bem abaixo de 300 consultas/s. Se for usar numa rede grande, acompanhe `drops` e `pending_peak` no `/api/stats`.

## Hardware

| Peça | Observação |
|---|---|
| ESP32 DevKit com **ESP32-WROOM-32, 4 MB** | Qualquer placa "ESP32 DevKit V1" serve |
| Cabo USB de dados | O conversor costuma ser CP2102 ou CH340 |
| Display **OLED SSD1306 0,96" 128×64 I²C** (opcional) | 4 pinos (GND, VCC, SCL, SDA), endereço 0x3C; veja a ligação abaixo |
| Caixa impressa em 3D (opcional) | STL e STEP em [`hardware/caixa/`](hardware/caixa/), com acesso aos botões BOOT e RST |

### Ligação do display

São só 4 fios, sem resistor nem outro componente:

| Pino do OLED | Pino do ESP32 | Na serigrafia da placa | Cor na foto |
|---|---|---|---|
| **GND** | GND | `GND` | preto |
| **VCC** | 3,3 V | `3V3` | vermelho |
| **SCL** | GPIO22 | `G22` ou `D22` | verde |
| **SDA** | GPIO21 | `G21` ou `D21` | azul |

```text
   OLED SSD1306                 ESP32 DevKit
  ┌────────────┐
  │ GND ●──────┼──── preto ────► GND
  │ VCC ●──────┼──── vermelho ─► 3V3
  │ SCL ●──────┼──── verde ────► G22  (GPIO22)
  │ SDA ●──────┼──── azul ─────► G21  (GPIO21)
  └────────────┘
```

- **Use 3V3, não 5V/VIN.** A maioria dos módulos aceita 5 V, mas em 3,3 V os sinais ficam no mesmo nível do ESP32.
- **A ordem dos pinos muda entre fabricantes:** alguns módulos vêm como `VCC GND SCL SDA`. Ligue pelo nome escrito no módulo, não pela posição.
- No DevKit de 30 e de 38 pinos, G21 e G22 ficam do mesmo lado (o lado do `TX`/`RX`), perto do canto da placa. GND tem dos dois lados.
- Fios de até uns 20 cm funcionam bem: o barramento roda a 100 kHz justamente para tolerar fios de jumper.
- Se o display não acender, o log serial mostra `oled: ausente`. Confira SDA e SCL (trocados é o erro mais comum) e o endereço: módulos com o jumper em 0x3D não são reconhecidos.
- Se a tela piscar, ficar com lixo ou apagar de vez em quando, é mau contato ou sinal fraco no I²C: use fios curtos e bem encaixados e, se possível, resistores de 4,7 kΩ de SDA e de SCL para o 3V3. O log mostra `display sem resposta no I2C` e, quando volta, `display recuperado`; o ESP tenta recuperar sozinho.
- Sem display, o ESP Hole funciona igual; você só perde as telas.

Os botões já vêm na placa: **BOOT** fica no GPIO0, e **EN** é o reset. O firmware não usa o LED, porque a maioria das placas só tem o LED de energia.

## Instalação

### 1. Pré-requisitos

- [PlatformIO](https://platformio.org/install/cli) (`pio`); o PlatformIO baixa sozinho o ESP-IDF e o compilador.
- Python 3, só com a biblioteca padrão, para gerar a lista.
- No Linux, seu usuário precisa estar no grupo `dialout` para acessar a porta serial.

### 2. Baixar

```bash
git clone https://github.com/viniciuswerneck/esphole.git
cd esphole
```

A senha padrão da rede de configuração (e do painel, até você definir outra) é **`esphole123`**. Para usar uma senha sua já de fábrica, que não vai para o git:

```bash
cp src/secrets.example.h src/secrets.h   # edite e troque esphole123 (mínimo 8 caracteres)
```

Ou deixe a padrão e defina uma **senha do painel** no portal, na primeira configuração. Recomendado: qualquer pessoa que leu este README conhece a senha padrão.

### 3. Gravar o firmware

```bash
pio run -e esp32 -t upload
```

A porta padrão é `/dev/ttyUSB0`; para mudar, edite `upload_port` em `platformio.ini`. Na primeira compilação o PlatformIO baixa o ESP-IDF, o que leva alguns minutos.

### 4. Gerar e gravar a lista de bloqueio

```bash
python3 tools/build_bloom.py --out bloom.bin
pio pkg exec -p tool-esptoolpy -- esptool.py --chip esp32 --port /dev/ttyUSB0 write_flash 0x200000 bloom.bin
```

O gerador baixa as listas, remove duplicatas e mostra quantos domínios entraram. Também dá para enviar o `bloom.bin` depois pelo painel, em **Sistema → Trocar lista de bloqueio**.

Sem lista, o ESP Hole funciona só como repassador com cache, e o painel e o OLED mostram "Lista ausente".

## Primeira configuração

1. Ligue o ESP. Sem Wi‑Fi salvo, ele cria a rede **`ESP-Hole-Setup`**, senha **`esphole123`** (ou a do seu `secrets.h`); o OLED mostra o nome e a senha.
2. Conecte o celular nessa rede. O portal abre sozinho; se não abrir, acesse **http://192.168.4.1**.
3. Escolha a sua rede, digite a senha, **defina uma senha do painel** e **marque "IP fixo"**, por exemplo IP `192.168.0.200`, máscara `255.255.255.0` e gateway `192.168.0.1` (o IP do seu roteador).
4. Salve. O ESP reinicia e entra na rede; o OLED mostra o IP.
5. No **roteador**, nas configurações de DHCP/LAN, coloque o IP do ESP como **DNS primário**.

> **Dica:** como DNS secundário, use um que também bloqueie anúncios, como o AdGuard DNS (`94.140.14.14`). Assim a rede continua funcionando se o ESP for desligado. Com um secundário comum, como o do provedor ou o 8.8.8.8, alguns aparelhos usam o secundário de vez em quando e mostram anúncios.

Os aparelhos passam a usar o ESP Hole quando renovarem o DHCP: reconecte o Wi‑Fi ou espere algumas horas.

## Usando no dia a dia

### Painel

Abra `http://IP-do-ESP/` no navegador. Ver as informações não pede senha. Mudar qualquer coisa pede:

- **Usuário:** `admin`
- **Senha:** a do painel, se você definiu uma; senão, a da rede de configuração (`esphole123` ou a do seu `secrets.h`).

### Botões

| Ação | O que faz |
|---|---|
| Clique no **BOOT** | Próxima tela do OLED; se o display estiver apagado, só acende |
| Clique duplo no **BOOT** | Pausa o bloqueio por 5 min, ou reativa se já estiver pausado |
| Segurar **BOOT** por 3 s | Tela de sistema: IP, tempo ligado, memória, versão e upstream |
| Segurar **BOOT** por 10 s | Contagem regressiva, depois apaga o Wi‑Fi e volta ao modo de configuração (soltar antes cancela) |
| Apertar **EN** 3 vezes em menos de 5 s | Abre o portal de configuração por 10 min, sem apagar o Wi‑Fi salvo e sem parar o DNS |

### OLED

As telas são feitas para o display de duas cores (faixa amarela em cima, azul embaixo): o título fica na faixa amarela e o conteúdo na azul. Funcionam também no display todo branco ou todo azul. Alternam a cada 5 s:
1. Status com ícone (escudo = ativo, pausa, alerta, ampulheta), o estado em letra grande, IP ou detalhe (tempo de pausa, motivo), sinal do Wi‑Fi e bloqueios das últimas 24 h com porcentagem.
2. Gráfico de barras das últimas 24 h, uma barra por hora (contorno = consultas, cheia = bloqueadas), com consultas por segundo.
3. Último domínio bloqueado, quebrado nos pontos e rolando se for longo.

<p align="center">
  <img src="docs/img/telas.png" alt="Prévia das telas do OLED: status, gráfico de 24 horas, último bloqueado e sistema" width="560">
</p>

Para ver as telas sem a placa (o desenho fica em `lib/core/screens.cpp` e compila no PC):

```bash
mkdir -p /tmp/telas
ESPHOLE_SCREEN_DUMP=/tmp/telas pio test -e native -f test_screens
python3 tools/oled_preview.py /tmp/telas telas.png
```

Depois de 10 min sem uso, o display entra em **modo descanso** em vez de apagar: brilho mínimo, uma linha com o status e os bloqueios das últimas 24 h e um ponto piscando a cada segundo (se o ponto parar, o ESP travou). A linha muda de lugar a cada minuto para não marcar a tela. Um clique no BOOT volta ao normal, e o display acorda sozinho por 30 s se o Wi‑Fi ou a internet caírem.

### Listas próprias

No painel, em **Minhas listas**, escreva uma regra por linha:

```text
B rastreador.exemplo.com      bloqueia só esse nome
B *.anuncios.exemplo.com      bloqueia o domínio e todos os subdomínios
W *.site-que-quebrou.com      libera (vale mais que qualquer bloqueio)
R nas.casa,192.168.0.10       responde esse IP (DNS local)
```

Também dá para usar os botões **Bloquear** e **Liberar** nas tabelas do painel. Limites: 2000 regras de bloqueio, 2000 de liberação e 200 redirecionamentos.

## Lista de bloqueio

`tools/build_bloom.py` gera o arquivo `bloom.bin`, um filtro bloom de 1984 KB com cabeçalho e CRC32.

```bash
python3 tools/build_bloom.py --out bloom.bin                      # fontes padrão
python3 tools/build_bloom.py --sources minhas-urls.txt --out bloom.bin
python3 tools/build_bloom.py --extra meus-dominios.txt --out bloom.bin
python3 tools/build_bloom.py --domains ads.exemplo.com --out teste.bin   # teste rápido
```

- O gerador aceita listas no formato hosts (`0.0.0.0 dominio`), domínios simples e regras de domínio do AdBlock (`||dominio^`).
- Ignora regras cosméticas (`site.com##.anuncio`) e regras com escopo (`$domain=`, `~`, `badfilter`…), que bloqueariam sites legítimos inteiros.
- Se uma fonte estiver fora do ar, as outras continuam.
- As listas são baixadas por você e não vêm neste repositório. Elas têm licenças próprias; veja o site de cada uma.

Fontes padrão: EasyList; Peter Lowe; Perflyst Android tracking; RPiList Win10 telemetry; e os filtros 1, 2, 4, 7, 11, 18, 30, 48 e 55 do [AdGuard HostlistsRegistry](https://github.com/AdguardTeam/HostlistsRegistry), que incluem AdGuard DNS, HaGeZi Pro e Phishing Army.

## API HTTP

Toda escrita exige **HTTP Basic** (`admin:senha`) **e** o cabeçalho `X-ESPHole: 1`. O cabeçalho é uma proteção contra outros sites que tentem mudar o seu ESP pelo seu navegador.

| Método e rota | Senha | Descrição |
|---|---|---|
| `GET /api/stats` | não | Status, contadores, 24 h por hora, tops e configurações (sem senhas) |
| `GET /api/recent` | não | Últimas 50 consultas |
| `GET /api/devices` | não | Até 32 aparelhos: MAC, IP, nome, consultas e bloqueios de hoje, visto por último |
| `POST /api/devices/name?mac=…&name=…` | sim | Dá nome a um aparelho (MAC em 12 dígitos hexa; nome vazio apaga; até 24 caracteres) |
| `GET /api/lists` | não | Listas próprias, em texto |
| `PUT /api/lists` | sim | Substitui as listas próprias (texto, máximo 64 KB) |
| `POST /api/pause?min=N` | sim | Pausa por N minutos (`0` reativa) |
| `POST /api/settings` | sim | Rede, upstreams, cache e senha (form-urlencoded); reinicia |
| `POST /api/ota` | sim | Envia `firmware.bin`; reinicia na nova versão |
| `POST /api/bloom` | sim | Envia `bloom.bin` |
| `POST /api/reboot` | sim | Reinicia |
| `GET /api/scan`, `POST /api/setup` | não | Só no modo de configuração e só para quem está na rede `ESP-Hole-Setup` |

Exemplos:

```bash
ESP=192.168.0.200
curl -s http://$ESP/api/stats | python3 -m json.tool
curl -u admin -H 'X-ESPHole: 1' -X POST "http://$ESP/api/pause?min=30"
curl -u admin -H 'X-ESPHole: 1' --data-binary @.pio/build/esp32/firmware.bin http://$ESP/api/ota
curl -u admin -H 'X-ESPHole: 1' --data-binary @bloom.bin http://$ESP/api/bloom
```

(Com `-u admin`, o curl pede a senha no terminal, e ela não fica no histórico.)

## Como funciona por dentro

```text
                 núcleo 1 (só DNS)                                  núcleo 0
cliente ──UDP:53──► validar ─► liberados? ─► redirecionar? ─► bloqueado?   painel web
                                                    │  (listas próprias +   estatísticas
                                                    │   bloom com pais)     OLED, botão
                                    bloqueado ◄─────┤                       Wi‑Fi, NTP
                                     0.0.0.0 / ::   ▼
                                                  cache? ──► resposta
                                                    │
                                                    ▼
                                tabela de 32 pendentes ─► upstream 1 / 2
                                (ID aleatório, 450 ms, 2 tentativas, troca após 3 falhas)
```

- **Filtro bloom mapeado na flash.** A partição de 1984 KB é mapeada na memória (`esp_partition_mmap`), sem copiar para a RAM. Cada nome usa dois xxHash64 com *double hashing*, e o gerador em Python calcula exatamente os mesmos índices (há vetores de teste que garantem isso).
- **Um laço só com `select()`** em dois sockets UDP, um para os clientes e outro para os upstreams. Nada bloqueia esperando a internet.
- **Respostas do upstream** só são aceitas se vierem do IP de um upstream, da porta 53, com um ID pendente e a mesma pergunta.
- **Estatísticas** vão por fila para o núcleo 0, sem travar o DNS. Os tops usam o algoritmo *Space-Saving*, com 20 contadores.
- **Gravações na flash** só acontecem por ação do usuário ou a cada 15 min (estatísticas), nunca por consulta.

### Partições (4 MB)

| Partição | Endereço | Tamanho | Uso |
|---|---|---|---|
| nvs | 0x9000 | 24 KB | Wi‑Fi, configurações, estatísticas |
| otadata | 0xF000 | 8 KB | Qual firmware está ativo |
| ota_0 / ota_1 | 0x20000 / 0x110000 | 960 KB cada | Firmware atual e atualização |
| bloom | 0x200000 | 1984 KB | Lista de bloqueio |
| lists | 0x3F0000 | 64 KB | Listas próprias (texto) |

## Estrutura do projeto

```text
lib/core/        lógica pura em C++17, sem dependência do ESP-IDF (testada no PC)
  dns_msg        validação e montagem de mensagens DNS
  bloom, xxhash64  filtro bloom compatível com o gerador Python
  lists          listas próprias, curingas, busca por domínio pai
  cache          cache LRU com TTL
  pending        consultas em andamento e troca de upstream
  stats          contadores, 24 h, tops, persistência
src/             integração com o ESP-IDF
  dns_server     tarefa DNS no núcleo 1
  web            servidor HTTP, API, OTA, portal
  net            Wi‑Fi, portal (AP), IP fixo, NTP
  oled, buttons  display SSD1306 e botão BOOT
  storage, config  partições e NVS
web/index.html   painel e portal (um arquivo, embutido comprimido no firmware)
test/            testes Unity (rodam no PC)
tools/           gerador da lista, teste de carga, vetores de hash
docs/            projeto e plano de implementação
```

## Desenvolvimento e testes

```bash
pio test -e native        # 61 testes da lógica, no PC, em segundos
pio run -e esp32          # compila o firmware
pio device monitor        # log serial a 115200
```

Teste de carga, a partir de um PC na mesma rede:

```bash
python3 tools/dnsbench.py --server 192.168.0.200 --qps 50 --seconds 30
```

Se mudar o hash ou o formato do bloom, gere de novo os vetores com `python3 tools/vectors.py` e rode os testes.

Contribuições são bem-vindas. Abra uma issue descrevendo o problema ou a ideia antes de um PR grande.

## Segurança

- Escritas pedem senha e o cabeçalho `X-ESPHole`, e o servidor recusa requisições cujo `Host` não seja um IP ou `esphole` (proteção contra *DNS rebinding*).
- Nomes de domínio vindos da rede são escapados antes de chegar ao painel, então uma consulta forjada não injeta código na página.
- O portal de configuração só aceita mudanças de quem está conectado na rede `ESP-Hole-Setup`, e fecha sozinho em 10 min quando já existe Wi‑Fi salvo.
- **Não há HTTPS:** a senha do painel trafega em Base64 dentro da sua rede local. Não exponha o ESP Hole na internet.
- As estatísticas e as consultas recentes podem ser lidas sem senha por qualquer aparelho da rede.

## Problemas comuns

**Os anúncios continuam aparecendo**
- Confira no aparelho qual DNS ele está usando. Ele só usa o ESP depois de renovar o DHCP.
- Navegadores com "DNS seguro" (DoH) ligado ignoram o DNS da rede. Desative em *Configurações → Privacidade → DNS seguro*.
- Anúncios servidos pelo mesmo domínio do conteúdo, como os do YouTube, não dão para bloquear por DNS.

**Um site quebrou**
- Abra **Consultas recentes** no painel, ache o domínio bloqueado e use **Liberar**.

**Não consigo abrir o painel**
- O IP aparece no OLED (segure o BOOT por 3 s). Sem OLED, veja a lista de aparelhos no roteador.

**Esqueci a senha ou mudei de Wi‑Fi**
- Segure o BOOT por 10 s, ou aperte EN 3 vezes rápido, para abrir o portal de configuração.

**Placa reiniciando sem parar depois de gravar**
- Grave a flash do zero: `pio pkg exec -p tool-esptoolpy -- esptool.py --port /dev/ttyUSB0 erase_flash`, depois repita a [instalação](#instalação).

## Limitações

Algumas são de propósito, para caber num ESP32 sem PSRAM:

- Só DNS por **UDP**: não há DNS por TCP, DoH ou DoT.
- Atende por **IPv4 e IPv6** (UDP/53; o upstream continua IPv4). Para fechar o bypass por IPv6, anuncie no roteador o IPv6 do ESP como DNS: ative **RDNSS** nos Router Advertisements e/ou **DHCPv6** apontando para o endereço link-local/global do ESP (ele aparece no JSON de `/api/stats`, campo `ip6` (o painel exibe o IPv4)). Se preferir, desligue o anúncio de DNS IPv6 e use só o IPv4.
- Respostas maiores que 1232 bytes voltam truncadas (TC), e o aparelho repete por outro caminho.
- Não tem servidor DHCP: quem distribui o DNS é o roteador.
- A tabela de aparelhos reconhece cada um pelo **MAC** (os IPs mudam). Só conta consultas por IPv4; celulares que trocam de MAC de tempos em tempos aparecem como aparelho novo. Guarda até 32 aparelhos: com mais, some o visto há mais tempo.
- Uma lista só, com cerca de 520 mil domínios (limite da partição de 1984 KB).

## Créditos

Inspirado no [ESP_hole](https://github.com/twedds95/ESP_hole), de twedds95, que serviu de primeira versão deste projeto. O v2 é uma reescrita completa.

Listas de bloqueio: [AdGuard](https://github.com/AdguardTeam/HostlistsRegistry), [HaGeZi](https://github.com/hagezi/dns-blocklists), [EasyList](https://easylist.to/), [Peter Lowe](https://pgl.yoyo.org/adservers/), [Perflyst](https://github.com/Perflyst/PiHoleBlocklist), [RPiList](https://github.com/RPiList/specials) e [Phishing Army](https://phishing.army/).

## Licença

Código sob a [licença MIT](LICENSE): pode usar, copiar, modificar e vender, desde que mantenha o aviso de copyright. As listas de bloqueio baixadas pelo `tools/build_bloom.py` têm licenças próprias.

---

<p align="center">Desenvolvido por <a href="https://lab.werneck.dev.br/"><b>WerneckLab</b></a></p>
