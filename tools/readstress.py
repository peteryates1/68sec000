#!/usr/bin/env python3
"""Run firmware/tests/t_reads with a chosen subset, N times, and tally what changed.

t_reads fills SRAM and then only READS it, so any word that changes was written by a cycle the
CPU never made. This runs selected styles/patterns briefly and repeatedly -- the number that
matters when comparing two FPGA builds or two sets of I/O settings is a rate over stated
trials, not one run.

    tools/readstress.py [--runs N] [--styles HEX] [--patterns HEX] [--passes N] [--rounds N]

styles:   1 MOVEM reads, 2 MOVE.W reads, 4 FPGA read then SRAM read, 8 under SPI clock,
          10 code fetch.   patterns: 1 FFFF/0000, 2 FFFF/0000x3, 4 FF00/00FF, 8 scrambled.
"""
import argparse, os, re, sys, time
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from boardlib import open_board, to_monitor, load, send, until, drain

IMG = "firmware/tests/t_reads.bin"
TOTAL = re.compile(r"   (.+?): (\d+) words changed in (\d+) (?:word reads|fetches)")
CHANGED = re.compile(r"changed \$([0-9A-F]{8}) want \$([0-9A-F]{4}) got \$([0-9A-F]{4})\s+(.*)")


def one(fd, a):
    if not to_monitor(fd):
        return "no monitor", [], []
    if not load(fd, IMG, "101000", "L", b"> "):
        return "load failed", [], []
    send(fd, f"D 11FFF0 52 53 {a.styles:02X} {a.patterns:02X} {a.passes:02X} {a.rounds:02X}\r")
    until(fd, b"> ", 5)
    send(fd, "G 101000\r")
    out = until(fd, b"RESULT", a.timeout).decode("latin-1", "replace")
    out += drain(fd, 1.0).decode("latin-1", "replace")
    events = [m.groups() for m in CHANGED.finditer(out)]
    totals = [(n, int(c), int(r)) for n, c, r in TOTAL.findall(out)]
    if "RESULT" in out:
        how = "completed"
    elif "EXCEPTION" in out:
        how = "crashed: " + next(x.strip() for x in out.split("\r\n") if "EXCEPTION" in x)
    else:
        how = "timed out"
    if a.verbose:
        print(out)
    return how, events, totals


def main():
    ap = argparse.ArgumentParser(description=__doc__,
                                 formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--runs", type=int, default=5)
    ap.add_argument("--styles", type=lambda x: int(x, 16), default=0x01)
    ap.add_argument("--patterns", type=lambda x: int(x, 16), default=0x01)
    ap.add_argument("--passes", type=int, default=4)
    ap.add_argument("--rounds", type=int, default=2)
    ap.add_argument("--timeout", type=float, default=120.0)
    ap.add_argument("--verbose", action="store_true")
    a = ap.parse_args()
    fd = open_board()
    total_fill = total_read = crashes = 0
    n_changed = n_reads = 0
    for r in range(a.runs):
        how, ev, totals = one(fd, a)
        for n, c, rd in totals:
            n_changed += c; n_reads += rd
            print(f"    {n}: {c} words changed in {rd} reads")
        fill = [e for e in ev if "(fill)" in e[3]]
        reads = [e for e in ev if "(fill)" not in e[3]]
        total_fill += len(fill); total_read += len(reads)
        crashes += how.startswith("crashed")
        print(f"run {r + 1}: {how}; changed after fill {len(fill)}, during reads {len(reads)}")
        for addr, want, got, what in ev[:6]:
            w, g = int(want, 16), int(got, 16)
            print(f"    ${addr[2:]} want ${want} got ${got}  set {g & ~w & 0xFFFF:04X} "
                  f"cleared {w & ~g & 0xFFFF:04X}  {what.strip()}")
    os.close(fd)
    print(f"TOTAL {a.runs} runs: changed after fill {total_fill}, during reads {total_read}, "
          f"crashed {crashes}")
    if n_reads:
        print(f"RATE {n_changed} changed in {n_reads} reads = {1e6 * n_changed / n_reads:.1f} per million "
              f"(from runs that reached their totals)")


if __name__ == "__main__":
    main()
