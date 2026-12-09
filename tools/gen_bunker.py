#!/usr/bin/env python3
"""Makes the data of BUNKER (tools/vm-examples/bunker.s), a first-person shooter on the bitmap
layer: palette, wall textures, the drone, the gun sprites, the ray tables, the level.

    python3 tools/gen_bunker.py            (--check: only tell whether the files are up to date)

Writes tools/vm-examples/bunker/*.bin, which bunker.s takes in with .incbin. Everything is drawn
here from code (no image files), so it is all original. Standard library only.

Colours: 64 base colours, each in 4 shades (index + 64 x shade: 100, 66, 42, 24 percent), so
the program darkens a texel with one OR. 1-15 are the system colours (the text layer uses them),
16-31 the gun (sprite palette bank 1), 32-39 brick, 40-47 metal, 48-55 computer panels,
56-63 stone and the drone.
"""
import math
import pathlib
import random
import sys

ROOT = pathlib.Path(__file__).resolve().parent.parent
OUT = ROOT / "tools" / "vm-examples" / "bunker"
TEX = 32                     # texture and drone size
VIEW_W, VIEW_H = 160, 80     # the view in logical pixels (shown at 2 x 2)
FOCAL = 138.6                # 80 / tan(30 degrees): a 60 degree view

SYSTEM = [(255, 255, 255), (224, 40, 40), (40, 200, 64), (48, 80, 232), (248, 224, 48),
          (48, 216, 232), (216, 64, 216), (88, 88, 88), (176, 176, 176), (248, 144, 32),
          (144, 88, 40), (248, 152, 192), (144, 240, 128), (128, 176, 255), (24, 32, 128)]
GUN = [(0, 0, 0), (20, 20, 24), (44, 46, 52), (70, 74, 82), (100, 104, 114), (134, 138, 150),
       (170, 174, 186), (210, 214, 224), (90, 60, 30), (130, 90, 50), (255, 250, 200),
       (255, 230, 90), (255, 170, 40), (240, 90, 20), (180, 30, 20), (60, 200, 255)]
BRICK = [(70, 28, 20), (96, 40, 28), (124, 52, 34), (150, 66, 42), (172, 84, 54), (60, 56, 52),
         (88, 84, 78), (40, 36, 34)]
METAL = [(36, 44, 56), (52, 62, 78), (70, 82, 100), (92, 106, 126), (120, 134, 154),
         (156, 170, 188), (200, 160, 40), (30, 30, 34)]
TECH = [(20, 36, 32), (30, 60, 52), (40, 90, 76), (60, 130, 110), (90, 200, 170),
        (220, 60, 50), (240, 220, 80), (16, 20, 24)]
STONE = [(54, 60, 50), (80, 86, 70), (110, 114, 94), (60, 30, 90), (96, 50, 140),
         (150, 90, 200), (250, 250, 250), (230, 40, 60)]
SHADES = [1.0, 0.66, 0.42, 0.24]


def rgb565(r, g, b):
    return ((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3)


def palette(hurt=False):
    """The 256 colours; hurt: the same, half red (the flash when a drone zaps the player)."""
    base = [(0, 0, 0)] + SYSTEM + GUN + BRICK + METAL + TECH + STONE
    assert len(base) == 64
    out = []
    for s in SHADES:
        for (r, g, b) in base:
            r, g, b = int(r * s), int(g * s), int(b * s)
            if hurt:
                r, g, b = (r + 255) // 2, g // 2, b // 2
            out.append(rgb565(r, g, b))
    out[0] = 0
    return out


# ---- wall textures (32 x 32 base colours) ------------------------------------------------

def tex_brick(rnd):
    t = [[0] * TEX for _ in range(TEX)]
    for y in range(TEX):
        row = y // 8
        for x in range(TEX):
            off = 8 if row % 2 else 0
            bx = (x + off) % 16
            if y % 8 == 7 or bx == 15:
                c = 37 + (1 if rnd.random() < 0.3 else 0)    # mortar
            else:
                shade = 2 + ((x + off) // 16 + row * 3) % 3   # each brick its own red
                c = 32 + shade + (rnd.random() < 0.15) - (rnd.random() < 0.15)
                if y % 8 == 0 or bx == 0:
                    c = min(c + 1, 36)                       # lit edge
                if y % 8 == 6 or bx == 14:
                    c = max(c - 1, 32)                       # shadow edge
            t[y][x] = c
    return t


def tex_metal(rnd):
    t = [[0] * TEX for _ in range(TEX)]
    for y in range(TEX):
        for x in range(TEX):
            c = 42 + (1 if (x // 2 + y) % 7 == 0 else 0)
            if x in (0, 16) or y in (0, 16):
                c = 45                                       # panel edge, lit
            elif x in (15, 31) or y in (15, 31):
                c = 40                                       # panel edge, dark
            elif (x % 16, y % 16) in ((3, 3), (12, 3), (3, 12), (12, 12)):
                c = 44                                       # rivets
            elif (x % 16, y % 16) in ((4, 4), (13, 4), (4, 13), (13, 13)):
                c = 41
            if 22 <= y <= 25 and 2 <= x <= 29 and (x // 3) % 2 == 0:
                c = 46 if y < 24 else 47                     # warning stripe
            t[y][x] = c
    return t


def tex_tech(rnd):
    t = [[50] * TEX for _ in range(TEX)]
    for y in range(TEX):
        for x in range(TEX):
            if x == 0 or y == 0:
                t[y][x] = 52
            elif x == 31 or y == 31:
                t[y][x] = 55
            elif 4 <= x <= 27 and 4 <= y <= 15:            # a screen with a graph
                t[y][x] = 48
                if y == 15 - int(5 + 4 * math.sin(x / 3.0)):
                    t[y][x] = 54
                if y == 10 and x % 2 == 0:
                    t[y][x] = 49
            elif 19 <= y <= 27 and 4 <= x <= 27:           # buttons and lights
                if (x - 4) % 6 < 4 and (y - 19) % 5 < 3:
                    t[y][x] = [53, 54, 52, 51][((x - 4) // 6 + (y - 19) // 5) % 4]
                else:
                    t[y][x] = 49
            else:
                t[y][x] = 50 + (1 if rnd.random() < 0.08 else 0)
    return t


def tex_stone(rnd):
    t = [[0] * TEX for _ in range(TEX)]
    seeds = [(rnd.randrange(TEX), rnd.randrange(TEX)) for _ in range(9)]
    for y in range(TEX):
        for x in range(TEX):
            d = sorted(min((x - sx) % TEX, (sx - x) % TEX) ** 2 + min((y - sy) % TEX, (sy - y) % TEX) ** 2
                       for sx, sy in seeds)
            edge = math.sqrt(d[1]) - math.sqrt(d[0])
            if edge < 1.2:
                c = 56
            else:
                c = 57 + (1 if edge > 4 else 0) + (1 if rnd.random() < 0.1 else 0)
                c = min(c, 58)
            if y > 24 and rnd.random() < (y - 24) / 14:
                c = 35 if c != 56 else 56                    # moss? no: a dark stain
            t[y][x] = c
    return t


def column_words(t):
    """Column-major, each texel as a word with the byte twice (two screen pixels)."""
    out = bytearray()
    for x in range(TEX):
        for y in range(TEX):
            c = t[y][x]
            out += bytes([c, c])
    return out


# ---- the drone (32 x 32, 0 transparent) ------------------------------------------------

def drone(frame):
    t = [[0] * TEX for _ in range(TEX)]
    cx, cy, r = 15.5, 17.0, 11.0 if frame < 2 else 7.0
    for y in range(TEX):
        for x in range(TEX):
            dx, dy = x - cx, y - cy
            d = math.hypot(dx, dy)
            if d <= r:
                light = (-dx * 0.5 - dy * 0.7) / r + 0.5           # lit from the top left
                c = 59 + max(-1, min(2, int(light * 2.6)))       # 58-61... keep in 59-61
                c = max(59, min(61, c))
                if frame == 1:
                    c = 62 if (x + y) % 3 else 63                # hit: white and red
                t[y][x] = c
            if frame < 2 and d <= r:                             # the eye
                ex, ey = dx + 0.5, dy + 1.0
                e = math.hypot(ex, ey * 1.3)
                if e < 6.0:
                    t[y][x] = 62 if frame == 0 else 63
                if e < 3.2:
                    t[y][x] = 63 if frame == 0 else 62
                if e < 1.4:
                    t[y][x] = 7 + 64 * 3                        # dark pupil (a shaded grey)
    if frame < 2:                                                # horns and fins
        for k in range(5):
            for side in (-1, 1):
                x = int(cx + side * (6 + k))
                y = int(cy - 10 - k // 2)
                if 0 <= x < TEX and 0 <= y < TEX:
                    t[y][x] = 60
        for y in range(int(cy + r - 1), min(TEX, int(cy + r + 4))):
            for x in range(13, 19):
                if (x + y) % 2 == 0:
                    t[y][x] = 58
    else:                                                        # bursting: sparks
        rnd = random.Random(7)
        for _ in range(40):
            a = rnd.random() * 6.283
            d = rnd.uniform(8, 15)
            x, y = int(cx + d * math.cos(a)), int(cy + d * math.sin(a))
            if 0 <= x < TEX and 0 <= y < TEX:
                t[y][x] = rnd.choice([63, 62, 5 + 0, 10 + 0])
    out = bytearray()
    for x in range(TEX):
        for y in range(TEX):
            out.append(t[y][x])
    return out


# ---- the gun: 4 sprite patterns (2 x 2 = 32 x 32) and a muzzle flash ----------------------

def gun_pixels():
    g = [[0] * 32 for _ in range(32)]

    def rect(x0, y0, x1, y1, c):
        for y in range(y0, y1):
            for x in range(x0, x1):
                g[y][x] = c
    rect(12, 0, 20, 18, 4)       # barrel
    rect(13, 0, 15, 18, 6)       # its highlight
    rect(18, 0, 20, 18, 2)
    rect(11, 2, 21, 4, 3)        # rings
    rect(11, 8, 21, 10, 3)
    rect(13, 0, 19, 1, 1)        # muzzle
    rect(8, 16, 24, 26, 3)       # body
    rect(9, 16, 12, 26, 5)
    rect(21, 16, 24, 26, 2)
    rect(10, 18, 22, 20, 15)     # a blue light strip
    rect(6, 24, 26, 32, 8)       # hands
    rect(7, 24, 11, 32, 9)
    rect(21, 24, 25, 32, 9)
    rect(12, 26, 20, 32, 2)      # grip
    return g


def flash_pixels():
    g = [[0] * 16 for _ in range(16)]
    for y in range(16):
        for x in range(16):
            d = math.hypot(x - 7.5, (y - 9.0) * 1.2)
            a = math.atan2(y - 9.0, x - 7.5)
            spike = 6.5 + 1.8 * math.cos(a * 5)
            if d < spike:
                g[y][x] = 10 if d < 2.5 else 11 if d < 4.2 else 12 if d < 5.8 else 13
    return g


def pattern(g, ox, oy):
    """A 16 x 16 tile of g as a sprite pattern: 4-bit pixels, the left pixel in the high nibble."""
    out = bytearray()
    for y in range(16):
        for x in range(0, 16, 2):
            out.append(g[oy + y][ox + x] << 4 | g[oy + y][ox + x + 1])
    return out


# ---- tables ------------------------------------------------------------------------------

def recip():
    """1 / |ray direction|: index = |d| >> 4 (d: 16384 = 1), the result in 8.8 (unsigned)."""
    out = bytearray()
    for i in range(1025):
        v = 256 * 16384 / (i * 16 + 8)
        out += min(65535, int(round(v))).to_bytes(2, "little")
    return out


def column_tables():
    ang, cosc = bytearray(), bytearray()
    for x in range(VIEW_W):
        a = math.atan((x - VIEW_W / 2 + 0.5) / FOCAL)
        ang += (int(round(a / (2 * math.pi) * 65536)) & 0xFFFF).to_bytes(2, "little")
        cosc += int(round(math.cos(a) * 256)).to_bytes(2, "little")
    return ang, cosc


def rows():
    """Ceiling (rows 0-39) and floor (40-79) colours as words: darker towards the horizon."""
    out = bytearray()
    for y in range(VIEW_H):
        if y < VIEW_H // 2:
            s = min(3, y * 4 // (VIEW_H // 2))
            c = 41 + 64 * s                     # dark metal ceiling
        else:
            s = min(3, (VIEW_H - 1 - y) * 4 // (VIEW_H // 2))
            c = 57 + 64 * s                     # stone floor
        out += bytes([c, c])
    return out


# ---- the level -----------------------------------------------------------------------------

LEVEL = [
    "################################",
    "#......#.........#.............#",
    "#..P...#....m....#......m......#",
    "#......T.........T.............#",
    "#......TTTT...TTTT....MMMMM....#",
    "#..............................#",
    "#......#..........m...M...M....#",
    "###..###..SSSSSS......M...M....#",
    "#......#..S....S......M.m.M....#",
    "#......#..S....S......MM.MM....#",
    "#..m...#..S..m.S...............#",
    "#......#..SS..SS.......m.......#",
    "#......#.......................#",
    "####.#####.....MMMM..MMMMMM..###",
    "#..........................T...#",
    "#...m......................T...#",
    "#.....SSS....TTTTTT....m...T...#",
    "#.....S.S....T....T........T...#",
    "#.....S.S....T..m.T........TTT.#",
    "#.............................m#",
    "#......m.......................#",
    "#..............M......SSS......#",
    "#..............M.......m.......#",
    "################################",
]
WALLS = {"#": 1, "M": 2, "T": 3, "S": 4}
# The demo's tour: places it walks to in turn (and back to the first). The way between two is
# found on the grid and then cut into straight lines that stay 0.3 cells off the walls.
TOUR = [(3, 5), (12, 2), (28, 2), (29, 11), (24, 8), (20, 12), (29, 20), (16, 20), (16, 18),
        (8, 15), (3, 20), (2, 10)]


def walk(m):
    """The demo's waypoints (cells), from TOUR."""
    from collections import deque

    def free(x, y):
        return 0 <= x < 32 and 0 <= y < 24 and m[int(y) * 32 + int(x)] == 0

    def clear(a, b):
        for k in range(101):
            t = k / 100
            x, y = a[0] + 0.5 + (b[0] - a[0]) * t, a[1] + 0.5 + (b[1] - a[1]) * t
            for ox in (-0.3, 0.3):
                for oy in (-0.3, 0.3):
                    if not free(x + ox, y + oy):
                        return False
        return True

    def bfs(a, b):
        prev = {a: None}
        q = deque([a])
        while q:
            c = q.popleft()
            if c == b:
                break
            for d in ((1, 0), (-1, 0), (0, 1), (0, -1)):
                n = (c[0] + d[0], c[1] + d[1])
                if n not in prev and free(*n):
                    prev[n] = c
                    q.append(n)
        out, c = [], b
        while c is not None:
            out.append(c)
            c = prev[c]
        return out[::-1]

    way = [TOUR[0]]
    for a, b in zip(TOUR, TOUR[1:] + TOUR[:1]):
        cells, i = bfs(a, b), 0          # each leg on its own, so every place is visited
        while i < len(cells) - 1:
            j = i + 1
            while j + 1 < len(cells) and clear(cells[i], cells[j + 1]):
                j += 1
            way.append(cells[j])
            i = j
    return way


def level():
    assert len(LEVEL) == 24 and all(len(r) == 32 for r in LEVEL)
    m = bytearray(32 * 24)
    start, monsters = None, []
    for y, row in enumerate(LEVEL):
        for x, ch in enumerate(row):
            m[y * 32 + x] = WALLS.get(ch, 0)
            if ch == "P":
                start = (x, y)
            elif ch == "m":
                monsters.append((x, y))
            if x in (0, 31) or y in (0, 23):
                assert ch in WALLS, f"the edge at {x},{y} must be a wall"

    PATH = walk(m)
    assert len(PATH) <= 60
    assert len(monsters) <= 16
    mon = bytearray([len(monsters)])
    for x, y in monsters:
        mon += (x * 256 + 128).to_bytes(2, "little") + (y * 256 + 128).to_bytes(2, "little")
    path = bytearray([len(PATH)])
    for x, y in PATH:
        path += (x * 256 + 128).to_bytes(2, "little") + (y * 256 + 128).to_bytes(2, "little")
    st = (start[0] * 256 + 128).to_bytes(2, "little") + (start[1] * 256 + 128).to_bytes(2, "little")
    return bytes(m), bytes(mon), bytes(path), st


def files():
    rnd = random.Random(1234)
    pal = palette()
    walls = b"".join(column_words(f(rnd)) for f in (tex_brick, tex_metal, tex_tech, tex_stone))
    g = gun_pixels()
    gun = b"".join(pattern(g, ox, oy) for oy in (0, 16) for ox in (0, 16)) + pattern(flash_pixels(), 0, 0)
    ang, cosc = column_tables()
    m, mon, path, st = level()
    return {
        "pal.bin": b"".join(v.to_bytes(2, "little") for v in pal),
        "pal_hurt.bin": b"".join(v.to_bytes(2, "little") for v in palette(hurt=True)),
        "walls.bin": walls,
        "drone.bin": drone(0) + drone(1) + drone(2),
        "gun.bin": gun,
        "recip.bin": recip(),
        "colang.bin": bytes(ang),
        "coscorr.bin": bytes(cosc),
        "rows.bin": rows(),
        "map.bin": m,
        "monsters.bin": mon,
        "path.bin": path,
        "start.bin": st,
    }


def main():
    check = "--check" in sys.argv[1:]
    ok = True
    for name, data in files().items():
        path = OUT / name
        if check:
            if not path.exists() or path.read_bytes() != data:
                print(f"{path.relative_to(ROOT)}: OUT OF DATE, run tools/gen_bunker.py")
                ok = False
        else:
            OUT.mkdir(parents=True, exist_ok=True)
            path.write_bytes(data)
    if not check:
        print(f"wrote {OUT.relative_to(ROOT)}/ ({len(files())} files)")
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
