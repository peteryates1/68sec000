#!/usr/bin/env python3
"""Load each on-board test suite, run it, and aggregate the results.

Bring-up is finished, so the question has changed from "does it work" to "does it still work,
and how often does it fail". Each suite is a separate image: a failure in one layer cannot take
the others down with it, and each links only the layer it tests. A suite's last line is
machine-readable:

    RESULT <suite> pass=<n> fail=<m>

Exits non-zero if any suite fails or does not finish, so this is usable as a gate.

    tools/runtests.py                 # every suite
    tools/runtests.py sram sd         # just these
"""
import argparse, os, re, sys, time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from boardlib import open_board, to_monitor, load, send, until, read_available, dbg

SUITES = ["bus", "reads", "sram", "sd", "fatfs", "dos", "mstat"]
# Suites that are DOS programs rather than bare images, with the arguments `go` gives them. The
# DOS is loaded and started first, then the suite goes to $120000 through the shell's `l`.
DOS_SUITES = {"dos": "test.txt"}
# Seconds a suite may run before it counts as hung. Most finish in well under a minute; the two
# soaks are long on purpose -- t_reads makes some twenty million SRAM reads and t_mstat mounts the
# card 600 times -- and a limit that cuts them off reports a hang that is not there.
TIMEOUTS = {"reads": 600.0, "mstat": 900.0}
DEFAULT_TIMEOUT = 180.0
RESULT = re.compile(r"RESULT (\S+) pass=(\d+) fail=(\d+)")
# What the ROM prints when an exception lands in it, before its own prompt.
CRASH = re.compile(r"(?:EXCEPTION|BUS/ADDRESS ERROR) v=")


def run_suite(fd, name, timeout):
    """Returns (result_or_None, captured_text, note). The captured text is returned even when
    the suite fails, because what it managed to print before dying is the whole diagnosis --
    an earlier version threw it away and reported only "no RESULT line", which is useless."""
    path = f"firmware/tests/t_{name}.bin"
    if not os.path.exists(path):
        return None, "", f"{path} does not exist -- run `sbt tests68k`"
    if not to_monitor(fd):
        return None, "", "could not reach the monitor prompt"
    if name in DOS_SUITES:
        dos = "firmware/dos/dos.bin"
        if not os.path.exists(dos):
            return None, "", f"{dos} does not exist -- run `sbt dosImage`"
        if not load(fd, dos, "101000", "L", b"> "):
            return None, "", "the DOS did not load with a verified checksum"
        send(fd, "G 101000\r")
        if b"A> " not in until(fd, b"A> ", 15):
            return None, "", "the DOS did not reach its prompt"
        if not load(fd, path, "120000", "l", b"A> "):
            return None, "", "the suite did not load into the DOS with a verified checksum"
        send(fd, f"go {DOS_SUITES[name]}\r")
    else:
        if not load(fd, path, "101000", "L", b"> "):
            return None, "", "image did not load with a verified checksum"
        send(fd, "G 101000\r")
    buf = bytearray()
    end = time.monotonic() + timeout
    while time.monotonic() < end:
        buf += read_available(fd)
        text = buf.decode("latin-1", "replace")
        if RESULT.search(text):
            break
        # A crash lands in the ROM monitor, which reports the exception and then prompts. Waiting
        # out the timeout after that only costs minutes per failed run.
        tail = text.rstrip("\x00")
        if CRASH.search(text) and tail.endswith("> ") and not tail.endswith("A> "):
            break
        time.sleep(0.02)
    text = buf.decode("latin-1", "replace")
    m = RESULT.search(text)
    if not m:
        if CRASH.search(text):
            return None, text, "no RESULT line: it crashed into the monitor"
        return None, text, "no RESULT line (timed out, or hung)"
    return (m.group(1), int(m.group(2)), int(m.group(3))), text, ""


def main():
    ap = argparse.ArgumentParser(description=__doc__,
                                 formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("suites", nargs="*", default=None, help=f"default: {' '.join(SUITES)}")
    ap.add_argument("--timeout", type=float, default=None,
                    help=f"seconds per suite (default {DEFAULT_TIMEOUT:.0f}, longer for the soaks)")
    ap.add_argument("--verbose", action="store_true", help="print each suite's own output")
    args = ap.parse_args()
    chosen = args.suites or SUITES
    for s in chosen:
        if s not in SUITES:
            sys.exit(f"unknown suite {s!r}; known: {', '.join(SUITES)}")

    fd = open_board()
    rows, failed = [], 0
    try:
        for name in chosen:
            res, text, note = run_suite(fd, name,
                                        args.timeout or TIMEOUTS.get(name, DEFAULT_TIMEOUT))
            if args.verbose and text:
                print(text.strip())
            if res is None:
                print(f"  {name:8} ERROR  {note}")
                if not args.verbose and text.strip():
                    # The tail is where it stopped, which names the failing check.
                    tail = [x.strip() for x in text.split("\r\n") if x.strip()][-6:]
                    for line in tail:
                        print("           | " + line)
                rows.append((name, None, None)); failed += 1
                continue
            _, npass, nfail = res
            if not args.verbose:
                # Show the failure lines even when quiet: they are the point.
                for line in text.split("\r\n"):
                    if "FAIL" in line or "bad of" in line:
                        print("           " + line.strip())
            print(f"  {name:8} pass={npass:<4} fail={nfail}")
            rows.append((name, npass, nfail)); failed += nfail
    finally:
        os.close(fd)
        dbg("detach")

    print()
    total_pass = sum(p for _, p, _ in rows if p is not None)
    print(f"{len(rows)} suite(s), {total_pass} checks passed, {failed} failed")
    sys.exit(1 if failed else 0)


if __name__ == "__main__":
    main()
