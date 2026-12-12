# ESP Hole v2

Bloqueador de anúncios por DNS para ESP32, no estilo Pi-hole, feito do zero em ESP-IDF para caber
e voar num ESP32-WROOM-32 de 4 MB sem PSRAM, com display OLED e botão.

- Atende várias consultas ao mesmo tempo, no núcleo 1, sem travar (até 32 em andamento).
- Lista com cerca de 520 mil domínios num filtro bloom de ~2 MB lido direto da flash (checagem em microssegundos).
- Cache das respostas na RAM (64 KB por padrão).
- Se a internet cair, responde SERVFAIL em menos de 1 s, e o celular ou PC tenta outro DNS sem travar.
- Painel web em português, portal de configuração do Wi‑Fi e atualização de firmware pelo navegador.
- OLED 128×64 com 3 telas e descanso; botão BOOT com atalhos.

## Hardware

| Peça | Ligação |
|---|---|
| ESP32 DevKit (WROOM-32, 4 MB) | USB (CP2102), `/dev/ttyUSB0` |
| OLED SSD1306 128×64 I²C (opcional) | SDA → GPIO21, SCL → GPIO22, endereço 0x3C |
| Botão BOOT (já na placa) | GPIO0 |

## Gravar

Requer [PlatformIO](https://platformio.org/) (`pio`).

```bash
cp src/secrets.example.h src/secrets.h   # e troque a senha padrão da rede de configuração
pio run -e esp32 -t upload
python3 tools/build_bloom.py --out bloom.bin
esptool.py --port /dev/ttyUSB0 write_flash 0x200000 bloom.bin
```

A lista também pode ser enviada depois pelo painel: **Sistema → Trocar lista de bloqueio**.

Testes da lógica, que rodam no PC:

```bash
pio test -e native
```

## Configurar

1. Na primeira vez, o ESP cria a rede **ESP-Hole-Setup** (com a senha do `secrets.h`). Conecte nela e o portal abre sozinho; se não abrir, acesse http://192.168.4.1.
2. Escolha a sua rede Wi‑Fi, a senha e, de preferência, um **IP fixo** (ex.: 192.168.0.200).
3. No roteador, coloque esse IP como **DNS primário** no DHCP. Para não ficar sem internet se o ESP desligar, deixe um DNS secundário de bloqueio, como o AdGuard `94.140.14.14`.

O painel fica em `http://IP-do-ESP/`. Para ver, não precisa de senha. Para mudar qualquer coisa, entre com o usuário `admin` e a senha do painel, que é a da rede de configuração se você não definir outra.

## Botões

| Ação | O que faz |
|---|---|
| Clique no BOOT | troca a tela do OLED (se estiver apagado, só acende) |
| Clique duplo no BOOT | pausa o bloqueio por 5 min, ou reativa |
| Segurar BOOT 3 s | tela de sistema (IP, tempo ligado, memória, versão) |
| Segurar BOOT 10 s | apaga o Wi‑Fi e volta ao modo de configuração (soltar antes cancela) |
| EN 3 vezes em menos de 5 s | também entra no modo de configuração |

O OLED apaga depois de 10 min sem uso e acende sozinho por 30 s se o Wi‑Fi ou a internet caírem.

## Listas próprias

No painel, em **Minhas listas**, use uma regra por linha:

```
B rastreador.com          bloqueia
W *.site-quebrado.com     libera (com subdomínios)
R nas.casa,192.168.0.10   responde esse IP
```

## Como funciona

```
consulta → liberados? → redirecionamentos → bloqueados / bloom (nome e domínios pais)
         → cache → encaminha ao upstream (2 tentativas de 450 ms; troca de upstream após 3 falhas)
```

| Partição | Tamanho | Uso |
|---|---|---|
| ota_0 / ota_1 | 960 KB cada | firmware (atualização pelo painel) |
| bloom | 1984 KB | lista de bloqueio (`tools/build_bloom.py`) |
| lists | 64 KB | listas próprias em texto |
| nvs | 24 KB | Wi‑Fi, configurações e estatísticas (gravadas a cada 15 min) |

## Ferramentas

- `tools/build_bloom.py`: baixa as listas públicas e gera o `bloom.bin`.
- `tools/dnsbench.py --server IP --qps 200 --seconds 30`: teste de carga e latência.
- `tools/vectors.py`: gera os vetores que garantem que o Python e o firmware calculam o mesmo hash.

## Limites (de propósito)

Só UDP (sem DNS por TCP), sem DNS por IPv6 no próprio ESP, sem DHCP próprio e sem DoH/DoT. Respostas maiores que 1232 bytes vão truncadas, e o cliente repete por outro caminho.
