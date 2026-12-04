"""Exercise Qt Serial Port and the Rev A protocol through a Linux pseudo-terminal."""

import errno
import os
import pty
import select
import subprocess
import sys
import time
import tty


ORIENTATION = bytes.fromhex("00 00 00 00 00 79 66 01 e0 01 40 00 00 00 00 00")
PORTRAIT = bytes.fromhex("00 00 00 00 00 79 64 01 40 01 e0 00 00 00 00 00")
BRIGHTNESS = bytes.fromhex("2c 80 00 00 00 6e")
BRIGHTNESS_45 = bytes.fromhex("23 00 00 00 00 6e")
FULL_FRAME = bytes.fromhex("00 00 07 7d 3f c5")
PATCH = bytes.fromhex("77 d3 f7 7d 3f c5")
RED = bytes.fromhex("00 f8")
GREEN = bytes.fromhex("e0 07")


def expect(fd, expected, description, timeout=4):
    seen = bytearray()
    deadline = time.monotonic() + timeout
    while len(seen) < len(expected):
        wait = deadline - time.monotonic()
        if wait <= 0 or not select.select([fd], [], [], wait)[0]:
            raise AssertionError(f"{description}: only received {len(seen)} of {len(expected)} bytes")
        try:
            received = os.read(fd, min(8192, len(expected) - len(seen)))
        except OSError as exc:
            if exc.errno != errno.EIO:
                raise
            time.sleep(0.01)
            continue
        seen.extend(received)
    if seen != expected:
        mismatch = next(i for i, (actual, wanted) in enumerate(zip(seen, expected)) if actual != wanted)
        raise AssertionError(f"{description}: byte {mismatch} was {seen[mismatch]:02x}, wanted {expected[mismatch]:02x}")


def command(code):
    return bytes(5) + bytes([code])


def run():
    master, slave = pty.openpty()
    tty.setraw(slave)
    process = subprocess.Popen([sys.argv[1], os.ttyname(slave)], stdin=subprocess.PIPE, stderr=subprocess.PIPE)

    def send(value):
        process.stdin.write(value)
        process.stdin.flush()

    red_frame = FULL_FRAME + RED * (480 * 320)
    changed_frame = FULL_FRAME + RED * (480 * 320 - 1) + GREEN
    try:
        expect(master, b"E" * 6, "hello")
        os.write(master, bytes([1, 1, 1]))
        os.write(master, bytes([1, 1, 1]))
        expect(master, ORIENTATION + BRIGHTNESS + command(109) + red_frame, "initialize and display")
        send(b"B")
        expect(master, BRIGHTNESS_45, "live brightness adjustment")
        send(b"0")
        expect(master, command(108), "screen off")
        if select.select([master], [], [], 0.1)[0]:
            raise AssertionError("Unexpected data while powered off")
        send(b"1")
        expect(master, command(109) + red_frame, "screen on and repaint")
        send(b"P")
        expect(master, PATCH + GREEN, "partial update")
        send(b"C")
        expect(master, PORTRAIT + command(102) + ORIENTATION, "clear with orientation workaround")
        send(b"U")
        expect(master, changed_frame, "resume and repaint")
        send(b"R")
        expect(master, command(101), "reset")
        expect(master, b"E" * 6, "reconnect after reset", timeout=8)
        os.write(master, bytes([1] * 6))
        expect(master, ORIENTATION + BRIGHTNESS_45 + command(109) + changed_frame, "restore after reconnect")
        send(b"Q")
        if process.wait(timeout=3):
            raise AssertionError("Serial test driver did not exit cleanly")
    except Exception:
        process.kill()
        _, errors = process.communicate(timeout=3)
        print(errors.decode(errors="replace"), file=sys.stderr)
        raise
    finally:
        os.close(slave)
        os.close(master)


if __name__ == "__main__":
    run()
