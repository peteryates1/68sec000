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
from boardlib import (open_board, to_monitor, load, send, until, read_available, dbg,
                      start_dos, dos_cmd)

SUITES = ["bus", "reads", "sram", "sd", "fatfs", "fatw", "dos", "shell", "mstat"]
# Suites that are DOS programs rather than bare images, with the arguments `go` gives them. The
# DOS is loaded and started first, then the suite goes to $120000 through the shell's `l`.
DOS_SUITES = {"dos": "test.txt"}
# Seconds a suite may run before it counts as hung. Most finish in well under a minute; the two
# soaks are long on purpose -- t_reads makes some twenty million SRAM reads and t_mstat mounts the
# card 600 times -- and a limit that cuts them off reports a hang that is not there. t_fatw is
# quick once the card's FSInfo sector holds a free-cluster count, but the first f_getfree on a
# card where it does not scans the whole FAT: about 2.5 minutes on this one.
TIMEOUTS = {"reads": 600.0, "mstat": 900.0, "fatw": 600.0}
DEFAULT_TIMEOUT = 180.0
RESULT = re.compile(r"RESULT (\S+) pass=(\d+) fail=(\d+)")
# What the ROM prints when an exception lands in it, before its own prompt.
CRASH = re.compile(r"(?:EXCEPTION|BUS/ADDRESS ERROR) v=")


def shell_suite(fd, timeout):
    """The DOS shell's commands, typed at it the way a person would. The only way to test the
    shell is from outside it, so this suite runs on the host; it works in a directory of its own,
    shw.tmp, cleared first and removed at the end."""
    D = "shw.tmp"
    cat, tdos = "firmware/dosapps/cat.bin", "firmware/tests/t_dos.bin"
    for p in (cat, tdos):
        if not os.path.exists(p):
            return None, "", f"{p} does not exist -- run `sbt tests68k dosApp`"
    e = start_dos(fd)
    if e:
        return None, "", e
    log, tally = [], [0, 0]

    def cmd(c, t=30.0):
        return dos_cmd(fd, c, t)

    def check(ok, name, out=None):
        tally[0 if ok else 1] += 1
        if not ok:
            log.append(f"   FAIL {name}" + (f"  [{out.strip()[-160:]!r}]" if out is not None else ""))

    for p in ("cat.bin", "t2.txt", "t3.txt", "left.txt", '"A long name.txt"',
              "sub/t2.txt", "sub/t3.txt"):
        cmd(f"rm {D}/{p}")
    cmd(f"rmdir {D}/sub")
    cmd(f"rmdir {D}")
    P = "shwcat.bin"                      # the suite's own name for a program in /bin
    cmd(f"rm {P} bin/{P}")

    def quiet(out):
        return out.strip() == ""

    out = cmd(f"mkdir {D}");          check(quiet(out), "mkdir makes a directory", out)
    out = cmd(f"mkdir {D}");          check(f"mkdir: {D}: File exists" in out, "mkdir again: File exists", out)
    out = cmd("ls");                  check(f"  {D}/" in out and "  test.txt" in out,
                                            "ls lists it, a directory marked with /", out)
    out = cmd("df");                  check("FAT32" in out and "%  /" in out, "df", out)
    out = cmd("cat test.txt test.txt"); check(out.count("Test file") == 2, "cat of two files", out)

    size = os.path.getsize(cat)
    check(load(fd, cat, "120000", "l", b"A> ") is not None, "l takes cat.bin")
    out = cmd(f"save {D}/cat.bin")
    check(f"saved {size} bytes from 00120000" in out, "save with no address writes what l took", out)
    out = cmd(f"ls {D}");             check(f"{size}  cat.bin" in out, "ls shows it at the right size", out)
    out = cmd(f"{D}/cat.bin test.txt")
    check("Test file" in out and "done" in out, "run the program the board saved, by its path", out)
    out = cmd(f"./{D}/cat.bin test.txt")
    check("Test file" in out and "done" in out, "... and as ./path", out)
    out = cmd("nosuch.bin");          check("nosuch.bin: command not found" in out,
                                            "a name that is neither built in nor a file", out)

    # /bin is the whole of PATH: a bare name is looked for there and nowhere else, and anything
    # with a slash is a path. Both copies are cat.bin, so a wrong lookup runs the wrong copy of a
    # real program -- and fails a check -- rather than executing something that is not code.
    cmd(f"cp {D}/cat.bin {P}")
    out = cmd(f"{P} test.txt");       check(f"{P}: command not found" in out,
                                            "a bare name is not looked for at the root", out)
    out = cmd(f"./{P} test.txt");     check("Test file" in out and "done" in out,
                                            "./name runs the one at the root", out)
    out = cmd("./nosuch.bin");        check("./nosuch.bin: No such file or directory" in out,
                                            "a path that is not there", out)
    cmd(f"rm {P}")
    made_bin = quiet(cmd("mkdir bin"))
    out = cmd(f"cp {D}/cat.bin bin/{P}"); check(quiet(out), "cp into /bin", out)
    out = cmd(f"{P} test.txt");       check("Test file" in out and "done" in out,
                                            "a bare name runs the program in /bin", out)
    cmd(f"rm bin/{P}")
    if made_bin:
        cmd("rmdir bin")

    out = cmd(f"cp test.txt {D}/t2.txt");  check(quiet(out), "cp", out)
    out = cmd(f"cat {D}/t2.txt");          check("Test file" in out, "cat the copy", out)
    out = cmd(f"cp {D}/t2.txt {D}/t2.txt"); check("Device or resource busy" in out,
                                                  "cp of a file onto itself is refused", out)
    out = cmd(f"cat {D}/t2.txt");          check("Test file" in out, "... and does not destroy it", out)
    out = cmd(f"mkdir {D}/sub");           check(quiet(out), "mkdir a subdirectory", out)
    out = cmd(f"cp {D}/t2.txt {D}/sub");   check(quiet(out), "cp into a directory", out)
    out = cmd(f"cat {D}/sub/t2.txt");      check("Test file" in out, "... keeps the name", out)
    out = cmd(f"mv {D}/t2.txt {D}/t3.txt"); check(quiet(out), "mv renames", out)
    out = cmd(f"cat {D}/t2.txt");          check(f"cat: {D}/t2.txt: No such file or directory" in out,
                                                 "the old name is gone", out)
    out = cmd(f"cat {D}/t3.txt");          check("Test file" in out, "the new name has the file", out)
    out = cmd(f"cp {D}/t3.txt {D}/sub/t3.txt")
    out = cmd(f"mv {D}/t3.txt {D}/sub/t3.txt"); check("File exists" in out,
                                                      "mv will not replace an existing file", out)
    out = cmd(f"rm {D}/sub/t3.txt")
    out = cmd(f"mv {D}/t3.txt {D}/sub");   check(quiet(out), "mv into a directory", out)
    out = cmd(f"ls {D}/sub");              check("  t3.txt" in out and "  t2.txt" in out,
                                                 "... and both files are there", out)
    out = cmd(f"rm {D}/sub");              check(f"rm: {D}/sub: Is a directory" in out,
                                                 "rm refuses a directory", out)
    out = cmd(f"rmdir {D}/sub");           check(f"rmdir: {D}/sub: Directory not empty" in out,
                                                 "rmdir refuses one that is not empty", out)
    out = cmd(f"rmdir {D}/sub/t2.txt");    check("Not a directory" in out, "rmdir refuses a file", out)
    out = cmd(f"rm {D}/sub/t2.txt {D}/sub/t3.txt"); check(quiet(out), "rm of two files at once", out)
    out = cmd(f"rmdir {D}/sub");           check(quiet(out), "rmdir of the emptied directory", out)

    out = cmd(f'cp test.txt "{D}/A long name.txt"'); check(quiet(out), "cp to a quoted name", out)
    out = cmd(f'cat "{D}/A long name.txt"');         check("Test file" in out, "cat a quoted name", out)
    out = cmd(f"ls {D}");                            check("10  A long name.txt" in out,
                                                           "ls shows the whole long name", out)
    out = cmd(f'rm "{D}/A long name.txt"');          check(quiet(out), "rm a quoted name", out)

    check(load(fd, tdos, "120000", "l", b"A> ") is not None, "l takes t_dos.bin")
    cmd(f"go leave {D}/left.txt")
    out = cmd(f"cat {D}/left.txt")
    check("left open" in out, "a file a program leaves open is closed, and written, for it", out)

    out = cmd(f"rm {D}/cat.bin {D}/left.txt"); check(quiet(out), "rm the rest", out)
    out = cmd(f"rmdir {D}");               check(quiet(out), "rmdir the test directory", out)
    out = cmd("ls");                       check(D not in out and "test.txt" in out,
                                                 "ls: it is gone, test.txt is not", out)
    out = cmd("cat nosuch.txt");           check("cat: nosuch.txt: No such file or directory" in out,
                                                 "errors are reported as Linux words them", out)

    text = "\r\n".join(log + [f"RESULT shell pass={tally[0]} fail={tally[1]}"])
    return ("shell", tally[0], tally[1]), text, ""


# Suites driven from the host rather than run on the board.
HOST_SUITES = {"shell": shell_suite}


def run_suite(fd, name, timeout):
    """Returns (result_or_None, captured_text, note). The captured text is returned even when
    the suite fails, because what it managed to print before dying is the whole diagnosis --
    an earlier version threw it away and reported only "no RESULT line", which is useless."""
    if name in HOST_SUITES:
        if not to_monitor(fd):
            return None, "", "could not reach the monitor prompt"
        return HOST_SUITES[name](fd, timeout)
    path = f"firmware/tests/t_{name}.bin"
    if not os.path.exists(path):
        return None, "", f"{path} does not exist -- run `sbt tests68k`"
    if not to_monitor(fd):
        return None, "", "could not reach the monitor prompt"
    if name in DOS_SUITES:
        e = start_dos(fd)
        if e:
            return None, "", e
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
