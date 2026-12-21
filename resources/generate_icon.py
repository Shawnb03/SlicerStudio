#!/usr/bin/env python3
"""Generates resources/slicerstudio.ico (Windows icon, PNG-compressed entries).

Pure standard library; run `python resources/generate_icon.py` after changing the design.
"""
import os
import struct
import zlib

ROOT = os.path.dirname(os.path.abspath(__file__))


def blend(dst, src, alpha):
    a = alpha
    return (
        int(dst[0] * (1 - a) + src[0] * a + 0.5),
        int(dst[1] * (1 - a) + src[1] * a + 0.5),
        int(dst[2] * (1 - a) + src[2] * a + 0.5),
    )


def fill_polygon(buf, size, pts, color, alpha=1.0):
    """Even-odd scanline fill. buf is a list of [r,g,b,a] rows (flattened list)."""
    ys = [p[1] for p in pts]
    y0, y1 = max(0, int(min(ys))), min(size - 1, int(max(ys)) + 1)
    n = len(pts)
    for y in range(y0, y1 + 1):
        yc = y + 0.5
        xs = []
        for i in range(n):
            x1, yy1 = pts[i]
            x2, yy2 = pts[(i + 1) % n]
            if (yy1 <= yc < yy2) or (yy2 <= yc < yy1):
                xs.append(x1 + (yc - yy1) * (x2 - x1) / (yy2 - yy1))
        xs.sort()
        for k in range(0, len(xs) - 1, 2):
            xa = max(0, int(xs[k] + 0.5))
            xb = min(size - 1, int(xs[k + 1] - 0.5))
            for x in range(xa, xb + 1):
                i = (y * size + x) * 4
                r, g, b, a = buf[i], buf[i + 1], buf[i + 2], buf[i + 3]
                src = (color[0], color[1], color[2])
                nr, ng, nb = blend((r, g, b), src, alpha)
                if buf[i + 3] == 0:
                    buf[i], buf[i + 1], buf[i + 2], buf[i + 3] = color[0], color[1], color[2], int(255 * alpha)
                else:
                    buf[i], buf[i + 1], buf[i + 2], buf[i + 3] = nr, ng, nb, max(a, int(255 * alpha))


def rounded_rect(buf, size, x0, y0, x1, y1, radius, top_color, bottom_color):
    for y in range(max(0, y0), min(size, y1)):
        for x in range(max(0, x0), min(size, x1)):
            dx = max(x0 + radius - x - 0.5, 0, x + 0.5 - (x1 - radius))
            dy = max(y0 + radius - y - 0.5, 0, y + 0.5 - (y1 - radius))
            if dx * dx + dy * dy <= radius * radius:
                t = (y - y0) / float(y1 - y0)
                r = int(top_color[0] * (1 - t) + bottom_color[0] * t)
                g = int(top_color[1] * (1 - t) + bottom_color[1] * t)
                b = int(top_color[2] * (1 - t) + bottom_color[2] * t)
                i = (y * size + x) * 4
                buf[i:i + 4] = [r, g, b, 255]


def render(size):
    buf = [0] * (size * size * 4)
    s = size / 256.0
    rounded_rect(buf, size, int(6 * s), int(6 * s), int(250 * s), int(250 * s), int(44 * s), (58, 132, 235), (22, 68, 158))
    # Three stacked layers (isometric rhombi) in light blue and orange.
    layers = [
        (176, (240, 246, 255)),
        (140, (190, 220, 255)),
        (104, (120, 180, 255)),
    ]
    for cy, col in layers:
        pts = [
            (128 * s, (cy - 24) * s),
            (208 * s, cy * s),
            (128 * s, (cy + 24) * s),
            (48 * s, cy * s),
        ]
        fill_polygon(buf, size, pts, col, 0.96)
        # side walls give a hint of thickness
        fill_polygon(buf, size, [(48 * s, cy * s), (128 * s, (cy + 24) * s), (128 * s, (cy + 34) * s), (48 * s, (cy + 10) * s)], (30, 80, 170), 0.95)
        fill_polygon(buf, size, [(208 * s, cy * s), (128 * s, (cy + 24) * s), (128 * s, (cy + 34) * s), (208 * s, (cy + 10) * s)], (20, 60, 140), 0.95)
    # Orange nozzle "printing" dot on the top layer
    cx, cy, r = 128 * s, 88 * s, 16 * s
    for y in range(int(cy - r), int(cy + r) + 1):
        for x in range(int(cx - r), int(cx + r) + 1):
            if 0 <= x < size and 0 <= y < size and (x - cx) ** 2 + (y - cy) ** 2 <= r * r:
                i = (y * size + x) * 4
                buf[i:i + 4] = [255, 150, 40, 255]
    return buf


def png_encode(size, rgba):
    raw = bytearray()
    for y in range(size):
        raw.append(0)
        row = rgba[(y * size * 4):((y + 1) * size * 4)]
        raw.extend(bytes(row))

    def chunk(tag, data):
        c = struct.pack(">I", len(data)) + tag + data
        return c + struct.pack(">I", zlib.crc32(tag + data) & 0xFFFFFFFF)

    ihdr = struct.pack(">IIBBBBB", size, size, 8, 6, 0, 0, 0)
    return b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", ihdr) + chunk(b"IDAT", zlib.compress(bytes(raw), 9)) + chunk(b"IEND", b"")


def main():
    sizes = [16, 24, 32, 48, 64, 128, 256]
    images = [(sz, png_encode(sz, render(sz))) for sz in sizes]
    header = struct.pack("<HHH", 0, 1, len(images))
    entries = b""
    data = b""
    offset = 6 + 16 * len(images)
    for sz, png in images:
        w = 0 if sz >= 256 else sz
        entries += struct.pack("<BBBBHHII", w, w, 0, 0, 1, 32, len(png), offset)
        offset += len(png)
        data += png
    out = os.path.join(ROOT, "slicerstudio.ico")
    with open(out, "wb") as f:
        f.write(header + entries + data)
    print("wrote", out, os.path.getsize(out), "bytes")


if __name__ == "__main__":
    main()
