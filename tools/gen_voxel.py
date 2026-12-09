#!/usr/bin/env python3
"""Makes the landscape of VOXEL (tools/vm-examples/voxel.s): a 128 x 128 height map (an island
from a diamond-square fractal, wrapping at the edges, the sea flat) and the palette.

    python3 tools/gen_voxel.py            (--check: only tell whether the files are up to date)

Writes tools/vm-examples/voxel/height.bin (16384 bytes, row by row), pal.bin (RGB565 for
palette entries 64-239: 12 height bands x 12 light levels, then 32 sky colours) and
colang.bin (160 column angles for a 60 degree view). Standard library only.
"""
import math
import pathlib
import random
import sys

ROOT = pathlib.Path(__file__).resolve().parent.parent
OUT = ROOT / "tools" / "vm-examples" / "voxel"
N = 128
SEA = 52

# Height bands: deep sea, sea, shallows, sand, 4 greens, 2 rock, 2 snow.
BANDS = [(16, 40, 110), (24, 64, 150), (40, 110, 180), (210, 196, 130), (96, 160, 60),
         (70, 140, 50), (50, 116, 44), (90, 110, 50), (120, 108, 90), (140, 132, 120),
         (220, 220, 228), (250, 250, 255)]


def rgb565(r, g, b):
    r, g, b = (max(0, min(255, int(v))) for v in (r, g, b))
    return ((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3)


def heightmap():
    rnd = random.Random(2026)
    h = [[0.0] * N for _ in range(N)]
    step, scale = N, 1.0
    while step > 1:
        half = step // 2
        for y in range(0, N, step):                 # diamond
            for x in range(0, N, step):
                a = h[y][x] + h[y][(x + step) % N] + h[(y + step) % N][x] + h[(y + step) % N][(x + step) % N]
                h[(y + half) % N][(x + half) % N] = a / 4 + rnd.uniform(-scale, scale)
        for y in range(0, N, half):                 # square
            for x in range((y // half + 1) % 2 * half, N, step):
                a = (h[(y - half) % N][x] + h[(y + half) % N][x] + h[y][(x - half) % N]
                     + h[y][(x + half) % N])
                h[y][x] = a / 4 + rnd.uniform(-scale, scale)
        step, scale = half, scale * 0.5
    for _ in range(4):                              # smooth it
        h = [[(h[y][x] * 4 + h[y][(x + 1) % N] + h[y][(x - 1) % N] + h[(y + 1) % N][x]
               + h[(y - 1) % N][x]) / 8 for x in range(N)] for y in range(N)]
    lo = min(min(r) for r in h)
    hi = max(max(r) for r in h)
    out = bytearray()
    for y in range(N):
        for x in range(N):
            v = (h[y][x] - lo) / (hi - lo)
            v = v ** 1.4 * 255                       # more lowland, sharper peaks
            out.append(max(SEA, min(255, int(v))))   # the sea is flat
    return bytes(out)


def palette():
    out = []
    for (r, g, b) in BANDS:
        for light in range(12):
            f = 0.45 + light * 0.06                  # 0.45 .. 1.11
            out.append(rgb565(r * f, g * f, b * f))
    for i in range(32):                              # sky: deep blue at the top, pale at the horizon
        t = i / 31
        out.append(rgb565(40 + 160 * t, 80 + 140 * t, 170 + 70 * t))
    return b"".join(v.to_bytes(2, "little") for v in out)


def colang():
    out = bytearray()
    for x in range(160):
        a = math.atan((x - 79.5) / 138.6)
        out += (int(round(a / (2 * math.pi) * 65536)) & 0xFFFF).to_bytes(2, "little")
    return bytes(out)


def files():
    return {"height.bin": heightmap(), "pal.bin": palette(), "colang.bin": colang()}


def main():
    check = "--check" in sys.argv[1:]
    ok = True
    for name, data in files().items():
        path = OUT / name
        if check:
            if not path.exists() or path.read_bytes() != data:
                print(f"{path.relative_to(ROOT)}: OUT OF DATE, run tools/gen_voxel.py")
                ok = False
        else:
            OUT.mkdir(parents=True, exist_ok=True)
            path.write_bytes(data)
    if not check:
        print(f"wrote {OUT.relative_to(ROOT)}/ (3 files)")
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
