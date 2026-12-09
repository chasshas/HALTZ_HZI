#!/usr/bin/env python3
"""Makes the video that SHADOW (tools/vm-examples/shadow.s) plays: black and white frames, each
stored as the changes from the frame before. The video is attached to the program image
(.attach, docs/vm-v1.md section 7), so it can be far larger than the VM's 64 KB: SHADOW reads it
frame by frame with SYS DATA_READ.

    python3 tools/gen_video.py                        the built-in clip (drawn here, original)
    python3 tools/gen_video.py --video FILE [options] any video, through ffmpeg
        --fps N        frames a second (default 15)
        --size WxH     picture size in cells (default 160x120, shown at 2 x 2 pixels)
        --threshold N  grey level 0-255 that counts as white (default 128)
        --invert       swap black and white
        --start S --length S   a part of the video (seconds)
        --notes FILE   a tune to play along: text, "tick_ms" on the first line, then
                       "note ticks" pairs (MIDI notes, 0 = rest), up to 255 notes
    -o FILE (default tools/vm-examples/shadow/clip.hzv), --check (built-in clip only)

A shadow-art music video like the well-known one can be converted with --video; its pictures
and music belong to their makers, so only use it where you are allowed to. Nothing of it is in
this repository: the built-in clip is made by the code below.

Stream (little-endian):
  header (16 bytes): "HZV1", u16 width, u16 height, u16 ms a frame, u16 frames, u8 scale,
      u8 tick_ms of the tune, u8 notes, u8 0; then the notes (note, ticks)
  each frame: u16 n, then n bytes: rows that changed, each
      u8 y, then segments: u8 x (0xFF ends the row), u8 c | k << 1 (c: colour of the first
      run, 1 = white; k runs), k u8 run lengths, the colours taking turns; u8 0xFF ends the frame
Frame 0 is drawn over an all-black picture.
Standard library only (ffmpeg for --video).
"""
import argparse
import math
import pathlib
import subprocess
import sys

ROOT = pathlib.Path(__file__).resolve().parent.parent
OUT = ROOT / "tools" / "vm-examples" / "shadow" / "clip.hzv"
FRAME_MAX = 24000            # SHADOW's frame buffer
sys.path.insert(0, str(ROOT / "tools"))


# ---- encoding ------------------------------------------------------------------------------

def encode_row(y, old, new):
    """The segments that make row old into row new (b"" if they are the same)."""
    w = len(new)
    changed = [x for x in range(w) if old[x] != new[x]]
    if not changed:
        return b""
    groups, start, last = [], changed[0], changed[0]
    for x in changed[1:]:
        if x - last > 4:          # gaps of a few unchanged pixels are cheaper drawn again
            groups.append((start, last))
            start = x
        last = x
    groups.append((start, last))
    out = bytearray([y])
    for a, b in groups:
        runs, c0 = [], new[a]
        x = a
        while x <= b:
            c, n = new[x], 0
            while x <= b and new[x] == c and n < 255:
                x += 1
                n += 1
            runs.append(n)
            if x <= b and new[x] == c:   # a run of more than 255: a 0 of the other colour
                runs.append(0)
        while len(runs) > 127:
            out += bytes([a, c0 | 127 << 1]) + bytes(runs[:127])
            a += sum(runs[:127])
            c0 = c0 ^ (127 & 1)
            runs = runs[127:]
        out += bytes([a, c0 | len(runs) << 1]) + bytes(runs)
    out.append(0xFF)
    return bytes(out)


def encode(frames, w, h, ms, scale=2, notes=None, tick=100):
    notes = notes or []
    if len(notes) > 255:
        raise SystemExit("gen_video: at most 255 notes")
    head = b"HZV1" + w.to_bytes(2, "little") + h.to_bytes(2, "little") + ms.to_bytes(2, "little")
    head += len(frames).to_bytes(2, "little") + bytes([scale, tick, len(notes), 0])
    head += b"".join(bytes(p) for p in notes)
    body = bytearray()
    prev = [bytes(w)] * h
    for i, f in enumerate(frames):
        fr = bytearray()
        for y in range(h):
            fr += encode_row(y, prev[y], f[y])
        fr.append(0xFF)
        if len(fr) > FRAME_MAX:
            raise SystemExit(f"gen_video: frame {i} needs {len(fr)} bytes (more than {FRAME_MAX})")
        body += len(fr).to_bytes(2, "little") + fr
        prev = f
    return bytes(head + body)


# ---- the built-in clip: a canvas and a few scenes ------------------------------------------

W, H, FPS = 160, 120, 15


class Canvas:
    def __init__(self, c=1):
        self.p = [bytearray([c]) * W for _ in range(H)]

    def rows(self):
        return [bytes(r) for r in self.p]

    def rect(self, x0, y0, x1, y1, c):
        for y in range(max(0, int(y0)), min(H, int(y1))):
            r = self.p[y]
            for x in range(max(0, int(x0)), min(W, int(x1))):
                r[x] = c

    def circle(self, cx, cy, rad, c):
        for y in range(max(0, int(cy - rad)), min(H, int(cy + rad) + 1)):
            d = rad * rad - (y + 0.5 - cy) ** 2
            if d < 0:
                continue
            s = math.sqrt(d)
            self.rect(cx - s, y, cx + s, y + 1, c)

    def ellipse(self, cx, cy, rx, ry, c):
        for y in range(max(0, int(cy - ry)), min(H, int(cy + ry) + 1)):
            t = 1 - ((y + 0.5 - cy) / ry) ** 2
            if t < 0:
                continue
            s = rx * math.sqrt(t)
            self.rect(cx - s, y, cx + s, y + 1, c)

    def poly(self, pts, c):
        ys = [p[1] for p in pts]
        for y in range(max(0, int(min(ys))), min(H, int(max(ys)) + 1)):
            yc = y + 0.5
            xs = []
            for (x0, y0), (x1, y1) in zip(pts, pts[1:] + pts[:1]):
                if (y0 <= yc < y1) or (y1 <= yc < y0):
                    xs.append(x0 + (yc - y0) * (x1 - x0) / (y1 - y0))
            xs.sort()
            for a, b in zip(xs[::2], xs[1::2]):
                self.rect(round(a), y, round(b), y + 1, c)

    def text(self, s, x, y, size, c):
        from gen_gpu_tables import parse_font
        glyphs = Canvas._font or parse_font(ROOT / "shared/haltz_proto/assets/font8x8.txt")[0]
        Canvas._font = glyphs
        for k, ch in enumerate(s):
            g = glyphs[ord(ch)]
            for gy in range(8):
                for gx in range(8):
                    if g[gy] & (0x80 >> gx):
                        self.rect(x + (k * 6 + gx - 1) * size, y + gy * size,
                                  x + (k * 6 + gx) * size, y + (gy + 1) * size, c)
    _font = None


def ease(t):
    t = max(0.0, min(1.0, t))
    return t * t * (3 - 2 * t)


def scene_iris(t):
    """0-3 s: a white circle opens out of the black."""
    cv = Canvas(0)
    cv.circle(80, 60, ease(t / 3) * 110, 1)
    return cv


def scene_ball(t):
    """3-11 s: a ball bounces along the ground and leaves its shadow; a hill rolls by."""
    cv = Canvas(1)
    cv.rect(0, 96, W, H, 0)
    for k in range(4):
        hx = (k * 70 - t * 18) % 280 - 60
        cv.ellipse(hx, 98, 40, 14, 0)
    ph = (t * 1.4) % 1.0
    hgt = 4 * ph * (1 - ph)
    x = 20 + (t * 16) % 130
    y = 92 - hgt * 60
    squash = 1.0 + max(0.0, 0.15 - hgt) * 2.5
    cv.ellipse(x, y - 10 / squash + 10, 10 * squash, 10 / squash, 0)
    return cv


def scene_letters(t):
    """11-19 s: big letters H Z I + come in one by one, then shake into falling blocks."""
    cv = Canvas(1)
    word = "HZI+"
    for k, ch in enumerate(word):
        tk = t - k * 0.8
        if tk < 0:
            continue
        x = 16 + k * 34
        y = 30 - (1 - ease(tk / 0.8)) * 90
        if t > 6:
            fall = (t - 6) ** 2 * 40 * (1 + 0.3 * k)
            y += fall
        cv.text(ch, x, y, 6, 0)
    return cv


def scene_cube(t):
    """19-29 s: a spinning cube, drawn as its shadow, grows into a ring of cubes."""
    cv = Canvas(1)
    n = 1 if t < 4 else 1 + int(min(5, (t - 4) * 1.2))
    for i in range(n):
        a = t * 0.9 + i * 2.0
        rad = 0 if n == 1 else 38
        ccx = 80 + rad * math.cos(i * 6.283 / n + t * 0.5)
        ccy = 60 + rad * 0.6 * math.sin(i * 6.283 / n + t * 0.5)
        s = 26 if n == 1 else 14
        verts = []
        for vx in (-1, 1):
            for vy in (-1, 1):
                for vz in (-1, 1):
                    x, y, z = vx, vy, vz
                    x, z = x * math.cos(a) - z * math.sin(a), x * math.sin(a) + z * math.cos(a)
                    y, z = y * math.cos(a * 0.7) - z * math.sin(a * 0.7), y * math.sin(a * 0.7) + z * math.cos(a * 0.7)
                    f = 4 / (z + 5)
                    verts.append((ccx + x * s * f, ccy + y * s * f))
        faces = [(0, 1, 3, 2), (4, 5, 7, 6), (0, 1, 5, 4), (2, 3, 7, 6), (0, 2, 6, 4), (1, 3, 7, 5)]
        for f in faces:
            cv.poly([verts[k] for k in f], 0)
    return cv


def scene_blobs(t):
    """29-39 s: blobs of ink meet and part (metaballs)."""
    cv = Canvas(1)
    balls = []
    for k in range(5):
        balls.append((80 + 50 * math.sin(t * (0.5 + 0.13 * k) + k * 1.3),
                      60 + 35 * math.cos(t * (0.4 + 0.17 * k) + k * 2.1),
                      150 + 60 * k))
    for y in range(0, H):
        r = cv.p[y]
        for x in range(0, W):
            v = 0.0
            for bx, by, w in balls:
                v += w / ((x - bx) ** 2 + (y - by) ** 2 + 1)
            if v > 1.0:
                r[x] = 0
    return cv


def scene_city(t):
    """39-50 s: night city: buildings slide by, a moon, a train on a bridge."""
    cv = Canvas(1)
    cv.circle(124, 26, 14, 0)
    cv.circle(130, 22, 12, 1)
    seed = 7
    x = -((t * 20) % 40)
    k = 0
    while x < W:
        seed = (seed * 1103515245 + 12345) & 0x7FFFFFFF
        bw = 14 + seed % 18
        bh = 30 + (seed >> 8) % 50
        cv.rect(x, H - bh, x + bw - 2, H, 0)
        for wy in range(H - bh + 4, H - 6, 6):
            for wx in range(int(x) + 3, int(x + bw - 4), 5):
                if ((wx * 7 + wy * 13 + k) >> 2) % 3 == 0:
                    cv.rect(wx, wy, wx + 2, wy + 3, 1)
        x += bw
        k += 1
    cv.rect(0, 80, W, 83, 0)
    for px in range(0, W, 16):
        cv.rect(px, 83, px + 3, 90, 0)
    tx = (t - 2) * 45 - 120
    for car in range(5):
        cx = tx - car * 30
        cv.rect(cx, 66, cx + 26, 79, 0)
        for wx in range(4, 24, 7):
            cv.rect(cx + wx, 69, cx + wx + 4, 73, 1)
    return cv


def scene_end(t):
    """50-54 s: THE END, then the iris closes."""
    cv = Canvas(0)
    cv.circle(80, 60, (1 - ease((t - 2) / 2)) * 110, 1)
    cv.text("THE END", 80 - 7 * 6 * 2 // 2 - 2, 52, 2, 0)
    return cv


SCENES = [(3, scene_iris), (8, scene_ball), (8, scene_letters), (10, scene_cube),
          (10, scene_blobs), (11, scene_city), (4, scene_end)]

# An original tune for the clip, in D minor, 150 ms ticks.
TUNE_TICK = 150
TUNE = [(62, 4), (65, 2), (69, 2), (67, 4), (65, 2), (64, 2), (62, 4), (57, 4), (62, 8),
        (65, 4), (69, 2), (72, 2), (70, 4), (69, 2), (67, 2), (69, 8), (0, 8),
        (74, 4), (72, 2), (70, 2), (69, 4), (67, 2), (65, 2), (67, 4), (69, 4), (62, 8),
        (65, 2), (67, 2), (69, 2), (70, 2), (72, 4), (70, 2), (69, 2), (67, 4), (65, 4), (64, 8),
        (62, 4), (65, 2), (69, 2), (74, 4), (72, 2), (70, 2), (69, 4), (65, 4), (62, 8), (0, 8),
        (57, 2), (62, 2), (65, 2), (69, 2), (74, 6), (72, 2), (70, 4), (69, 4), (67, 8),
        (65, 2), (64, 2), (62, 2), (64, 2), (65, 4), (67, 4), (69, 8), (62, 16)]


def builtin_clip():
    frames = []
    for length, fn in SCENES:
        for i in range(length * FPS):
            frames.append(fn(i / FPS).rows())
    return frames


# ---- any video, through ffmpeg -------------------------------------------------------------

def from_video(a, w, h):
    cmd = ["ffmpeg", "-v", "error"]
    if a.start:
        cmd += ["-ss", str(a.start)]
    cmd += ["-i", a.video]
    if a.length:
        cmd += ["-t", str(a.length)]
    cmd += ["-vf", f"fps={a.fps},scale={w}:{h}:flags=area,format=gray", "-f", "rawvideo", "-"]
    raw = subprocess.run(cmd, capture_output=True, check=True).stdout
    frames = []
    for k in range(len(raw) // (w * h)):
        f = raw[k * w * h:(k + 1) * w * h]
        rows = []
        for y in range(h):
            r = bytes((1 if v >= a.threshold else 0) ^ a.invert for v in f[y * w:(y + 1) * w])
            rows.append(r)
        frames.append(rows)
    return frames


def read_notes(path):
    lines = [ln.split("#")[0].strip() for ln in pathlib.Path(path).read_text().splitlines()]
    lines = [ln for ln in lines if ln]
    tick = int(lines[0])
    notes = []
    for ln in lines[1:]:
        n, k = (int(v) for v in ln.split())
        notes.append((n, k))
    return tick, notes


def main():
    p = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    p.add_argument("--video")
    p.add_argument("--fps", type=int, default=15)
    p.add_argument("--size", default="160x120")
    p.add_argument("--threshold", type=int, default=128)
    p.add_argument("--invert", action="store_const", const=1, default=0)
    p.add_argument("--start", type=float)
    p.add_argument("--length", type=float)
    p.add_argument("--notes")
    p.add_argument("-o", "--output", default=str(OUT))
    p.add_argument("--check", action="store_true")
    a = p.parse_args()
    out = pathlib.Path(a.output)
    if a.video:
        w, h = (int(v) for v in a.size.lower().split("x"))
        scale = max(1, min(320 // w, 240 // h))
        frames = from_video(a, w, h)
        tick, notes = read_notes(a.notes) if a.notes else (100, [])
        data = encode(frames, w, h, round(1000 / a.fps), scale, notes, tick)
    else:
        data = encode(builtin_clip(), W, H, round(1000 / FPS), 2, TUNE, TUNE_TICK)
    if a.check:
        ok = out.exists() and out.read_bytes() == data
        print(f"{out}: {'up to date' if ok else 'OUT OF DATE, run tools/gen_video.py'}")
        return 0 if ok else 1
    out.parent.mkdir(parents=True, exist_ok=True)
    out.write_bytes(data)
    n = int.from_bytes(data[10:12], "little")
    print(f"wrote {out} ({n} frames, {len(data)} bytes)")
    return 0


if __name__ == "__main__":
    sys.exit(main())
