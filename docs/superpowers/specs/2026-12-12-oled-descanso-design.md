# Modo descanso do OLED — design

## Por quê

Depois de 10 min sem uso, o display desliga por completo (`power(false)` em `oled_task`).
Uma tela preta não dá para distinguir de um ESP travado ou sem energia. O objetivo é
que o display **sempre** mostre que o ESP Hole está vivo e funcionando, sem marcar a tela.

## Objetivos

- O display nunca fica totalmente apagado durante o uso normal.
- Dá para saber de longe se está tudo certo: status + número de bloqueios do dia.
- Se o firmware travar, isso fica visível na tela (o indicador para).

## Fora do escopo

- Novas telas no modo normal, LED da placa, horário noturno, configuração pelo painel.

## Anti-objetivos

- Marcar o OLED com imagem parada (o motivo de o descanso existir hoje).
- Brilho incômodo à noite.

## Abordagens consideradas

- **A. Modo descanso com brilho mínimo e conteúdo que se move** — escolhida pelo usuário.
- B. Tela apagada com "batimento" de 1 s a cada ~30 s — pouco tempo à vista.
- C. LED da placa piscando e display apagando como hoje — depende de ver a placa.

## Design

Tudo em `src/oled.cpp`; nenhuma API pública muda.

1. **Entrada no descanso:** os mesmos 10 min sem uso (`SLEEP_MS`) que hoje desligam o
   display passam a levá-lo ao modo descanso. Não há mais desligamento total.
2. **Brilho:** ao entrar no descanso, o contraste cai para o mínimo (comando `0x81`, valor
   baixo); ao sair, volta ao valor atual (`0xCF`).
3. **Conteúdo do descanso** (tela quase toda preta, fonte pequena):
   - uma linha com o status curto (mesmo texto de `status_text`: "Ativo", "Pausado 3m10s",
     "Sem internet"…) e os bloqueios das últimas 24 h, por exemplo `Ativo  1234 bloq`;
   - um ponto que pisca a cada 1 s ao lado — prova de vida: se o firmware travar, ele para.
4. **Anti-marca:** o bloco muda de posição a cada 60 s, sorteando x/y dentro da área que
   cabe na tela.
5. **Saída:** clique no BOOT (como hoje: o primeiro clique só "acorda"), contagem de reset,
   modo de configuração ou um problema novo (Wi-Fi/internet caindo) voltam ao modo normal
   com brilho cheio — a lógica atual de `oled_wake` continua valendo.
6. **Atualização:** no descanso a tela é redesenhada 1×/s (o ponto e o status), em vez de
   4×/s, para gastar menos I²C/CPU.

## Escolhas deixadas ao implementador

- Valor exato do contraste mínimo (começar em `0x01` e ajustar olhando a placa).
- Formato exato da linha, desde que caiba em 128 px.

## Documentação

- README, seção **OLED**: trocar "o display apaga depois de 10 min" pela descrição do
  modo descanso.
- CHANGELOG: entrada nova.
