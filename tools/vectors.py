"""Gera test/test_bloom/vectors.h: índices do bloom calculados em Python para conferir o C++."""
import os, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from xxhash64 import bloom_indexes, xxh64  # noqa: E402

M, K = 16777216, 11
NAMES = ["doubleclick.net", "googleads.g.doubleclick.net", "pagead2.googlesyndication.com", "a", "ab",
         "abc.de", "x" * 31, "y" * 32, "z" * 33, "taboola.com", "outbrain.com", "github.com", "uol.com.br",
         "ads.exemplo.com", "a.b.c.d.e.f.g", "www.globo.com", "connect.facebook.net", "1.2.3.4.in-addr.arpa",
         "q" * 63 + ".com", "xn--80ak6aa92e.com"]
assert xxh64(b"abc") == 0x44BC2CF5AD770999

out = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "test", "test_bloom", "vectors.h")
with open(out, "w") as f:
    f.write("// gerado por tools/vectors.py — não editar\n#pragma once\n#include <cstdint>\n")
    f.write(f"static const uint32_t VEC_M = {M};\nstatic const uint32_t VEC_K = {K};\n")
    f.write("struct BloomVector { const char* name; uint32_t idx[%d]; };\n" % K)
    f.write("static const BloomVector VECTORS[] = {\n")
    for n in NAMES:
        f.write('  {"%s", {%s}},\n' % (n, ", ".join(str(i) for i in bloom_indexes(n, M, K))))
    f.write("};\n")
print("ok", out)
