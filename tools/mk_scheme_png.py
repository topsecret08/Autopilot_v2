#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""Рисует пример картинки для схемы HMI: sdcard_src/images/cube.png.

Запуск: python3 tools/mk_scheme_png.py
Без внешних библиотек: PNG пишется через zlib.
"""

import os
import struct
import sys
import zlib

W, H = 100, 110
BG_BORDER = (0x2F, 0x6A, 0x93, 255)
BODY_TOP = (0x13, 0x28, 0x4C, 255)
BODY_BOT = (0x0A, 0x15, 0x28, 255)
LIQ_TOP = (0x1B, 0x7A, 0x96, 255)
LIQ_BOT = (0x0F, 0x4E, 0x66, 255)
SHINE = (0x8F, 0xD8, 0xF0, 90)


def blend(dst, src):
    a = src[3] / 255.0
    return (
        int(src[0] * a + dst[0] * (1 - a)),
        int(src[1] * a + dst[1] * (1 - a)),
        int(src[2] * a + dst[2] * (1 - a)),
        255,
    )


def mix(a, b, t):
    return tuple(int(a[i] + (b[i] - a[i]) * t) for i in range(3)) + (255,)


def write_png(path, rows):
    raw = b"".join(b"\x00" + b"".join(struct.pack("BBBB", *p) for p in row) for row in rows)

    def chunk(tag, data):
        return (struct.pack(">I", len(data)) + tag + data +
                struct.pack(">I", zlib.crc32(tag + data) & 0xFFFFFFFF))

    png = b"\x89PNG\r\n\x1a\n"
    png += chunk(b"IHDR", struct.pack(">IIBBBBB", W, H, 8, 6, 0, 0, 0))
    png += chunk(b"IDAT", zlib.compress(raw, 9))
    png += chunk(b"IEND", b"")
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, "wb") as f:
        f.write(png)


def inside_round_rect(x, y, x0, y0, x1, y1, r):
    if x < x0 or x > x1 or y < y0 or y > y1:
        return False
    cx = min(max(x, x0 + r), x1 - r)
    cy = min(max(y, y0 + r), y1 - r)
    return (x - cx) ** 2 + (y - cy) ** 2 <= r * r


def main():
    body = (14, 16, 85, 104)
    cap = (38, 8, 61, 17)
    liq_y = 62
    rows = []
    for y in range(H):
        row = []
        for x in range(W):
            px = (0, 0, 0, 0)
            if inside_round_rect(x, y, *body, 10):
                t = (y - body[1]) / float(body[3] - body[1])
                px = mix(BODY_TOP, BODY_BOT, t)
                if y >= liq_y and inside_round_rect(x, y, body[0] + 4, body[1] + 4,
                                                    body[2] - 4, body[3] - 4, 8):
                    lt = (y - liq_y) / float(body[3] - 4 - liq_y)
                    px = mix(LIQ_TOP, LIQ_BOT, lt)
                if 20 <= x <= 26 and body[1] + 8 < y < liq_y - 6:
                    px = blend(px, SHINE)
            if inside_round_rect(x, y, *body, 10) and not inside_round_rect(
                    x, y, body[0] + 3, body[1] + 3, body[2] - 3, body[3] - 3, 8):
                px = BG_BORDER
            if cap[0] <= x <= cap[2] and cap[1] <= y <= cap[3]:
                px = BG_BORDER
            row.append(px)
        rows.append(row)

    out = sys.argv[1] if len(sys.argv) > 1 else "sdcard_src/images/cube.png"
    write_png(out, rows)
    print("ok:", out, W, "x", H)


if __name__ == "__main__":
    main()
