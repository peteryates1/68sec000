#!/usr/bin/env python3
"""Measure the failure RATE of a DOS program, not just pass/fail.

The fault this exists for is intermittent -- observed at 1 run in 9, 2 in 3 and 3 in 12 -- so a
single pass proves nothing and a single failure proves little. Every claim about whether a change
helped has to be a rate over a stated number of trials, because this project has twice "fixed"
this class of bug on a three-run sample and been wrong both times.

    tools/soaktest.py cat    --runs 12
    tools/soaktest.py rdtest --runs 9
"""
import argparse, os, sys, time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from boardlib import (open_board, to_monitor, load, send, until, read_available, dbg)

# What counts as success for each program, and what it is called on the card.
PROGRAMS = {
    "cat":    dict(need=("Test file", "done"),        args="test.txt"),
    "rdtest": dict(need=("SAME", "raw=$0000000A"),    args="test.txt"),
}


def start_dos(fd):
    if not to_monitor(fd):
        return False
    if not load(fd, "firmware/dos/dos.bin", "101000", "L", b"> "):
        return False
    send(fd, "G 101000\r")
    return b"A> " in until(fd, b"A> ", 15)


def main():
    ap = argparse.ArgumentParser(description=__doc__,
                                 formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("program", choices=sorted(PROGRAMS))
    ap.add_argument("--runs", type=int, default=12)
    ap.add_argument("--timeout", type=float, default=20.0)
    args = ap.parse_args()
    spec = PROGRAMS[args.program]
    binpath = f"firmware/dosapps/{args.program}.bin"

    fd = open_board()
    if not start_dos(fd):
        sys.exit("could not start the DOS")
    if not load(fd, binpath, "120000", "l", b"A> "):
        sys.exit(f"could not load {binpath}")

    ok = bad = 0
    reasons = []
    for i in range(1, args.runs + 1):
        send(fd, f"go {spec['args']}\r")
        buf = bytearray()
        end = time.monotonic() + args.timeout
        while time.monotonic() < end:
            buf += read_available(fd)
            if buf.endswith(b"A> "):
                break
            time.sleep(0.02)
        out = buf.decode("latin-1", "replace")
        broke = "EXCEPTION" in out or "ERROR" in out
        good = all(n in out for n in spec["need"]) and not broke
        if good:
            ok += 1
        else:
            bad += 1
            hit = [x.strip() for x in out.split("\r\n") if "EXCEPTION" in x or "ERROR" in x]
            reasons.append(hit[0] if hit else "no exception line; output incomplete")
            # A crash drops to the monitor, so the DOS has to be reloaded before the next trial.
            if not start_dos(fd) or not load(fd, binpath, "120000", "l", b"A> "):
                print(f"  could not recover after run {i}", file=sys.stderr)
                break
        print(f"  run {i:2}: {'ok' if good else 'FAIL'}")
    os.close(fd)

    print(f"\n{args.program}: {ok} ok / {bad} failed of {ok + bad}")
    for r in reasons[:8]:
        print(f"    {r}")
    sys.exit(1 if bad else 0)


if __name__ == "__main__":
    main()
