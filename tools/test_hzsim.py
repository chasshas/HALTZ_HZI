#!/usr/bin/env python3
"""Tests for hzsim, the HALTZ simulator (tools/hzsim), run headless (-H).

    python3 tools/test_hzsim.py [path/to/hzsim]     (default: build-sim/hzsim)

The example programs are assembled with hzasm.py, run in the simulator with typed keys and
console keys, and the saved screens are checked: text where the program printed it, the
sprite where PLAY puts it, the monitor's rows when the program is halted. This runs the
firmware's VM task, system calls, console and drawing calls with the GPU's renderer.
Standard library only. Takes about 40 seconds (the simulator runs in real time).
"""
import pathlib
import re
import subprocess
import sys
import tempfile
import zlib

ROOT = pathlib.Path(__file__).resolve().parent.parent
EXAMPLES = ROOT / "tools" / "vm-examples"
W, H = 320, 240

fails = 0


def check(cond, what):
    global fails
    if not cond:
        fails += 1
        print(f"  FAIL {what}")


def read_png(path):
    """The RGB rows of a PNG that hzsim wrote (8-bit RGB, filter 0)."""
    data = path.read_bytes()
    assert data[:8] == b"\x89PNG\r\n\x1a\n"
    pos, idat = 8, b""
    while pos < len(data):
        n = int.from_bytes(data[pos:pos + 4], "big")
        kind = data[pos + 4:pos + 8]
        if kind == b"IDAT":
            idat += data[pos + 8:pos + 8 + n]
        pos += 12 + n
    raw = zlib.decompress(idat)
    row = 1 + W * 3
    return [raw[y * row + 1:(y + 1) * row] for y in range(H)]


def lit(rows, x0, y0, x1, y1):
    """Pixels in the rectangle that are not black."""
    n = 0
    for y in range(y0, y1):
        r = rows[y]
        for x in range(x0, x1):
            if r[3 * x] or r[3 * x + 1] or r[3 * x + 2]:
                n += 1
    return n


def text_row_lit(rows, row, cols=40):
    return lit(rows, 0, row * 8, cols * 8, row * 8 + 8)


def run(sim, args, stdin=None, timeout=30):
    p = subprocess.run([str(sim), "-H", *args], input=stdin, capture_output=True, text=True,
                       timeout=timeout)
    return p.returncode, p.stdout + p.stderr


def main():
    sim = pathlib.Path(sys.argv[1]) if len(sys.argv) > 1 else ROOT / "build-sim" / "hzsim"
    if not sim.exists():
        print(f"no {sim}: build it first (cmake -S tools/hzsim -B build-sim, then cmake --build build-sim)")
        return 1
    with tempfile.TemporaryDirectory() as tmp:
        tmp = pathlib.Path(tmp)
        images = {}
        for name in ("hello", "echo", "spin", "play", "visitors", "busdemo", "sort", "mandel",
                     "life", "snake", "piano", "scope", "stars", "banner", "racer", "maze3d",
                     "meteor", "blocks", "bunker", "shadow", "voxel", "plasma", "fire", "matrix",
                     "spiro", "firework", "mazegen", "hanoi", "bits", "bricks", "cave",
                     "jukebox"):
            out = tmp / f"{name}.hzp"
            subprocess.run([sys.executable, str(ROOT / "tools" / "hzasm.py"),
                            str(EXAMPLES / f"{name}.s"), "-o", str(out)], check=True,
                           capture_output=True)
            images[name] = out

        print("HELLO: runs to EXIT, its output reaches the screen")
        shot = tmp / "hello.png"
        code, out = run(sim, ["-f", "300", "-o", str(shot), str(images["hello"])], "")
        check(code == 0, f"exit status {code}, want 0\n{out}")
        check("HELLO ended (EXIT 0)" in out, "vm_task's end line")
        rows = read_png(shot)
        for r in range(4):  # greeting, 1..10, SUM 55, 7! = 5040
            check(text_row_lit(rows, r) > 50, f"text on row {r}")
        check(text_row_lit(rows, 6) == 0, "nothing below the output")

        print("ECHO: typed keys arrive through io_keys and the VM key queue")
        shot = tmp / "echo.png"
        code, out = run(sim, ["-f", "600", "-k", "hi there\n", "-o", str(shot),
                              str(images["echo"])], "")
        check(code == 0, f"exit status {code}, want 0\n{out}")
        rows = read_png(shot)
        check(text_row_lit(rows, 0) > 0 and text_row_lit(rows, 1) > 0, "prompt and echo")

        print("PLAY: sprite, keys (with Shift), Esc ends it")
        shot = tmp / "play.png"
        code, out = run(sim, ["-f", "200", "-k", "Hi", "-o", str(shot), str(images["play"])], "")
        check(code == 4, f"exit status {code}, want 4 (still running at -f)\n{out}")
        rows = read_png(shot)
        check(lit(rows, 150, 110, 170, 130) > 100, "the ball in the middle of the screen")
        check(text_row_lit(rows, 7, 2) > 0, "typed text on row 7")
        code, out = run(sim, ["-f", "600", "-k", "ab\033", str(images["play"])], "")
        check(code == 0 and "PLAY ended (EXIT 0)" in out, f"Esc ends PLAY ({code})\n{out}")

        print("SPIN: halted from the USB console, monitor shows, single step")
        shot = tmp / "spin.png"
        # stdin is read at once: the keys wait in the pipe until the program runs, so send
        # them through a shell with pauses.
        p = subprocess.run(
            f"(sleep 1; printf h; sleep 0.5; printf n; sleep 1) | "
            f"'{sim}' -H -f 150 -o '{shot}' '{images['spin']}'",
            shell=True, capture_output=True, text=True, timeout=30)
        out = p.stdout + p.stderr
        check(p.returncode == 4, f"exit status {p.returncode}, want 4\n{out}")
        check("HALTED by console" in out, "monitor dump on the console")
        rows = read_png(shot)
        for r in range(24, 30):
            check(text_row_lit(rows, r) > 50, f"monitor row {r}")

        print("Launcher (launcher.c): the list, and a number key starts a program")
        shot = tmp / "launcher.png"
        code, out = run(sim, ["-f", "60", "-o", str(shot)], "")
        check(code == 0, f"exit status {code}, want 0\n{out}")
        rows = read_png(shot)
        check(text_row_lit(rows, 1) > 50, "heading on row 1")
        check(text_row_lit(rows, 3) > 50, "prompt on row 3")
        check(lit(rows, 8, 40, 312, 48) > 2000, "the chosen program's row drawn inverted")
        check(text_row_lit(rows, 6) > 50 and text_row_lit(rows, 7) > 50,
              "description under the title, the next title under it (two rows each: pages)")
        check(lit(rows, 200, 24, 312, 32) > 50, "page 1/2 on the prompt row")
        code, out = run(sim, ["-f", "200", "-k", "1"], "")
        check(code == 0 and "HELLO ended (EXIT 0)" in out, f"key 1 runs HELLO ({code})\n{out}")
        code, out = run(sim, ["-f", "200", "-k", "\n"], "")
        check(code == 0 and "HELLO ended (EXIT 0)" in out, f"Enter runs the chosen one, the first ({code})\n{out}")
        code, out = run(sim, ["-f", "120", "-k", "\0341"], "")
        check("SNAKE started" in out, f"right turns the page, 1 is its first program\n{out}")
        code, out = run(sim, ["-f", "120", "-k", "\036\n"], "")
        check("JUKEBOX started" in out, f"up from the first program: the last one\n{out}")

        print("VISITORS: the save area lives on between runs (-s file, flash on the board)")
        saves = tmp / "saves.bin"
        for n in (1, 2, 3):
            code, out = run(sim, ["-f", "300", "-s", str(saves), str(images["visitors"])], "")
            check(code == 0 and "VISITORS ended (EXIT 0)" in out, f"run {n} ({code})\n{out}")
        data = saves.read_bytes() if saves.exists() else b""
        check(data[:8] == b"VISITORS" and data[16:18] == (3).to_bytes(2, "little"),
              f"count 3 in the save file, got {data[:18]!r}")

        print("CPU knob (HZI+): slow, and paused with the STEP button")
        code, out = run(sim, ["-f", "400", "-c", "100", str(images["hello"])], "")
        m = re.search(r"HELLO ended \(EXIT 0\), (\d+) instructions in (\d+) ms", out)
        check(code == 0 and m is not None, f"HELLO ends at knob 100 ({code})\n{out}")
        if m:  # knob 100: 84 instructions per second
            n, ms = int(m.group(1)), int(m.group(2))
            check(abs(ms - n * 1000 / 84) < 250, f"{n} instructions took {ms} ms, want ~{n * 1000 // 84}")
        p = subprocess.run(
            f"(sleep 1; printf SSSSS; sleep 0.5; printf h; sleep 0.5) | "
            f"'{sim}' -H -f 150 -c 0 '{images['hello']}'",
            shell=True, capture_output=True, text=True, timeout=30)
        out = p.stdout + p.stderr
        check(p.returncode == 4 and "pc 000F" in out, f"five STEPs reach pc 000F\n{out}")

        print("HZI+ keys: HALT (Pause) halts, MENU ends the program and shows the list")
        code, out = run(sim, ["-f", "200", "-k", "3\x0f"], "")
        check("PLAY started" in out and "HALTED by keyboard" in out, f"HALT key\n{out}")
        shot = tmp / "menu.png"
        code, out = run(sim, ["-f", "200", "-k", "3\x0e", "-o", str(shot)], "")
        check(code == 0 and "PLAY ended" in out, f"MENU ends PLAY ({code})\n{out}")
        rows = read_png(shot)
        check(text_row_lit(rows, 1) > 50 and text_row_lit(rows, 3) > 50, "the list is back")

        print("Bluetooth keyboard: Ctrl+Alt+Backspace halts, Ctrl+Alt+Esc is MENU")
        code, out = run(sim, ["-f", "200", "-k", "3\x03"], "")
        check("PLAY started" in out and "HALTED by keyboard" in out, f"Ctrl+Alt+Backspace\n{out}")
        shot = tmp / "menu-combo.png"
        code, out = run(sim, ["-f", "200", "-k", "3\x02", "-o", str(shot)], "")
        check(code == 0 and "PLAY ended" in out, f"Ctrl+Alt+Esc ends PLAY ({code})\n{out}")
        rows = read_png(shot)
        check(text_row_lit(rows, 1) > 50 and text_row_lit(rows, 3) > 50, "the list is back")

        print("Status line (status_line.c): on the list, and over a slowed program only")
        shot = tmp / "status.png"
        code, out = run(sim, ["-f", "150", "-o", str(shot)], "")
        rows = read_png(shot)
        check(text_row_lit(rows, 29) > 1000, "status row at the bottom of the list")
        shot = tmp / "status-slow.png"
        code, out = run(sim, ["-f", "200", "-c", "150", "-o", str(shot), str(images["play"])], "")
        rows = read_png(shot)
        check(text_row_lit(rows, 29) > 1000, "status row over PLAY at CPU knob 150")
        shot = tmp / "status-full.png"
        code, out = run(sim, ["-f", "200", "-o", str(shot), str(images["play"])], "")
        rows = read_png(shot)
        check(text_row_lit(rows, 29) == 0, "no status row over PLAY at full speed")

        print("Attract mode: the demos take turns, any key brings the list back")
        code, out = run(sim, ["-f", "450", "-a", "1:2"], "")
        turns = re.findall(r"attract mode, (\w+)", out)
        check(turns[:3] == ["RACER", "BLOCKS", "BUNKER"], f"demos in turn: {turns}\n{out}")
        shot = tmp / "attract-key.png"
        code, out = run(sim, ["-f", "290", "-a", "2:30", "-k", "\x01\x01\x01x", "-o", str(shot)], "")
        check("attract mode, RACER" in out and "attract mode ended" in out
              and "RACER ended" in out, f"a key ends attract mode\n{out}")
        rows = read_png(shot)
        check(text_row_lit(rows, 1) > 50 and text_row_lit(rows, 3) > 50, "the list is back")
        check(out.count("attract mode, ") == 1, f"the key isn't passed on, idle starts again\n{out}")

        print("BUSDEMO: one character per key")
        shot = tmp / "busdemo.png"
        code, out = run(sim, ["-f", "200", "-k", "6\x01hi", "-o", str(shot)], "")
        check("BUSDEMO started" in out, f"key 6 starts BUSDEMO\n{out}")
        rows = read_png(shot)
        check(text_row_lit(rows, 0) > 50 and text_row_lit(rows, 7, 2) > 0, "heading and typed text")

        print("Bus knob (sim_bus.c): frames take their time on the wires below FAST")
        for knob, drawn in (("255", True), ("130", True), ("112", False)):
            shot = tmp / f"bus{knob}.png"
            code, out = run(sim, ["-f", "150", "-b", knob, "-o", str(shot), str(images["busdemo"])], "")
            rows = read_png(shot)
            check((text_row_lit(rows, 0) > 50) == drawn,
                  f"bus knob {knob}: heading {'drawn' if drawn else 'still on the wire'} after 2.5 s")
            if knob == "130":
                check(text_row_lit(rows, 29) > 1000, "status line while the bus is slow")

        print("The show programs: each draws what it should")
        shot = tmp / "sort.png"
        code, out = run(sim, ["-f", "120", "-o", str(shot), str(images["sort"])], "")
        check(code == 4, f"SORT still running ({code})\n{out}")
        rows = read_png(shot)
        check(text_row_lit(rows, 1) > 50 and text_row_lit(rows, 2) > 50, "SORT: method and counters")
        check(lit(rows, 0, 180, 320, 232) > 10000, "SORT: the bars")
        shot = tmp / "mandel.png"
        code, out = run(sim, ["-f", "300", "-o", str(shot), str(images["mandel"])], "")
        rows = read_png(shot)
        check(lit(rows, 0, 0, 40, 40) == 1600, "MANDEL: the outside is coloured")
        check(lit(rows, 200, 110, 220, 130) == 0, "MANDEL: the inside of the set is black")
        check(text_row_lit(rows, 29) > 50, "MANDEL: the view's name")
        shot = tmp / "life.png"
        code, out = run(sim, ["-f", "60", "-o", str(shot), str(images["life"])], "")
        rows = read_png(shot)
        check(text_row_lit(rows, 0) > 50 and lit(rows, 0, 10, 320, 240) > 1000, "LIFE: cells")
        shot = tmp / "snake.png"
        code, out = run(sim, ["-f", "240", "-k", "s", "-o", str(shot), str(images["snake"])], "")
        rows = read_png(shot)
        check(lit(rows, 0, 16, 16, 240) > 3000, "SNAKE: the wall")
        check(text_row_lit(rows, 15, 30) > 50, "SNAKE: down into the wall, GAME OVER")
        shot = tmp / "piano.png"
        code, out = run(sim, ["-f", "45", "-m", "-k", "1", "-o", str(shot), str(images["piano"])], "")
        rows = read_png(shot)
        r = rows[200]
        check(r[3 * 15] > 200 and r[3 * 15 + 1] > 200 and r[3 * 15 + 2] < 100, "PIANO: key 1 lights C4")
        check(text_row_lit(rows, 9) > 50, "PIANO: the note's name")
        shot = tmp / "scope.png"
        code, out = run(sim, ["-f", "60", "-k", "a", "-o", str(shot), str(images["scope"])], "")
        rows = read_png(shot)
        check(text_row_lit(rows, 29) > 200, "SCOPE: the key's usage on the bottom row")
        check(lit(rows, 200, 54, 320, 58) > 60, "SCOPE: the x trace (2 pixels a frame)")
        shot = tmp / "stars.png"
        code, out = run(sim, ["-f", "150", "-o", str(shot), str(images["stars"])], "")
        rows = read_png(shot)
        check(lit(rows, 0, 16, 320, 200) > 100, "STARS: stars")
        check(text_row_lit(rows, 29) > 100, "STARS: frames a second")
        shot = tmp / "banner.png"
        code, out = run(sim, ["-f", "200", "-o", str(shot), str(images["banner"])], "")
        rows = read_png(shot)
        check(lit(rows, 0, 76, 320, 148) > 6000, "BANNER: the dots of the sign")

        print("The 3D games: each plays itself (DEMO) and draws its 3D scene")
        def sky_or_space(rows, x, y):
            return rows[y][3 * x:3 * x + 3]
        shot = tmp / "racer.png"
        code, out = run(sim, ["-f", "200", "-o", str(shot), str(images["racer"])], "")
        check(code == 4, f"RACER still running ({code})\n{out}")
        rows = read_png(shot)
        r, g, b = sky_or_space(rows, 160, 40)
        check(b > 200 and r < 150, f"RACER: blue sky at the top, got {r, g, b}")
        r, g, b = sky_or_space(rows, 10, 200)
        check(max(r, g, b) - min(r, g, b) < 8 and r > 30, f"RACER: grey road at the bottom left, got {r, g, b}")
        check(lit(rows, 130, 140, 190, 165) > 1000, "RACER: the car in the middle")
        check(text_row_lit(rows, 0) > 50 and text_row_lit(rows, 1) > 50, "RACER: score and DEMO")
        shot = tmp / "maze3d.png"
        code, out = run(sim, ["-f", "120", "-o", str(shot), str(images["maze3d"])], "")
        rows = read_png(shot)
        greens = sum(1 for y in range(60, 200, 4) for x in range(0, 190, 4)
                     if rows[y][3 * x + 1] > rows[y][3 * x] + 20)
        check(greens > 200, f"MAZE3D: hedges in view ({greens} green samples)")
        check(lit(rows, 200, 16, 320, 136) > 3000, "MAZE3D: the map")
        code, out = run(sim, ["-f", "150", "-k", "www", "-o", str(shot), str(images["maze3d"])], "")
        rows = read_png(shot)
        check(text_row_lit(rows, 1) > 50, "MAZE3D: the help line after a key (the demo ended)")
        shot = tmp / "meteor.png"
        code, out = run(sim, ["-f", "200", "-o", str(shot), str(images["meteor"])], "")
        rows = read_png(shot)
        check(lit(rows, 0, 40, 320, 240) > 400, "METEOR: the ship, rocks and stars")
        check(text_row_lit(rows, 0) > 50, "METEOR: the score")

        print("Show programs, second set: each one's screen")

        def shot_of(name, frames, keys=None):
            shot = tmp / f"{name}.png"
            args = ["-f", str(frames), "-o", str(shot)] + (["-k", keys] if keys else [])
            code, out = run(sim, args + [str(images[name])], "")
            check(code == 4, f"{name.upper()} still running ({code})\n{out}")
            return read_png(shot)

        def count(rows, x0, y0, x1, y1, test):
            return sum(1 for y in range(y0, y1) for x in range(x0, x1)
                       if test(rows[y][3 * x], rows[y][3 * x + 1], rows[y][3 * x + 2]))

        rows = shot_of("blocks", 600)
        check(text_row_lit(rows, 1) > 30 and text_row_lit(rows, 9) > 30, "BLOCKS: title, DEMO")
        check(lit(rows, 94, 10, 226, 229) > 15000, "BLOCKS: the well")
        rows = shot_of("blocks", 150, "\x01 ")
        check(text_row_lit(rows, 9) > 30, "BLOCKS: a key starts a game (YOUR GAME)")
        rows = shot_of("bunker", 200)
        check(lit(rows, 0, 0, 320, 160) > 40000, "BUNKER: the view")
        check(text_row_lit(rows, 21) > 30 and text_row_lit(rows, 28) > 30, "BUNKER: panel, frames")
        rows = shot_of("shadow", 150)
        white = count(rows, 0, 0, 320, 230, lambda r, g, b: r > 200 and g > 200 and b > 200)
        check(white > 5000 and text_row_lit(rows, 29) > 50, f"SHADOW: frames play ({white})")
        rows = shot_of("voxel", 120)
        check(lit(rows, 0, 0, 320, 200) > 60000, "VOXEL: the landscape")
        rows = shot_of("plasma", 150)
        check(lit(rows, 0, 0, 320, 232) > 70000, "PLASMA: the plasma")
        rows = shot_of("fire", 150)
        red = count(rows, 0, 120, 320, 240, lambda r, g, b: r > 150 and r > b + 50)
        check(red > 5000, f"FIRE: flames ({red})")
        rows = shot_of("matrix", 200)
        green = count(rows, 0, 0, 320, 240, lambda r, g, b: g > 100 and g > r + 40)
        check(green > 500, f"MATRIX: green rain ({green})")
        rows = shot_of("spiro", 300)
        check(lit(rows, 0, 0, 320, 232) > 300, "SPIRO: a curve")
        rows = shot_of("firework", 400)
        check(lit(rows, 0, 10, 320, 190) > 50, "FIREWORK: sparks")
        rows = shot_of("mazegen", 300)
        check(lit(rows, 4, 0, 316, 232) > 40000 and text_row_lit(rows, 29) > 50, "MAZEGEN: maze")
        rows = shot_of("hanoi", 200)
        check(lit(rows, 10, 150, 310, 216) > 3000 and text_row_lit(rows, 1) > 50, "HANOI: discs")
        rows = shot_of("bits", 120, "\t1")
        yellow = count(rows, 13, 56, 43, 86, lambda r, g, b: r > 200 and g > 200 and b < 100)
        check(yellow > 300 and text_row_lit(rows, 16) > 30, "BITS: key 1 lights lamp 128")
        rows = shot_of("bricks", 120)
        check(lit(rows, 16, 48, 304, 108) > 10000, "BRICKS: the wall")
        rows = shot_of("cave", 200)
        check(lit(rows, 0, 12, 320, 240) > 15000 and text_row_lit(rows, 0) > 50, "CAVE: rock")
        rows = shot_of("jukebox", 200, "\x1c")
        check(lit(rows, 0, 40, 320, 220) > 300 and text_row_lit(rows, 3) > 50, "JUKEBOX: a roll")

        print("Errors: a file that isn't a program image")
        bad = tmp / "bad.hzp"
        bad.write_bytes(b"HZ" + bytes(40))
        code, out = run(sim, [str(bad)], "")
        check(code == 1 and "not a program image" in out, f"bad image ({code})\n{out}")

    print("PASS" if fails == 0 else f"{fails} failed")
    return 1 if fails else 0


if __name__ == "__main__":
    sys.exit(main())
