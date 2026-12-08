#!/usr/bin/env python3
"""Writes a HALTZ program image (.hzp) to the card in the S3's cartridge slot.

    python3 tools/hzburn.py prog.hzp -p /dev/cu.usbmodem1301     # burn and wait for the answer
    python3 tools/hzburn.py prog.hzp --line                       # only print the line it sends

The S3 must show its bring-up screen (no program running) with a card in the slot. The tool
checks the image (header, CRC, a body of at most 624 bytes), sends one line on the S3's
console port ("HZB1:" + the image in hex + newline, firmware/cpu-s3/src/burn_rx.h), and waits
up to 20 s for the S3's "burn: " answer. Exit status 0 when the card was written and read
back, 1 otherwise. Close any serial monitor on the port first.

The cards keep their transport key (FF FF FF FF FF FF) for now. Standard library only (no
pyserial): the port is opened with termios.
"""
import argparse
import os
import pathlib
import select
import sys
import time

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent))
import hzasm  # noqa: E402  (crc16, HEADER_LEN)

BODY_MAX = 624
MAGIC = "HZB1:"


class BurnError(Exception):
    pass


def check_image(data):
    """The image's title, after the same checks the S3 makes."""
    if len(data) < hzasm.HEADER_LEN or data[0:2] != b"HZ":
        raise BurnError("not a HALTZ image (no HZ header)")
    if data[2] != 1:
        raise BurnError(f"image format {data[2]}, this tool knows format 1")
    length = int.from_bytes(data[20:22], "little")
    if len(data) != hzasm.HEADER_LEN + length:
        raise BurnError(f"header says {length} body bytes, the file has "
                        f"{len(data) - hzasm.HEADER_LEN}")
    if length > BODY_MAX:
        raise BurnError(f"{length} body bytes: a card holds {BODY_MAX} (use it as a KEY program)")
    crc = hzasm.crc16(data[hzasm.HEADER_LEN:], hzasm.crc16(data[:30]))
    if crc != int.from_bytes(data[30:32], "little"):
        raise BurnError("CRC mismatch: the file is damaged")
    return data[4:20].split(b"\0")[0].decode("ascii", "replace")


def burn_line(data):
    return MAGIC + data.hex().upper() + "\n"


def open_port(path):
    import termios
    import tty
    fd = os.open(path, os.O_RDWR | os.O_NOCTTY | os.O_NONBLOCK)
    tty.setraw(fd)
    attrs = termios.tcgetattr(fd)
    attrs[4] = attrs[5] = termios.B115200  # ignored by USB serial, needed by a UART bridge
    attrs[2] |= termios.CLOCAL | termios.CREAD
    termios.tcsetattr(fd, termios.TCSANOW, attrs)
    termios.tcflush(fd, termios.TCIOFLUSH)
    return fd


def burn(path, line, timeout=20.0):
    fd = open_port(path)
    try:
        data = line.encode("ascii")
        sent = 0
        while sent < len(data):  # small chunks: the S3 reads its port a byte at a time
            _, w, _ = select.select([], [fd], [], 2.0)
            if not w:
                raise BurnError("the port takes no data")
            sent += os.write(fd, data[sent:sent + 64])
            time.sleep(0.002)
        buf = b""
        end = time.monotonic() + timeout
        while time.monotonic() < end:
            r, _, _ = select.select([fd], [], [], 0.2)
            if r:
                try:
                    buf += os.read(fd, 4096)
                except BlockingIOError:
                    continue
                for raw in buf.split(b"\n"):
                    text = raw.decode("utf-8", "replace").strip()
                    if text.startswith("burn: "):
                        return text
        raise BurnError("no answer from the S3 (bring-up screen showing? card in the slot?)")
    finally:
        os.close(fd)


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("image", help=".hzp file (python3 tools/hzasm.py prog.s)")
    ap.add_argument("-p", "--port", help="the S3's serial port, e.g. /dev/cu.usbmodem1301")
    ap.add_argument("--line", action="store_true", help="print the burn line, send nothing")
    args = ap.parse_args(argv)
    try:
        data = pathlib.Path(args.image).read_bytes()
        title = check_image(data)
        line = burn_line(data)
        if args.line:
            sys.stdout.write(line)
            return 0
        if not args.port:
            raise BurnError("give the S3's port with -p (ls /dev/cu.usbmodem*)")
        print(f"hzburn: writing \"{title}\" ({len(data) - hzasm.HEADER_LEN} bytes) ...")
        answer = burn(args.port, line)
    except (OSError, BurnError) as e:
        print(f"hzburn: {e}", file=sys.stderr)
        return 1
    print(f"hzburn: {answer}")
    return 0 if answer.startswith("burn: OK") else 1


if __name__ == "__main__":
    sys.exit(main())
