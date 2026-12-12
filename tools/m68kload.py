#!/usr/bin/env python3
"""Host side of the 68k monitor's L command: push a raw binary into the board's
SRAM over UART1 and optionally run it.

    tools/m68kload.py hello.bin                 load at $100000
    tools/m68kload.py --addr 110000 hello.bin   load somewhere else
    tools/m68kload.py --run hello.bin           load, then G, then relay output
    tools/m68kload.py --install hello.bin       load, then write it to the SD card so it boots

The protocol is deliberately lopsided: the parameters travel on the monitor's
command line and only the payload is raw.

    host  -> board   "L <addr> <len>\\r"   typed at the prompt, echoed back
    board -> host    "READY\\r\\n"
    host  -> board   <len> bytes, then a 32-bit big-endian checksum
    board -> host    "loaded ... sum XXXXXXXX ok"

Putting the length in the command line rather than in the stream is what lets
the board validate the destination range before it accepts a single raw byte
(see cmd_l in firmware/m68k/boot.S). It also means this tool never has to frame
anything: once READY arrives, every byte on the wire is payload.

The command line is typed one character at a time with a pause, the payload is
written at full line rate, and that asymmetry is not an accident -- the monitor
echoes command characters, and echoing costs a character time it does not have
at 115200. The loader's receive loop does not echo, which is exactly why the
payload can go out as fast as the tty will take it.

No pyserial; the tty work lives in serialio.py.
"""

import argparse
import os
import sys
import termios
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from serialio import open_raw, read_available, relay  # noqa: E402


def checksum(data):
    """Rotate-then-add over 32 bits -- the same thing cmd_l computes with
    `rol.l #1` / `add.l`. Order-dependent, so transposed or duplicated bytes
    change it; a plain additive sum would not."""
    s = 0
    for b in data:
        s = ((s << 1) | (s >> 31)) & 0xFFFFFFFF
        s = (s + b) & 0xFFFFFFFF
    return s


def write_all(fd, data):
    """os.write on a non-blocking tty returns short or raises when the kernel
    buffer fills, which it will at 115200 for anything over a few KB."""
    view = memoryview(data)
    while view:
        try:
            n = os.write(fd, view)
        except BlockingIOError:
            time.sleep(0.002)
            continue
        view = view[n:]


def type_line(fd, text, char_delay=0.003):
    """Paced, because the monitor echoes every character it receives."""
    for ch in text.encode("latin-1") + b"\r":
        os.write(fd, bytes([ch]))
        termios.tcdrain(fd)
        time.sleep(char_delay)


def wait_for(fd, token, timeout, collected=None):
    """Read until `token` appears. Returns (found, everything_seen)."""
    deadline = time.monotonic() + timeout
    seen = bytearray(collected or b"")
    while time.monotonic() < deadline:
        if token in seen:
            return True, bytes(seen)
        chunk = read_available(fd)
        if chunk:
            seen += chunk
        else:
            time.sleep(0.002)
    return token in seen, bytes(seen)


def main():
    ap = argparse.ArgumentParser(description=__doc__,
                                 formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("image", help="raw binary, as objcopy -O binary produces")
    ap.add_argument("--port", default="/dev/ttyUSB0")
    ap.add_argument("--addr", default="101000",
                    help="hex load address, default 101000 (just above the vector table)")
    ap.add_argument("--run", action="store_true",
                    help="G the load address afterwards and relay what it prints")
    ap.add_argument("--install", action="store_true",
                    help="after loading, I it onto the SD card so the board boots it")
    ap.add_argument("--entry", default=None,
                    help="hex entry point for --install, default the load address")
    ap.add_argument("--relay", type=float, default=5.0,
                    help="seconds to relay output after --run (default 5)")
    args = ap.parse_args()

    addr = int(args.addr, 16)
    with open(args.image, "rb") as f:
        data = f.read()
    if not data:
        sys.exit(f"{args.image} is empty")
    # Below $101000 is the exception vector table -- the same cells as $000000 after the ROM
    # hands the map over -- and above $17F000 are the monitor's variables and stack. The board
    # enforces both; failing here costs nothing and explains itself better.
    if addr < 0x101000 or addr + len(data) > 0x17F000:
        sys.exit(f"{len(data)} bytes at ${addr:06X} does not fit 101000..17F000")

    want = checksum(data)
    print(f"{args.image}: {len(data)} bytes -> ${addr:06X}..${addr + len(data) - 1:06X}, "
          f"sum {want:08X}")

    fd = open_raw(args.port)
    try:
        # A bare CR first: it costs one prompt and proves the monitor is listening, so a dead
        # board is reported as such instead of as a load that never gets its READY.
        type_line(fd, "")
        ok, seen = wait_for(fd, b"> ", 2.0)
        if not ok:
            sys.exit(f"no prompt from the monitor on {args.port} -- saw {seen!r}")
        # The DOS prompts "A> " -- and it is what the board boots into once it is installed on
        # the card. It understands L too, but loading at its own address would overwrite it while
        # it runs, and I (install) is the ROM's alone. So leave it for the monitor first.
        # A DOS from before the shell took Linux's names leaves with `bye` instead.
        if seen.rstrip(b"\x00").endswith(b"A> "):
            for word in ("exit", "bye"):
                type_line(fd, word)
                ok, seen = wait_for(fd, b"back to the monitor", 3.0)
                if ok:
                    ok = wait_for(fd, b"\n> ", 3.0, seen)[0]
                    break
            if not ok:
                sys.exit("the DOS was running and did not exit to the monitor")
            print("--- left the DOS for the monitor")

        type_line(fd, f"L {addr:X} {len(data):X}")
        ok, seen = wait_for(fd, b"READY\r\n", 3.0)
        if not ok:
            sys.exit("the monitor did not say READY: " + seen.decode("latin-1", "replace"))

        write_all(fd, data)
        write_all(fd, want.to_bytes(4, "big"))

        # "> " rather than "\r\n> ": the ROM monitor prompts with "> " and the DOS with "A> ",
        # and matching the common tail means one tool drives both. The DOS implements the same
        # load command for exactly that reason.
        # Generous: the board is still shifting out the report, and a timeout on its side takes
        # ~7.7s to fire, which is the thing worth waiting for rather than racing.
        ok, seen = wait_for(fd, b"> ", 12.0)
        tail = seen.split(b"READY\r\n", 1)[-1].decode("latin-1", "replace").strip()
        print(tail)
        if not ok:
            sys.exit("the monitor never came back to the prompt")
        if "MISMATCH" in tail or "timeout" in tail:
            sys.exit("transfer failed -- the image in SRAM is not what was sent")
        if " ok" not in tail:
            sys.exit("unrecognised reply from the monitor")

        # The board builds the boot header itself, including the checksum -- deliberately, so
        # that the value written is produced by the same code that will later verify it. All the
        # host does is say where the image is and how long it is, which it already knows.
        if args.install:
            entry = f" {int(args.entry, 16):X}" if args.entry else ""
            print(f"--- I {addr:X} {len(data):X}{entry}")
            type_line(fd, f"I {addr:X} {len(data):X}{entry}")
            # Writing a megabyte-class image is many sector writes, each of which can take the
            # card up to 250ms of flash programming, so this waits far longer than a load does.
            ok, seen = wait_for(fd, b"> ", 60.0)
            tail = seen.decode("latin-1", "replace").strip()
            print(tail.split("\n", 1)[-1] if "\n" in tail else tail)
            if not ok or "installed" not in tail:
                sys.exit("install failed -- the card does not hold a bootable image")

        if args.run:
            print(f"--- G {addr:X} ---")
            type_line(fd, f"G {addr:X}")
            relay(fd, args.relay)
            print()
    finally:
        os.close(fd)


if __name__ == "__main__":
    main()
