#!/usr/bin/env python3
"""Build the C library for hcc's programs (firmware/hcclib) on the board, with the board's own
hcc, top, jas and ar from /bin, and install it: the headers in /usr/include, crt0.o and libc.a in
/usr/lib, and the sources in /usr/src/libc, so the board can build it again for itself.

    tools/hcclib.py            after `sbt installApps`, which puts the tools in /bin

Nothing is compiled on the host. The sources go over the serial line as dosput.py sends files,
and every object is made on the board -- about ten minutes. `sbt installHcclib` runs this. The
`hcclib` suite of tools/runtests.py builds the library the same way, from these lists, and then
runs its tests.
"""
import os, sys, time

HERE = os.path.dirname(os.path.abspath(__file__))
LIB = os.path.join(os.path.dirname(HERE), "firmware", "hcclib")
C_UNITS = ["main", "io", "stdio", "printf", "fcvt", "scanf", "atof", "string", "ctype", "malloc",
           "stdlib"]
S_UNITS = ["lmath", "fpmath", "setjmp", "dos"]
MAXLINE = 200       # the shell takes 255 characters; a longer ar line is split across several


def headers():
    return sorted(h for h in os.listdir(os.path.join(LIB, "include")) if h.endswith(".h"))


def files(src, inc):
    """(host path, card path) for every source and header."""
    out = [(os.path.join(LIB, f"{u}.c"), f"{src}/{u}.c") for u in C_UNITS]
    out += [(os.path.join(LIB, f"{u}.s"), f"{src}/{u}.s") for u in S_UNITS + ["crt0"]]
    out += [(os.path.join(LIB, "include", h), f"{inc}/{h}") for h in headers()]
    return out


def steps(tools, src, inc, lib):
    """The commands that build crt0.o and libc.a into lib from the sources in src. tools is the
    directory the tools are run from, with its slash, or "" for /bin."""
    t = lambda name: tools + name
    cmds = []
    for u in C_UNITS:
        cmds += [f"{t('hcc')} -I{inc} {src}/{u}.c", f"{t('top')} {src}/{u}.s {src}/{u}2.s",
                 f"{t('jas')} -o {src}/{u}.o {src}/{u}2.s"]
    for u in S_UNITS:
        cmds.append(f"{t('jas')} -o {src}/{u}.o {src}/{u}.s")
    cmds.append(f"{t('jas')} -o {lib}/crt0.o {src}/crt0.s")
    line = f"{t('ar')} rc {lib}/libc.a"         # r appends what the archive lacks, in order
    for o in [f"{src}/{u}.o" for u in C_UNITS + S_UNITS]:
        if len(line) + 1 + len(o) > MAXLINE:
            cmds.append(line)
            line = f"{t('ar')} rc {lib}/libc.a"
        line += " " + o
    cmds.append(line)
    return cmds


def scratch(src):
    """What steps() leaves in src besides the sources."""
    return [f"{src}/{u}{x}" for u in C_UNITS for x in (".s", "2.s", ".o")] + \
           [f"{src}/{u}.o" for u in S_UNITS]


def main():
    sys.path.insert(0, HERE)
    from boardlib import open_board, where, start_dos, dos_cmd, load
    src, inc, lib = "/usr/src/libc", "/usr/include", "/usr/lib"
    fd = open_board()
    w = where(fd)
    if w == "mon":
        e = start_dos(fd)
        if e:
            sys.exit(e)
    elif w != "dos":
        sys.exit("no prompt from the board")
    for d in ("/usr", "/usr/src", src, inc, lib):
        dos_cmd(fd, f"mkdir {d}")
    for path, card in files(src, inc):
        if load(fd, path, "120000", "l", b"A> ") is None:
            sys.exit(f"{path}: did not load")
        out = dos_cmd(fd, f"save {card}", 60)
        if "saved" not in out:
            sys.exit(f"save {card}: {out.strip()}")
        print(f"  {card}")
    dos_cmd(fd, f"rm {lib}/libc.a")
    start = time.monotonic()
    for c in steps("", src, inc, lib):
        t = time.monotonic()
        out = dos_cmd(fd, c, 600).strip()
        print(f"  {time.monotonic() - t:5.1f}s  {c}")
        if out:
            sys.exit(f"{c}:\n{out}")
    print(f"  built in {time.monotonic() - start:.0f}s")
    for f in scratch(src):
        dos_cmd(fd, f"rm {f}")
    print(dos_cmd(fd, f"ls {lib}").replace("\r", ""), end="")


if __name__ == "__main__":
    main()
