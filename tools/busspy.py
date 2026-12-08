#!/usr/bin/env python3
"""Decode the bus trace that M68kGlueTop's spy build reports over UART1.

The spy records the first 16 bus cycles the MC68SEC000 starts -- address and
strobes, captured on the leading edge of each cycle -- then streams one fixed
record to the host 0.67s after reset is released:

    "SPY2"                4 bytes, magic
    asCount               2 bytes, big-endian, total cycles seen (saturating)
    32 x 6 bytes          flags, A23-A16, A15-A8, A7-A0, D15-D8, D7-D0

flags bit 2 = R/W (1 = read), bit 1 = /UDS, bit 0 = /LDS, both active low.

The trace only exists in the window just after configuration, so this programs
the FPGA itself rather than expecting someone to have been listening.

What the result means:

    asCount == 0          the CPU never started a bus cycle at all: reset, clock,
                          or /HALT. Nothing about ROM, decode or /DTACK is implicated.
    asCount small, fixed  it started and stalled -- a missing /DTACK leaves the
                          cycle open forever, so the count stops at the stuck cycle.
    first two reads at
    $000000 and $000004   the reset vector fetch is working, so ROM reads and
                          /DTACK are fine and the problem is further in.
    /UDS never asserted   8-bit mode: MODE is the wrong way round.
"""

import argparse
import os
import subprocess
import sys
import threading
import time

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), os.pardir, "tools"))
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import serialio  # noqa: E402

ENTRIES = 32
PER = 6
TOTAL = 6 + ENTRIES * PER
MAGIC = b"SPY2"

# Vector numbers worth naming when the CPU fetches one.
VECTORS = {
    0x008: "bus error", 0x00C: "address error", 0x010: "illegal instruction",
    0x014: "divide by zero", 0x018: "CHK", 0x01C: "TRAPV",
    0x020: "privilege violation", 0x024: "trace", 0x028: "line 1010 emulator",
    0x02C: "line 1111 emulator", 0x03C: "uninitialised interrupt",
    0x060: "spurious interrupt",
}


def decode(buf):
    i = buf.find(MAGIC)
    if i < 0:
        print("no %s magic in %d bytes received" % (MAGIC.decode(), len(buf)))
        if buf:
            print("  raw:", buf[:80].hex(" "))
        return 1
    rec = buf[i:i + TOTAL]
    if len(rec) < TOTAL:
        print("truncated record: %d of %d bytes" % (len(rec), TOTAL))
        return 1

    as_count = (rec[4] << 8) | rec[5]
    print("bus cycles recorded (saturating count): %d" % as_count)
    if as_count == 0:
        print("\n  The CPU never started a bus cycle after reset was released. That rules out")
        print("  the boot ROM, the address decode and /DTACK -- no cycle, nothing downstream to")
        print("  blame. Look at reset release, the CPU clock, /HALT and MODE.")
        return 0

    rows = []
    print("\n  #  address   op    size      data   note")
    for n in range(min(ENTRIES, as_count)):
        o = 6 + n * PER
        flags = rec[o]
        addr = (rec[o + 1] << 16) | (rec[o + 2] << 8) | rec[o + 3]
        data = (rec[o + 4] << 8) | rec[o + 5]
        rw = bool(flags & 0x04)
        uds = (flags >> 1) & 1
        lds = flags & 1
        size = {(0, 0): "word", (0, 1): "byte.hi", (1, 0): "byte.lo", (1, 1): "none"}[(uds, lds)]
        note = ""
        if addr in VECTORS:
            note = "<- vector fetch: %s" % VECTORS[addr]
        elif 0x100000 <= addr <= 0x17FFFF:
            note = "SRAM"
        elif addr < 0x100000:
            note = "ROM"
        elif addr >> 20 == 0xF:
            note = "UART"
        shown = "%04X" % data if size != "none" else "  --"
        rows.append((addr, rw, size, data))
        print("  %2d  $%06X   %s  %-8s  %s   %s" % (n, addr, "r " if rw else "w ", size, shown, note))

    print()
    # Decode the instruction stream the CPU actually saw, which is the point of capturing data.
    fetches = [(a, d) for (a, rw, sz, d) in rows if rw and a < 0x100000]
    if fetches:
        print("  words the CPU read from ROM, in order:")
        print("    " + "  ".join("$%06X:%04X" % (a, d) for a, d in fetches[:12]))
    vecs = [a for (a, rw, sz, d) in rows if rw and a in VECTORS]
    if vecs:
        print("\n  Exception taken: %s (vector at $%03X)." % (VECTORS[vecs[0]], vecs[0]))
    return 0


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--port", default="/dev/ttyUSB0")
    ap.add_argument("--sof", required=True)
    ap.add_argument("--quartus", required=True)
    ap.add_argument("--cable", default="USB-Blaster")
    ap.add_argument("--timeout", type=float, default=30.0)
    a = ap.parse_args()

    fd = serialio.open_raw(a.port)
    try:
        serialio.read_available(fd)
        pgm = [a.quartus, "-c", a.cable, "-m", "JTAG", "-o", "p;" + a.sof]
        res = {}
        t = threading.Thread(
            target=lambda: res.update(p=subprocess.run(pgm, capture_output=True, text=True)))
        t.start()

        buf = b""
        deadline = time.time() + a.timeout
        while time.time() < deadline:
            chunk = serialio.read_available(fd)
            if chunk:
                buf += chunk
                if buf.find(MAGIC) >= 0 and len(buf) - buf.find(MAGIC) >= TOTAL:
                    break
            else:
                time.sleep(0.005)
        t.join()
        p = res.get("p")
        if p is not None and p.returncode != 0:
            print("quartus_pgm failed (rc %d):" % p.returncode)
            print((p.stdout or "")[-500:])
            return 1
        return decode(buf)
    finally:
        os.close(fd)


if __name__ == "__main__":
    sys.exit(main())
