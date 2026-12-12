#!/usr/bin/env python3
"""Gera bloom.bin (formato EHB2) para o ESP Hole v2 a partir de listas públicas de bloqueio.

Ex.:
  python3 tools/build_bloom.py --out bloom.bin
  python3 tools/build_bloom.py --domains doubleclick.net,ads.x.com --out /tmp/b.bin   (teste)
Depois envie pelo painel (Sistema → Trocar lista) ou grave direto:
  esptool.py --port /dev/ttyUSB0 write_flash 0x200000 bloom.bin
"""
import argparse, math, os, re, struct, sys, time, urllib.request, zlib

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from xxhash64 import xxh64, SEED1, SEED2  # noqa: E402

PARTITION_BYTES = 0x1F0000            # partição "bloom" (partitions.csv)
HEADER = 64
M64 = 0xFFFFFFFFFFFFFFFF
DEFAULT_SOURCES = [
    "https://easylist.to/easylist/easylist.txt",
    "https://pgl.yoyo.org/adservers/serverlist.php?hostformat=hosts&mimetype=plaintext&useip=0.0.0.0",
    "https://raw.githubusercontent.com/Perflyst/PiHoleBlocklist/master/android-tracking.txt",
    "https://raw.githubusercontent.com/RPiList/specials/master/Blocklisten/Win10Telemetry",
    "https://adguardteam.github.io/HostlistsRegistry/assets/filter_1.txt",
    "https://adguardteam.github.io/HostlistsRegistry/assets/filter_2.txt",
    "https://adguardteam.github.io/HostlistsRegistry/assets/filter_4.txt",
    "https://adguardteam.github.io/HostlistsRegistry/assets/filter_7.txt",
    "https://adguardteam.github.io/HostlistsRegistry/assets/filter_11.txt",
    "https://adguardteam.github.io/HostlistsRegistry/assets/filter_18.txt",
    "https://adguardteam.github.io/HostlistsRegistry/assets/filter_30.txt",
    "https://adguardteam.github.io/HostlistsRegistry/assets/filter_48.txt",
    "https://adguardteam.github.io/HostlistsRegistry/assets/filter_55.txt",
]
DOMAIN_RE = re.compile(r"^(?:[a-z0-9_](?:[a-z0-9_-]{0,61}[a-z0-9_])?\.)+[a-z][a-z0-9-]{1,62}$")
ADBLOCK_RE = re.compile(r"^\|\|([a-z0-9._-]+)\^(?:\$(.*))?$")
NEVER = {"localhost", "localhost.localdomain", "local", "broadcasthost", "ip6-localhost", "ip6-loopback", "0.0.0.0"}


def extract(line):
    """Retorna o domínio de uma linha (hosts, lista simples ou regra ||dominio^ do AdBlock) ou None."""
    line = line.strip().lower()
    if not line or line[0] in "#!@[":
        return None
    m = ADBLOCK_RE.match(line)
    if m:
        opts = m.group(2) or ""
        if any(o in opts for o in ("domain=", "~", "denyallow", "badfilter", "dnsrewrite", "client=", "ctag=")):
            return None
        d = m.group(1)
    else:
        if any(c in line for c in "/$*|^") or re.search(r"\S#", line):   # "site.com##.anuncio" é regra cosmética
            return None
        parts = line.split("#")[0].split()
        if not parts:
            return None
        d = parts[1] if len(parts) >= 2 and re.match(r"^(0\.0\.0\.0|127\.0\.0\.1|::1?|::)$", parts[0]) else parts[0]
    d = d.strip(".")
    return d if d not in NEVER and len(d) <= 253 and DOMAIN_RE.match(d) else None


def fetch(url):
    req = urllib.request.Request(url, headers={"User-Agent": "esphole-build/2"})
    with urllib.request.urlopen(req, timeout=30) as r:
        return r.read().decode("utf-8", "replace")


def build(domains, m_bits):
    n = len(domains)
    k = max(1, min(16, round(m_bits / max(n, 1) * math.log(2))))
    bits = bytearray(m_bits // 8)
    for d in domains:
        b = d.encode()
        h1, h2 = xxh64(b, SEED1), xxh64(b, SEED2)
        for i in range(k):
            idx = ((h1 + i * h2) & M64) % m_bits
            bits[idx >> 3] |= 1 << (idx & 7)
    fp = (1 - math.exp(-k * n / m_bits)) ** k if n else 0.0
    header = struct.pack("<4sHBBIIII40s", b"EHB2", 1, k, 0, m_bits, n, zlib.crc32(bits) & 0xFFFFFFFF, int(time.time()), b"\0" * 40)
    assert len(header) == HEADER
    return header + bytes(bits), k, fp


def contains(blob, name):
    magic, ver, k, _, m, n, crc, _, _ = struct.unpack_from("<4sHBBIIII40s", blob)
    bits = blob[HEADER:HEADER + m // 8]
    b = name.encode()
    h1, h2 = xxh64(b, SEED1), xxh64(b, SEED2)
    return all(bits[(((h1 + i * h2) & M64) % m) >> 3] & (1 << ((((h1 + i * h2) & M64) % m) & 7)) for i in range(k))


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--sources", help="arquivo com uma URL por linha (padrão: as mesmas fontes do v1)")
    ap.add_argument("--extra", help="arquivo local com domínios extras (um por linha)")
    ap.add_argument("--domains", help="lista de domínios separados por vírgula (só esses; para teste)")
    ap.add_argument("--size-kb", type=int, default=PARTITION_BYTES // 1024, help="tamanho do arquivo (máx. 1984)")
    ap.add_argument("--out", required=True)
    a = ap.parse_args()
    size = min(a.size_kb * 1024, PARTITION_BYTES)
    m_bits = (size - HEADER) * 8

    found = set()
    if a.domains:
        for d in a.domains.split(","):
            d = extract(d)
            if d:
                found.add(d)
    else:
        urls = DEFAULT_SOURCES
        if a.sources:
            urls = [l.strip() for l in open(a.sources) if l.strip() and not l.startswith("#")]
        for url in urls:
            try:
                txt = fetch(url)
            except Exception as e:  # uma fonte fora do ar não derruba a geração
                print(f"  aviso: {url} falhou ({e})", file=sys.stderr)
                continue
            before = len(found)
            found.update(d for d in map(extract, txt.splitlines()) if d)
            print(f"  {len(found) - before:>7} novos  {url}")
    if a.extra:
        found.update(d for d in map(extract, open(a.extra)) if d)
    if not found:
        sys.exit("nenhum domínio encontrado")

    domains = sorted(found)
    blob, k, fp = build(domains, m_bits)
    with open(a.out, "wb") as f:
        f.write(blob)
    for d in domains[:3] + domains[-3:]:
        assert contains(blob, d), d
    print(f"domínios: {len(domains)}  k={k}  m={m_bits} bits  falso positivo estimado: {fp * 100:.4f}%  arquivo: {len(blob)} bytes")
    if fp > 0.0005:
        print("AVISO: falso positivo acima de 0,05% — considere menos fontes", file=sys.stderr)


if __name__ == "__main__":
    main()
