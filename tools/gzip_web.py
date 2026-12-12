# Pre-build (PlatformIO): comprime web/index.html em web/index.html.gz para embutir no firmware.
import gzip, os
try:
    Import("env")  # noqa: F821  (definido pelo PlatformIO)
    root = env.subst("$PROJECT_DIR")  # noqa: F821
except NameError:
    root = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
src = os.path.join(root, "web", "index.html")
dst = src + ".gz"
if not os.path.exists(dst) or os.path.getmtime(dst) < os.path.getmtime(src):
    with open(src, "rb") as f, open(dst, "wb") as raw, \
            gzip.GzipFile(fileobj=raw, mode="wb", compresslevel=9, mtime=0) as g:
        g.write(f.read())
