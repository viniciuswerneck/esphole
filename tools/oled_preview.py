#!/usr/bin/env python3
"""Prévia das telas do OLED de duas cores (amarelo 0..15, azul 16..63).

Uso:
  mkdir -p /tmp/telas
  ESPHOLE_SCREEN_DUMP=/tmp/telas pio test -e native -f test_screens
  python3 tools/oled_preview.py /tmp/telas telas.png

Gera uma folha PNG com todas as telas lado a lado, ampliadas, com os pixels separados
como no display real. Precisa do Pillow.
"""
import sys
from pathlib import Path

from PIL import Image, ImageDraw

SCALE, GAP = 4, 1                      # pixel de 4 px com 1 px de vão
YELLOW, BLUE = (255, 214, 10), (64, 196, 255)
OFF, BG, LABEL = (10, 12, 16), (28, 28, 30), (200, 200, 200)


def read_pbm(path: Path) -> list[list[int]]:
    lines = [ln.split("#", 1)[0] for ln in path.read_text().splitlines()]   # PBM aceita comentários
    tokens = " ".join(lines).split()
    assert tokens[0] == "P1", path
    w, h = int(tokens[1]), int(tokens[2])
    digits = "".join(tokens[3:])          # P1 permite bits colados ("0101") ou separados
    bits = [int(ch) for ch in digits[:w * h]]
    return [bits[y * w:(y + 1) * w] for y in range(h)]


def render(bits: list[list[int]]) -> Image.Image:
    h, w = len(bits), len(bits[0])
    img = Image.new("RGB", (w * SCALE, h * SCALE), OFF)
    d = ImageDraw.Draw(img)
    for y in range(h):
        color = YELLOW if y < 16 else BLUE
        for x in range(w):
            if bits[y][x]:
                d.rectangle([x * SCALE, y * SCALE, x * SCALE + SCALE - 1 - GAP, y * SCALE + SCALE - 1 - GAP], fill=color)
    return img


def main() -> None:
    src, out = Path(sys.argv[1]), Path(sys.argv[2])
    names = sys.argv[3:] or sorted(p.stem for p in src.glob("*.pbm"))
    shots = [(n, render(read_pbm(src / f"{n}.pbm"))) for n in names]
    cols = 2 if len(shots) > 1 else 1
    rows = (len(shots) + cols - 1) // cols
    sw, sh = shots[0][1].size
    pad, label_h = 24, 22
    sheet = Image.new("RGB", (cols * (sw + pad) + pad, rows * (sh + pad + label_h) + pad), BG)
    d = ImageDraw.Draw(sheet)
    for i, (name, img) in enumerate(shots):
        x = pad + (i % cols) * (sw + pad)
        y = pad + (i // cols) * (sh + pad + label_h)
        d.text((x, y), name, fill=LABEL)
        sheet.paste(img, (x, y + label_h))
    sheet.save(out)


if __name__ == "__main__":
    main()
