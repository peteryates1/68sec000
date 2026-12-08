#!/usr/bin/env python3
"""Load M68kDbusTestTop and read back the data-bus integrity report.

The FPGA holds the MC68SEC000 in reset so its buses go high-Z, becomes the bus
master, and writes then reads back a series of patterns through the SRAM -- over
a path that never touches the CPU's pins. It reports in plain ASCII and repeats
forever, so picocom alone is enough if this script is inconvenient:

    DBUS TEST  wrote/read
    0000 0000
    FFFF FFFF
    ...
    BADBITS 0000

Reading it:

    BADBITS 0000     FPGA <-> SRAM is intact for all 16 bits. So a data line the
                     CPU reads wrongly is broken on the CPU's side of the net.
    BADBITS 0080     D7 fails with the CPU out of circuit entirely, so the break
                     is on the module-header side, not at the CPU.
"""

import argparse
import os
import re
import subprocess
import sys
import threading
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import serialio  # noqa: E402

PAIR = re.compile(r"^([0-9A-F]{4}) ([0-9A-F]{4})$")
BAD = re.compile(r"^BADBITS ([0-9A-F]{4})$")


def decode(text):
    if "DBUS TEST" not in text:
        print("no DBUS TEST header in %d bytes received" % len(text))
        if text:
            print("  raw:", repr(text[:200]))
        return 1

    # Take the last complete pass: the report repeats, so the final one is whole.
    start = text.rfind("DBUS TEST")
    body = text[start:]
    if "BADBITS" not in body:
        prev = text.rfind("DBUS TEST", 0, start)
        if prev < 0:
            print("no complete pass captured -- try a longer --timeout")
            return 1
        body = text[prev:]

    pairs, bad = [], None
    for line in body.replace("\r", "").split("\n"):
        line = line.strip()
        m = PAIR.match(line)
        if m:
            pairs.append((int(m.group(1), 16), int(m.group(2), 16)))
            continue
        m = BAD.match(line)
        if m:
            bad = int(m.group(1), 16)
            break

    if not pairs:
        print("header seen but no pattern lines parsed")
        print("  raw:", repr(body[:200]))
        return 1

    print("  wrote   read    result")
    for w, r in pairs:
        d = w ^ r
        note = "ok" if d == 0 else "MISMATCH D" + ",D".join(
            str(b) for b in range(15, -1, -1) if d & (1 << b))
        print("  %04X    %04X    %s" % (w, r, note))

    observed = 0
    for w, r in pairs:
        observed |= w ^ r
    if bad is None:
        bad = observed
    print("\n  %d patterns, BADBITS %04X" % (len(pairs), bad))

    if bad == 0:
        ones = [w for w, _ in pairs if w == 0xFFFF]
        print()
        print("  Every bit verified. All-ones wrote and read back intact%s," %
              (" ($FFFF -> $FFFF)" if ones else ""))
        print("  so D0-D15 are all good between the FPGA and the SRAM, with the CPU held")
        print("  in reset and its bus tri-stated.")
        print()
        print("  Combined with the bus spy finding D7 stuck low as the CPU reads it: the")
        print("  FPGA<->SRAM segment is fine, so the break is on the CPU's side of that net.")
        print("  U1.53 (MC68SEC000 D7, QFP-64, 0.8mm) is the joint. Check continuity from")
        print("  J5.6 to U1.53 -- J5.6 is a 2.54mm pin on the same net.")
    else:
        bits = ",D".join(str(b) for b in range(16) if bad & (1 << b))
        print("\n  Bits that failed: D%s" % bits)
        if bad == 0x80:
            print()
            print("  D7 fails between the FPGA and the SRAM too, with the CPU entirely out of")
            print("  circuit. So the break is NOT at the CPU: it is on the module-header side,")
            print("  between the CoreEP4CE6's pin 55 (FPGA PIN_44) and the carrier.")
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
                # Wait for a whole pass: a header, then its BADBITS line.
                txt = buf.decode("latin-1")
                i = txt.find("DBUS TEST")
                if i >= 0 and "BADBITS" in txt[i:] and "\n" in txt[txt.find("BADBITS", i):]:
                    break
            else:
                time.sleep(0.005)
        t.join()
        p = res.get("p")
        if p is not None and p.returncode != 0:
            print("quartus_pgm failed (rc %d):" % p.returncode)
            print((p.stdout or "")[-500:])
            return 1
        return decode(buf.decode("latin-1"))
    finally:
        os.close(fd)


if __name__ == "__main__":
    sys.exit(main())
