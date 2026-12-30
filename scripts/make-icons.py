# Draws app/icons/boxtube.svg (flat <polygon> shapes only) into the PNG sizes and the Windows .ico the apps use.
# Usage: python -I scripts/make-icons.py        Writes app/icons/png/boxtube-<N>.png and app/icons/boxtube.ico.
# No libraries: each pixel is the average of 16x16 samples (4x4 from 128 px up), the shapes painted in order.
import re, struct, zlib
from pathlib import Path

DIR = Path(__file__).resolve().parent.parent / "app" / "icons"
svg = (DIR / "boxtube.svg").read_text(encoding="utf-8")
W, H = map(float, re.search(r'viewBox="0 0 ([\d.]+) ([\d.]+)"', svg).groups())
shapes = [([tuple(map(float, p.split(","))) for p in m[1].split()], bytes.fromhex(m[2]))
          for m in re.finditer(r'<polygon points="([^"]+)" fill="#([0-9A-Fa-f]{6})"/>', svg)]
if not shapes: raise SystemExit("no polygons in boxtube.svg")

def crossings(pts, y):   # where the outline crosses this height; inside: an odd number of them lies to the right
    return [(xj - xi) * (y - yi) / (yj - yi) + xi for (xi, yi), (xj, yj) in zip(pts, pts[-1:] + pts[:-1]) if (yi > y) != (yj > y)]

def render(size):
    n = 4 if size >= 128 else 16   # large sizes need fewer samples per pixel
    us = [(x + (sx + 0.5) / n) * W / size for x in range(size) for sx in range(n)]; out = bytearray()
    for y in range(size):
        sums = [[0, 0, 0, 0] for _ in range(size)]
        for sy in range(n):
            v = (y + (sy + 0.5) / n) * H / size
            row = [(c, rgb) for c, rgb in ((crossings(pts, v), rgb) for pts, rgb in reversed(shapes)) if c]   # the last shape on top
            for i, u in enumerate(us):
                for c, rgb in row:
                    if sum(u < x for x in c) & 1:
                        s = sums[i // n]; s[0] += rgb[0]; s[1] += rgb[1]; s[2] += rgb[2]; s[3] += 1
                        break
        for r, g, b, a in sums: out += bytes(int(k / a + 0.5) for k in (r, g, b)) + bytes([int(255 * a / (n * n) + 0.5)]) if a else bytes(4)
    return bytes(out)

def chunk(kind, data): return struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data))
def png(size, px):   # 8-bit RGBA
    raw = b"".join(b"\0" + px[y * size * 4:(y + 1) * size * 4] for y in range(size))
    return b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", size, size, 8, 6, 0, 0, 0)) + chunk(b"IDAT", zlib.compress(raw, 9)) + chunk(b"IEND", b"")

made = {size: png(size, render(size)) for size in (16, 20, 24, 32, 40, 48, 64, 128, 256, 512)}
(DIR / "png").mkdir(exist_ok=True)
for size, data in made.items(): (DIR / "png" / f"boxtube-{size}.png").write_bytes(data)

# .ico with PNG entries (Windows Vista and later), the sizes Explorer, the taskbar and the title bar ask for
ico = (16, 20, 24, 32, 40, 48, 64, 256); head = struct.pack("<HHH", 0, 1, len(ico)); at = 6 + 16 * len(ico)
for size in ico: head += struct.pack("<BBBBHHII", size % 256, size % 256, 0, 0, 1, 32, len(made[size]), at); at += len(made[size])
(DIR / "boxtube.ico").write_bytes(head + b"".join(made[s] for s in ico))
print(f"boxtube.ico and {len(made)} PNGs in app/icons")
