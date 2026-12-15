#!/usr/bin/env python3
"""PPL uygulama simgesi (docs/assets/img/favicon.svg ile aynı çizim) -> PNG. Bağımlılık yok (yalnızca zlib).

Depoda ikili dosya tutmama kuralı nedeniyle .icns/.png depoya girmez: macOS derlemesi bu betikle 1024 px PNG üretir,
sips + iconutil ile PhotonPulse.icns yapar (tools/build_launcher_macos.sh).
Kullanım: make_icon.py <çıktı.png> [boyut=1024]
"""
import math
import struct
import sys
import zlib

BG = (0x0F, 0x11, 0x15)
G0 = (0x10, 0xB9, 0x81)  # zümrüt
G1 = (0x06, 0xB6, 0xD4)  # camgöbeği
# favicon.svg 64x64 birimde: dış kutu rx 14, çerçeve 2..62 rx 12 kalınlık 3, nabız çizgisi kalınlık 5
PULSE = [(10, 34), (21, 34), (26, 21), (34, 47), (40, 30), (43, 34), (54, 34)]


def rrect_sd(x, y, x0, y0, x1, y1, r):
    """Yuvarlatılmış dikdörtgene işaretli uzaklık (içeride negatif)."""
    cx, cy = (x0 + x1) / 2, (y0 + y1) / 2
    hx, hy = (x1 - x0) / 2 - r, (y1 - y0) / 2 - r
    qx, qy = abs(x - cx) - hx, abs(y - cy) - hy
    out = math.hypot(max(qx, 0), max(qy, 0))
    return out + min(max(qx, qy), 0) - r


def seg_dist(px, py, a, b):
    ax, ay = a
    bx, by = b
    dx, dy = bx - ax, by - ay
    t = max(0.0, min(1.0, ((px - ax) * dx + (py - ay) * dy) / (dx * dx + dy * dy)))
    return math.hypot(px - ax - t * dx, py - ay - t * dy)


def mix(a, b, t):
    return tuple(a[i] + (b[i] - a[i]) * t for i in range(3))


def render(size):
    s = size / 64.0
    px = 1.0 / s  # bir piksel, 64'lük birimde
    rows = []
    for j in range(size):
        y = (j + 0.5) / s
        row = bytearray([0])  # PNG satır filtresi: yok
        for i in range(size):
            x = (i + 0.5) / s
            # macOS simge ızgarası: kutu 64 birimin %80'i ortada (Big Sur kılavuzu), kenarlarda saydamlık
            u, v = (x - 6.4) / 0.8, (y - 6.4) / 0.8
            d_box = rrect_sd(u, v, 0, 0, 64, 64, 14) * 0.8
            a_box = max(0.0, min(1.0, 0.5 - d_box / px))
            if a_box <= 0:
                row += b"\x00\x00\x00\x00"
                continue
            col = BG
            g = mix(G0, G1, max(0.0, min(1.0, (u + v) / 128)))
            d_frame = abs(rrect_sd(u, v, 2, 2, 62, 62, 12)) - 1.5
            a_frame = max(0.0, min(1.0, 0.5 - d_frame * 0.8 / px))
            col = mix(col, g, a_frame)
            d_line = min(seg_dist(u, v, PULSE[k], PULSE[k + 1]) for k in range(len(PULSE) - 1)) - 2.5
            a_line = max(0.0, min(1.0, 0.5 - d_line * 0.8 / px))
            col = mix(col, g, a_line)
            row += bytes((int(col[0] + 0.5), int(col[1] + 0.5), int(col[2] + 0.5), int(a_box * 255 + 0.5)))
        rows.append(bytes(row))
    return b"".join(rows)


def png(path, size):
    raw = render(size)

    def chunk(tag, data):
        c = struct.pack(">I", len(data)) + tag + data
        return c + struct.pack(">I", zlib.crc32(tag + data) & 0xFFFFFFFF)

    with open(path, "wb") as f:
        f.write(b"\x89PNG\r\n\x1a\n")
        f.write(chunk(b"IHDR", struct.pack(">IIBBBBB", size, size, 8, 6, 0, 0, 0)))
        f.write(chunk(b"IDAT", zlib.compress(raw, 9)))
        f.write(chunk(b"IEND", b""))


if __name__ == "__main__":
    if len(sys.argv) < 2:
        sys.exit("kullanim: make_icon.py <cikti.png> [boyut]")
    png(sys.argv[1], int(sys.argv[2]) if len(sys.argv) > 2 else 1024)
