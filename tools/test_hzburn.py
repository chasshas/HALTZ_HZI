#!/usr/bin/env python3
"""Tests for tools/hzburn.py without a board.

1. The image checks (good, damaged, too big, not an image).
2. The burn line, decoded by the S3's own receiver (firmware/cpu-s3/src/burn_rx.c, built here
   with cc into a small program), gives back the image byte for byte.
3. The serial path on a pseudo-terminal: a fake S3 reads the line and answers "burn: OK";
   the tool must send the whole line and return that answer.

    python3 tools/test_hzburn.py
Standard library only (and a C compiler for step 2).
"""
import os
import pathlib
import pty
import subprocess
import sys
import tempfile
import threading

ROOT = pathlib.Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / "tools"))
import hzasm  # noqa: E402
import hzburn  # noqa: E402

fails = 0


def check(cond, what):
    global fails
    print(("PASS " if cond else "FAIL ") + what)
    fails += 0 if cond else 1


def image(body, title="TEST"):
    return hzasm.make_header(0, title, body) + body


RX_MAIN = r"""
#include <stdio.h>
#include "burn_rx.h"
int main(void) {
    static burn_rx_t r;
    burn_rx_init(&r);
    int c, res = BURN_RX_IGNORED;
    while ((c = getchar()) != EOF && res != BURN_RX_DONE && res != BURN_RX_ERROR) {
        res = burn_rx_feed(&r, c);
    }
    if (res != BURN_RX_DONE) { return 1; }
    fwrite(r.image, 1, r.len, stdout);
    return 0;
}
"""


def test_checks():
    body = bytes(range(200))
    good = image(body)
    check(hzburn.check_image(good) == "TEST", "a good image passes")
    for name, data in (("damaged", good[:40] + bytes([good[40] ^ 1]) + good[41:]),
                       ("too big", image(bytes(625))),
                       ("not an image", b"\0" * 64),
                       ("truncated", good[:-1])):
        try:
            hzburn.check_image(data)
            check(False, f"{name} is refused")
        except hzburn.BurnError:
            check(True, f"{name} is refused")


def test_receiver():
    src = ROOT / "firmware" / "cpu-s3" / "src"
    inc = ROOT / "shared" / "haltz_proto"
    with tempfile.TemporaryDirectory() as d:
        main_c = pathlib.Path(d) / "rx_main.c"
        main_c.write_text(RX_MAIN)
        exe = pathlib.Path(d) / "rx"
        cmd = ["cc", "-std=c11", "-I", str(src), "-I", str(inc / "include"), str(main_c),
               str(src / "burn_rx.c"), str(inc / "src" / "cart.c"), str(inc / "src" / "crc16.c"),
               "-o", str(exe)]
        r = subprocess.run(cmd, capture_output=True, text=True)
        if r.returncode != 0:
            check(False, "the S3 receiver builds on the PC: " + r.stderr[-300:])
            return
        for n in (0, 1, 333, 624):
            data = image(bytes((i * 13 + n) & 255 for i in range(n)), f"N{n}")
            out = subprocess.run([str(exe)], input=hzburn.burn_line(data).encode(),
                                 capture_output=True)
            check(out.returncode == 0 and out.stdout == data,
                  f"the S3 receiver decodes a {n}-byte body exactly")


def test_serial():
    data = image(bytes(range(100)), "PTY")
    line = hzburn.burn_line(data)
    master, slave = pty.openpty()
    got = bytearray()

    def fake_s3():
        while not got.endswith(b"\n"):
            got.extend(os.read(master, 4096))
        os.write(master, b"some log line\r\nburn: OK \"PTY\", 100 bytes, card DE AD BE EF\r\n")

    t = threading.Thread(target=fake_s3, daemon=True)
    t.start()
    answer = hzburn.burn(os.ttyname(slave), line, timeout=5.0)
    t.join(2)
    check(bytes(got).decode() == line, "the whole line reaches the S3")
    check(answer.startswith("burn: OK") and "DE AD BE EF" in answer, f"the answer: {answer!r}")
    os.close(master)
    os.close(slave)


def main():
    test_checks()
    test_receiver()
    test_serial()
    print(f"\n{fails} failed")
    return 1 if fails else 0


if __name__ == "__main__":
    sys.exit(main())
