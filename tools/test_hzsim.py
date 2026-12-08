#!/usr/bin/env python3
"""Tests for hzsim, the HALTZ simulator (tools/hzsim), run headless (-H).

    python3 tools/test_hzsim.py [path/to/hzsim]     (default: build-sim/hzsim)

The example programs are assembled with hzasm.py, run in the simulator with typed keys and
console keys, and the saved screens are checked: text where the program printed it, the
sprite where PLAY puts it, the monitor's rows when the program is halted. This runs the
firmware's VM task, system calls, console and drawing calls with the GPU's renderer.
Standard library only. Takes about 15 seconds (the simulator runs in real time).
"""
import pathlib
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
        for name in ("hello", "echo", "spin", "play"):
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

        print("Errors: a file that isn't a program image")
        bad = tmp / "bad.hzp"
        bad.write_bytes(b"HZ" + bytes(40))
        code, out = run(sim, [str(bad)], "")
        check(code == 1 and "not a program image" in out, f"bad image ({code})\n{out}")

    print("PASS" if fails == 0 else f"{fails} failed")
    return 1 if fails else 0


if __name__ == "__main__":
    sys.exit(main())
