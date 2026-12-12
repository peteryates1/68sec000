#!/usr/bin/env python3
"""Put programs onto the SD card through the DOS, the way a person at its prompt would: each file
goes over the serial line with the shell's `l` and onto the card with `save`.

    tools/dosput.py firmware/dosapps/cat.bin firmware/tests/t_dos.bin     # into /bin
    tools/dosput.py --dir games rogue.bin                                  # into /games
    tools/dosput.py --dir / notes.txt                                      # the root

Nothing on the host touches the card. The board's own FatFs writes every byte, so a file put
here is exactly what the DOS will read back later, and no PC card reader is involved. Each file
is staged at $120000, where programs link, so anything up to 256KB fits. If the board is at the
monitor the DOS is started from firmware/dos/dos.bin; either way it is left at its prompt.
`sbt installApps` runs this with the programs the build makes.
"""
import argparse, os, sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from boardlib import open_board, where, start_dos, dos_cmd, load

PROG_BASE = "120000"
PROG_MAX = 0x40000          # DOS_PROG_MAX in firmware/dos/dosabi.h


def main():
    ap = argparse.ArgumentParser(description=__doc__,
                                 formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("files", nargs="+", help="files to copy onto the card")
    ap.add_argument("--dir", default="bin", help="directory on the card (default bin; / for the root)")
    args = ap.parse_args()

    d = args.dir.strip("/")
    todo = []
    for f in args.files:
        if not os.path.isfile(f):
            sys.exit(f"{f}: no such file")
        n = os.path.getsize(f)
        if not 0 < n <= PROG_MAX:
            sys.exit(f"{f}: {n} bytes -- it has to be 1..{PROG_MAX} to stage at ${PROG_BASE}")
        name = os.path.basename(f)
        if '"' in name or '"' in d:
            sys.exit(f"{name}: a double quote cannot be typed at the shell")
        todo.append((f, n, name, f"{d}/{name}" if d else name))

    fd = open_board()
    try:
        w = where(fd)
        if w == "mon":
            e = start_dos(fd)
            if e:
                sys.exit(e)
        elif w != "dos":
            sys.exit("no prompt from the board")

        if d:
            out = dos_cmd(fd, f'mkdir "{d}"')
            if out.strip() and "File exists" not in out:
                sys.exit(f"mkdir {d}: {out.strip()}")

        for f, n, name, path in todo:
            if load(fd, f, PROG_BASE, "l", b"A> ") is None:
                sys.exit(f"{f}: the board did not take it with a verified checksum")
            out = dos_cmd(fd, f'save "{path}"', 60.0)
            if f"saved {n} bytes from 00{PROG_BASE}" not in out:
                sys.exit(f"{path}: save failed: {out.strip()}")

        # The sizes as the card's directory now reports them, read back through FatFs.
        out = dos_cmd(fd, f'ls "{d}"' if d else "ls")
        bad = [path for _, n, name, path in todo if f"{n}  {name}\n" not in out.replace("\r", "")]
        for _, n, _, path in todo:
            print(f"  {path:32s} {n:7d} bytes" + ("   NOT LISTED" if path in bad else ""))
        if bad:
            sys.exit("ls does not show " + ", ".join(bad) + " at the size sent:\n" + out)
    finally:
        os.close(fd)


if __name__ == "__main__":
    main()
