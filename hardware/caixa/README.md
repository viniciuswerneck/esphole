# Caixa impressa em 3D

Caixa de mesa em formato de mini monitor para o ESP32 DevKit de 38 pinos e o OLED SSD1306 de 0,96". Mede 68 × 56 × 50 mm e a tela fica inclinada 15° para trás.

| Arquivo | Imprimir | Observação |
|---|---|---|
| `tampa.stl` | 1 | Já está na posição de impressão (de cabeça para baixo). Não precisa de suporte. |
| `base.stl` | 1 | Não precisa de suporte. |
| `haste-botao.stl` | 2 | Uma para o RST e outra para o BOOT. As duas são iguais. Imprima em pé, sobre o pezinho. |
| `caixa-montada.step` | — | A montagem completa para abrir em CAD, com as placas e os parafusos de referência. |

Foi pensada para PLA numa Creality Ender-3. Use 3 paredes na tampa e na base e 100% de preenchimento nas hastes.

## O que comprar

- 4 parafusos M2×4 autoatarraxantes, para prender o OLED
- 4 parafusos M3×10 de cabeça escareada, para fechar a base
- 4 jumpers fêmea-fêmea para ligar o OLED

## Montagem

1. Vire a tampa de cabeça para baixo e coloque as duas hastes nas guias do teto, com o pezinho para dentro. Os furos estão marcados `RST` e `BOOT`.
2. Ligue os 4 jumpers no OLED e parafuse o display nos pinos atrás da janela.
3. Ligue os jumpers no ESP32 (veja a [ligação do display](../../README.md#ligação-do-display)) e encaixe a placa, com os botões embaixo das hastes e o micro-USB alinhado com o furo da lateral esquerda.
4. Feche com a base e aperte os 4 parafusos M3 por baixo.

## Antes de imprimir

Algumas medidas foram tiradas de placas típicas: o tamanho do DevKit (55 × 28 mm), a distância entre os furos do OLED (23,3 × 23,8 mm) e a posição dos botões. Os módulos variam entre fabricantes, então meça os seus com um paquímetro antes de imprimir.
