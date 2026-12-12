#!/usr/bin/env python3
"""Host side of the FPGA's hardware debugger for the MC68SEC000.

    tools/busdbg.py state
    tools/busdbg.py halt | run | step [n]
    tools/busdbg.py watch 101234 --write
    tools/busdbg.py trace --elf firmware/dos/dos.elf
    tools/busdbg.py catch 101234 --write --elf firmware/dos/dos.elf

The FPGA generates the CPU's clock and terminates every one of its bus cycles, which is what
makes it the right place for this: it can stop the CPU between cycles, watch every address it
touches and keep a history, none of which the CPU can be asked to do about itself -- and all of
which keep working when the CPU is wedged.

There are two ways to freeze the CPU, and both are implemented.

Withholding /DTACK stalls it inside a bus cycle: the 68000 inserts wait states for as long as
/DTACK is absent, so it stops with the address, data, FC and strobes still on the bus. This is
the right default -- it stops exactly on the cycle a watchpoint matched.

Stopping the clock stalls it anywhere, including between bus cycles and during internal
execution, which /DTACK cannot reach. That is specific to this part and documented: the
MC68SEC000 datasheet lists "Static design allows for stopping the processor clock" under Power
Management, and its low-power section says consumption drops to quiescent "while maintaining the
internal state of the processor". Verified on the board -- stopped for five seconds, bus state
byte-identical across samples, and the monitor carried on correctly afterwards.

The addendum M68000UMAD/AD makes it an AC specification: "Frequency of Operation f = 0" to
10/16.7/20MHz, minimum zero for every speed grade. Its section 2.4 stops and restarts the clock
on FALLING edges, so the clock is parked low here.

Do NOT generalise that to the family: the M68000 Family User's Manual says in section 3.9 that
"the clock input should not be gated off at any time" and gives a 4MHz minimum. That wording
describes the older NMOS parts.

Entry is a serial BREAK rather than an escape byte, because the serial loader sends arbitrary
binary and any in-band sequence would eventually turn up in a payload. A break holds the line
low for longer than a character frame, which no data byte can do.
"""

import argparse
import os
import subprocess
import sys
import termios
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from serialio import open_raw, read_available  # noqa: E402

IDENT = b"68KDBG1\x00"
REC = 8
DEPTH = 1024

FC = {0b001: "user data", 0b010: "user prog", 0b101: "sv data", 0b110: "sv prog",
      0b111: "cpu space"}


def attach(fd, retries=3):
    """A break puts the FPGA in debug mode; '?' proves it answered."""
    for _ in range(retries):
        termios.tcflush(fd, termios.TCIOFLUSH)
        termios.tcsendbreak(fd, 0)
        time.sleep(0.05)
        termios.tcflush(fd, termios.TCIFLUSH)
        got = command(fd, b"?", 8, timeout=1.5)
        if got == IDENT:
            return True
        # Not the debugger answering: most likely the CPU echoing. Try again.
    return False


def command(fd, out, nreply, timeout=3.0):
    os.write(fd, out)
    termios.tcdrain(fd)
    buf = bytearray()
    deadline = time.monotonic() + timeout
    while len(buf) < nreply and time.monotonic() < deadline:
        chunk = read_available(fd)
        if chunk:
            buf += chunk
        else:
            time.sleep(0.001)
    return bytes(buf)


def ack(fd, out, what):
    # Compare only the first byte. A read can return a whole chunk, and after `run` or `detach`
    # the CPU starts talking again immediately, so the ack legitimately arrives with the CPU's
    # own output trailing it -- which looked like a failure until this was first byte only.
    r = command(fd, out, 1)
    if r[:1] != b"+":
        sys.exit(f"{what}: expected an ack, got {r!r}")


def show_state(fd):
    r = command(fd, b"g", 10)
    if len(r) != 10:
        sys.exit(f"state: short reply {r!r}")
    flags, fc = r[0], r[1] & 7
    # Two independent ways to be frozen: /DTACK withheld (stalls inside a bus cycle) or the
    # clock stopped (stalls anywhere, including between cycles). Either makes the bus a genuine
    # snapshot, so both have to be considered before warning that it is not one.
    frozen = bool(flags & 0x10) or bool(r[7] & 0x10)
    addr = (r[2] << 16) | (r[3] << 8) | r[4]
    data = (r[5] << 8) | r[6]
    wait = r[7] & 7
    traced = (r[8] << 8) | r[9]
    # A running CPU's bus changes while these ten bytes are being read one at a time, so the
    # fields below are only coherent when frozen. Say so rather than printing a blend.
    print(f"  {'FROZEN' if frozen else 'running (fields below are a moving bus, not a snapshot)'}"
          f"  cycle={'active' if flags & 0x01 else 'idle'}"
          f"  {'read' if flags & 0x08 else 'WRITE'}"
          f"  /UDS={'1' if flags & 0x04 else '0'}"
          f"  /LDS={'1' if flags & 0x02 else '0'}")
    clk = "STOPPED" if r[7] & 0x10 else "running"
    lvl = "high" if r[7] & 0x08 else "low"
    print(f"  A=${addr:06X}  D=${data:04X}  FC={fc:03b} ({FC.get(fc, '?')})"
          f"  settle={wait}  clock={clk} ({lvl})  cycles traced={traced}")
    return frozen


def disassembly(elfs, objdump):
    """address -> text, from objdump, so instruction fetches in the trace can be named."""
    table = {}
    for elf in elfs:
        try:
            out = subprocess.run([objdump, "-d", "--no-show-raw-insn", elf],
                                 capture_output=True, text=True, check=True).stdout
        except Exception as e:
            print(f"  (could not disassemble {elf}: {e})", file=sys.stderr)
            continue
        for line in out.splitlines():
            line = line.rstrip()
            if ":\t" in line:
                a, _, text = line.partition(":\t")
                try:
                    table[int(a.strip(), 16)] = text.strip()
                except ValueError:
                    pass
    return table


def show_trace(fd, elfs, objdump, limit):
    r = command(fd, b"t", 2 + DEPTH * REC, timeout=25.0)
    if len(r) < 2:
        sys.exit(f"trace: short reply {r!r}")
    total = (r[0] << 8) | r[1]
    body = r[2:]
    n = len(body) // REC
    print(f"  {total} cycles traced in total; the ring holds the last {min(n, DEPTH)}")
    table = disassembly(elfs, objdump) if elfs else {}

    recs = []
    for i in range(n):
        f, fc, seq, a2, a1, a0, d1, d0 = body[i * REC:(i + 1) * REC]
        recs.append(dict(flags=f, fc=fc & 7, seq=seq,
                         addr=(a2 << 16) | (a1 << 8) | a0, data=(d1 << 8) | d0))
    # Records written before anything was captured read back as zeros; drop that dead prefix.
    while recs and recs[0]["addr"] == 0 and recs[0]["fc"] == 0 and recs[0]["data"] == 0:
        recs.pop(0)
    if limit:
        recs = recs[-limit:]

    print(f"  {'seq':>4} {'addr':>8} {'data':>6}  sz  dir  space        instruction")
    for rc in recs:
        rd = bool(rc["flags"] & 0x08)
        uds = bool(rc["flags"] & 0x04)
        lds = bool(rc["flags"] & 0x02)
        size = {(False, False): "w", (False, True): "hi", (True, False): "lo"}.get(
            (uds, lds), "--")
        note = ""
        if rc["fc"] in (0b010, 0b110):
            note = table.get(rc["addr"], "")
            if not note:
                note = "(fetch)"
        mark = "<<<" if rc["flags"] & 0x10 else "   "
        print(f"  {rc['seq']:>4} ${rc['addr']:06X} ${rc['data']:04X} {size:>3} "
              f"{'rd ' if rd else 'WR '} {FC.get(rc['fc'], '?'):<12} {note} {mark}")


def set_watch(fd, addr, mask, on_write, on_read, enable=True, fc=None):
    flags = (1 if on_write else 0) | (2 if on_read else 0) | (0x80 if enable else 0)
    # fc is compared only where its mask has bits set, so None means "any address space".
    fcbyte = 0 if fc is None else ((7 << 4) | (fc & 7))
    payload = bytes([ord("w"),
                     (addr >> 16) & 0xFF, (addr >> 8) & 0xFF, addr & 0xFF,
                     (mask >> 16) & 0xFF, (mask >> 8) & 0xFF, mask & 0xFF,
                     flags, fcbyte])
    ack(fd, payload, "watch")
    kinds = ",".join(k for k, v in (("write", on_write), ("read", on_read)) if v)
    where = "any space" if fc is None else f"FC={fc:03b} ({FC.get(fc, '?')})"
    print(f"  watching ${addr:06X} mask ${mask:06X} on {kinds or 'nothing'}, {where}"
          f" ({'armed' if enable else 'disarmed'})")


def main():
    ap = argparse.ArgumentParser(description=__doc__,
                                 formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("cmd", choices=["ident", "state", "halt", "run", "step", "watch",
                                    "trace", "catch", "detach", "clkstop", "clkstep",
                                    "check", "anomaly"])
    ap.add_argument("arg", nargs="?",
                    help="step count, clock half-cycle count, or watch/catch address in hex")
    ap.add_argument("--port", default="/dev/ttyUSB0")
    ap.add_argument("--mask", default="FFFFFF", help="hex address mask, default exact match")
    ap.add_argument("--write", action="store_true", help="watch writes")
    ap.add_argument("--read", action="store_true", help="watch reads")
    ap.add_argument("--fc", help="only match this function code, e.g. 6 for supervisor program "
                                 "(instruction fetch) or 5 for supervisor data")
    ap.add_argument("--arm", action="store_true", help="with `check`: freeze on the next miss")
    ap.add_argument("--clear", action="store_true", help="with `check`: zero the counters")
    ap.add_argument("--unsafe", action="store_true",
                    help="with `anomaly`: turn the write qualifier OFF (A/B testing only)")
    ap.add_argument("--safe", action="store_true", help="with `anomaly`: turn it back on")
    ap.add_argument("--strobes", help="with `anomaly`: SRAM strobe variants to switch on, comma "
                                      "separated from raw,late,stagger -- or none. Default: "
                                      "stagger, the power-on setting and the fix")
    ap.add_argument("--off", action="store_true",
                    help="disarm the watchpoint (with `watch`), or just resume (with `run`)")
    ap.add_argument("--elf", action="append", default=[],
                    help="ELF to name instruction fetches from; repeatable")
    ap.add_argument("--objdump", default="m68k-linux-gnu-objdump")
    ap.add_argument("--limit", type=int, default=40, help="trace records to print")
    ap.add_argument("--wait", type=float, default=20.0, help="seconds to wait in catch")
    args = ap.parse_args()

    fd = open_raw(args.port)
    try:
        if not attach(fd):
            sys.exit("the FPGA debugger did not answer a break -- is this bitstream built with "
                     "the debug unit, and is the board powered?")
        if args.cmd == "ident":
            print("  attached: 68KDBG1")
        elif args.cmd == "state":
            show_state(fd)
        elif args.cmd == "halt":
            ack(fd, b"h", "halt"); show_state(fd)
        elif args.cmd == "run":
            # --off also disarms, which is what you want when recovering a board left frozen by
            # a watchpoint: resuming alone would just hit it again.
            if args.off:
                set_watch(fd, 0, 0, False, False, enable=False)
            ack(fd, b"r", "run"); print("  running")
        elif args.cmd == "step":
            n = int(args.arg or "1")
            if n == 1:
                ack(fd, b"s", "step")
            else:
                ack(fd, bytes([ord("S"), (n >> 8) & 0xFF, n & 0xFF]), "step")
            show_state(fd)
        elif args.cmd == "watch":
            if args.off:
                set_watch(fd, 0, 0, False, False, enable=False)
            elif not args.arg:
                sys.exit("watch needs an address, or --off to disarm")
            else:
                set_watch(fd, int(args.arg, 16), int(args.mask, 16),
                          args.write or not args.read, args.read,
                          fc=int(args.fc, 0) if args.fc else None)
        elif args.cmd == "trace":
            show_trace(fd, args.elf, args.objdump, args.limit)
        elif args.cmd == "clkstop":
            # Sanctioned by the MC68SEC000 datasheet: "Static design allows for stopping the
            # processor clock", and low-power mode keeps "the internal state of the processor".
            # Unlike withholding /DTACK this freezes the CPU even when no bus cycle is in
            # progress, so it catches internal execution too.
            ack(fd, b"c", "clkstop"); show_state(fd)
        elif args.cmd == "clkstep":
            n = int(args.arg or "1")
            ack(fd, bytes([ord("C"), (n >> 8) & 0xFF, n & 0xFF]), "clkstep")
            show_state(fd)
        elif args.cmd == "check":
            # The shadow-memory checker: every SRAM read compared with the last data written to
            # that cell. `check` alone reports; --arm freezes on the next miss, --clear zeroes it.
            if args.arm or args.clear or args.off:
                v = (0 if args.off else 1) | (2 if args.arm else 0) | (4 if args.clear else 0)
                ack(fd, bytes([ord("K"), v]), "check")
            r = command(fd, b"k", 18)
            if len(r) != 18:
                sys.exit(f"check: short reply {r!r}")
            bad   = int.from_bytes(r[0:4], "big")
            reads = int.from_bytes(r[4:8], "big")
            addr  = int.from_bytes(r[8:11], "big")
            want, ga, gb = (int.from_bytes(r[i:i+2], "big") for i in (11, 13, 15))
            fl = r[17]
            print(f"  checker {'ON' if fl & 0x10 else 'off'}"
                  f"{', freezes on a miss' if fl & 0x20 else ''}:"
                  f" {reads} reads compared, {bad} mismatched")
            if bad:
                lanes = lambda hi, lo: "+".join(n for n, b in (("hi", hi), ("lo", lo)) if b) or "-"
                print(f"  last miss at ${addr:06X}: wrote ${want:04X},"
                      f" read ${ga:04X} at sample A, ${gb:04X} at sample B"
                      f"  (bad lanes A:{lanes(fl & 8, fl & 4)} B:{lanes(fl & 2, fl & 1)})")
        elif args.cmd == "anomaly":
            # The bus anomaly detector, and the write-qualifier switch. --unsafe turns the
            # qualifier OFF, for A/B testing on one placement; the default leaves it on.
            if args.arm or args.clear or args.unsafe or args.safe or args.strobes:
                v = (0 if args.unsafe else 1) | (2 if args.arm else 0) | (4 if args.clear else 0)
                # 'J' writes every switch at once, so the strobe variants are always sent. Unnamed,
                # they go back to the power-on default -- staggered lanes, the fix -- so that an
                # unrelated `anomaly --clear` can never quietly turn the fix off.
                names = {"raw": 8, "late": 16, "stagger": 32}
                for n in (args.strobes or "stagger").split(","):
                    if n in names:
                        v |= names[n]
                    elif n != "none":
                        sys.exit(f"unknown strobe variant {n!r}: use raw, late, stagger or none")
                ack(fd, bytes([ord("J"), v]), "anomaly")
            r = command(fd, b"j", 18)
            if len(r) != 18:
                sys.exit(f"anomaly: short reply {r!r}")
            late, rw, ad = (int.from_bytes(r[i:i+4], "big") for i in (0, 4, 8))
            hi = int.from_bytes(r[12:15], "big"); seen = int.from_bytes(r[15:18], "big") & 0x3FFFF
            flags = hi >> 21; safe = (hi >> 20) & 1; frz = (hi >> 19) & 1
            last = hi & 0x3FFFF
            print(f"  write qualifier {'ON' if safe else 'OFF (unsafe, for A/B)'}"
                  f"{', freezes on an anomaly' if frz else ''}")
            sv = int.from_bytes(r[15:18], "big") >> 18
            on = [n for b, n in ((1, "raw /CE end"), (2, "late /CE"), (4, "staggered lanes"))
                  if sv & b]
            print(f"  SRAM strobe variants: {', '.join(on) if on else 'none (the original strobes)'}")
            print(f"  read cycles with R/W still low at the strobes: {late}")
            print(f"  R/W changed mid-cycle: {rw}    address changed mid-cycle: {ad}")
            if late or rw or ad:
                kind = {4: "R/W low on a read", 2: "R/W changed", 1: "address changed"}.get(flags, "?")
                print(f"  last: {kind} in the cycle at ${last << 1:06X} (address seen ${seen << 1:06X})")
        elif args.cmd == "detach":
            ack(fd, b"x", "detach"); print("  UART handed back to the CPU")
        elif args.cmd == "catch":
            # The whole point of the thing: arm, let it run, and dump what led to the write.
            if not args.arg:
                sys.exit("catch needs an address")
            set_watch(fd, int(args.arg, 16), int(args.mask, 16),
                      args.write or not args.read, args.read,
                      fc=int(args.fc, 0) if args.fc else None)
            ack(fd, b"r", "run")
            print(f"  running; waiting up to {args.wait:.0f}s for the watchpoint")
            deadline = time.monotonic() + args.wait
            hit = False
            while time.monotonic() < deadline:
                r = command(fd, b"g", 10, timeout=1.0)
                if len(r) == 10 and (r[0] & 0x10 or r[7] & 0x10):
                    hit = True
                    break
                time.sleep(0.05)
            if not hit:
                print("  no hit; the CPU is still running")
                show_state(fd)
            else:
                print("  HIT -- frozen on the offending cycle:")
                show_state(fd)
                print("  the cycles that led here, oldest first:")
                show_trace(fd, args.elf, args.objdump, args.limit)
    finally:
        os.close(fd)


if __name__ == "__main__":
    main()
