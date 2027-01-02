"""The extra stars: three Super Famicom background layers, one for each speed.

Returns what goes into video memory at word $7000: the maps of layers 2, 3 and 4
($7000, $7400, $7800), then their tiles from $7C00 (numbers 384-511)."""
import struct

FIRST, COLS, ROWS = 384, 11, 10


def build():
    maps = [[FIRST] * 1024 for _ in range(3)]
    tiles, number = [bytes(16)], {}
    r = 0x2F6E2B1
    for i in range(COLS * ROWS):
        kind = (0, 1, 0, 0, 1, 0, 2)[(i * 3 + i // COLS) % 7]     # far, middle, near
        r = (r * 1664525 + 1013904223) & 0xFFFFFFFF
        x = i % COLS * 23 + (r >> 16 & 255) % 23
        y = i // COLS * 256 // ROWS + (r >> 24) % 25
        colour = 2 if kind < 2 and i % 3 == 0 else 1
        # a dot, two dots, or a small cross; each has to fit into one tile
        dots = (((0, 0),), ((0, 0), (0, 1)), ((1, 0), (0, 1), (1, 1), (2, 1), (1, 2)))[kind]
        fx, fy = (min(v & 7, 7 - max(d[k] for d in dots)) for k, v in enumerate((x, y)))
        t = bytearray(16)
        for dx, dy in dots: t[(fy + dy) * 2 + colour - 1] |= 0x80 >> (fx + dx)
        t = bytes(t)
        if t not in number: number[t] = FIRST + len(tiles); tiles.append(t)
        maps[kind][y // 8 * 32 + x // 8] = number[t]
    assert len(tiles) <= 128
    return b"".join(struct.pack("<1024H", *m) for m in maps) + b"".join(tiles).ljust(2048, b"\0")
