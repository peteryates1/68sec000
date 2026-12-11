#!/usr/bin/env python3
"""After a crash, compare every byte of an image's read-only sections against the file.

.text and .rodata must never change at run time, so any difference is corruption -- and the
dump must be taken WITHOUT reloading the image first. An earlier "SRAM matches the ELF" check
reloaded before dumping, restored the corrupted byte, and destroyed the very evidence it was
looking for; that mistake briefly got the bus trace's data field wrongly declared unreliable.

    tools/imgdiff.py firmware/tests/t_fatfs   (runs it, lets it crash, then diffs)
"""
import os, re, subprocess, sys, time
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from boardlib import open_board, to_monitor, load, send, until, drain

BASE = 0x101000


def ro_limit(elf):
    """End of the read-only part of the image: .text and .rodata, but not .data."""
    out = subprocess.run(["m68k-linux-gnu-objdump", "-h", elf], capture_output=True,
                         text=True, check=True).stdout
    end = BASE
    for m in re.finditer(r"^\s*\d+\s+(\.text|\.rodata)\s+([0-9a-f]+)\s+([0-9a-f]+)", out, re.M):
        end = max(end, int(m.group(3), 16) + int(m.group(2), 16))
    return end


def main():
    stem = sys.argv[1]
    img = open(stem + ".bin", "rb").read()
    limit = ro_limit(stem + ".elf")
    fd = open_board()
    assert to_monitor(fd), "no monitor"
    assert load(fd, stem + ".bin", "101000", "L", b"> "), "load failed"
    send(fd, "G 101000\r")
    out = until(fd, b"\r\n> ", 60).decode("latin-1", "replace")
    err = [x.strip() for x in out.split("\r\n") if "ERROR" in x or "EXCEPTION" in x]
    print("run:", err[0] if err else "completed without an exception")

    diffs = []
    for a in range(BASE, limit, 16):
        send(fd, f"M {a:X}\r")
        text = until(fd, b"> ", 10).decode("latin-1", "replace")
        m = re.search(rf"{a:06X}:((?: [0-9A-F]{{2}}){{16}})", text)
        if not m:
            print(f"  could not read {a:06X}"); continue
        got = bytes(int(x, 16) for x in m.group(1).split())
        for i, b in enumerate(got):
            addr = a + i
            if addr >= limit:
                break
            want = img[addr - BASE]
            if b != want:
                diffs.append((addr, want, b))
    os.close(fd)
    print(f"compared {limit - BASE} read-only bytes ({BASE:06X}..{limit - 1:06X})")
    if not diffs:
        print("NO CORRUPTION: every read-only byte matches the image")
    for addr, want, got in diffs[:40]:
        print(f"  {addr:06X}: image {want:02X}  sram {got:02X}   (xor {want ^ got:02X})")
    sys.exit(1 if diffs else 0)


if __name__ == "__main__":
    main()
