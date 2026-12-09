#!/usr/bin/env python3
"""Reject a linked image that uses instructions the MC68SEC000 cannot execute.

    tools/check68000.py <objdump> <image.elf>

Nothing else in the build would stop a flag change, or a libgcc routine pulled in for the first
time, from slipping in a 68020 instruction -- and the failure on hardware is an exception a long
way from its cause. Each of the four checks below caught a real defect during bring-up; see
docs/board-notes.md.
"""

import re
import subprocess
import sys

# 1. Instructions the 68020 added. NOTE that a long index register, %a0@(0,%d1:l), is LEGAL on
#    the 68000: the brief-format extension word has always carried a word/long bit for the index.
#    What the 68020 added was the FULL extension word -- base displacement, memory indirect and
#    the scale factor. So this looks for the SCALE, ":l:4" and friends, not for ":l". A check
#    written against ":l" rejects correct code, which cost a false positive to learn.
ONLY_68020 = (":w:2", ":w:4", ":w:8", ":l:2", ":l:4", ":l:8",
              "mulsl ", "mulul ", "divsl ", "divul ",
              "bfextu", "bfexts", "bfins", "bfclr", "bfset", "bftst",
              "extbl", "linkl", "rtd ", "pack ", "unpk ", "moves ", "cas ", "cmp2", "chk2")

# 2. The raw encodings 61FF and 60FF: BSR and BRA with a 32-bit displacement, 68020 only.
#    libgcc's __umodsi3 and __modsi3 reach __udivsi3 that way. On a 68000, 61FF decodes as BSR
#    with an 8-bit displacement of -1 -- a branch to an odd address, which takes an address
#    error inside a routine that looks innocent. firmware/dos/m68kdiv.c keeps them out.
LONG_BRANCH = re.compile(r"^\s+[0-9a-f]+:\s+(61|60)ff\b")

# 3. A branch whose target address is odd can never be correct.
BRANCH = re.compile(r"\b(bsr|bra|bhi|bls|bcc|bcs|bne|beq|bvc|bvs|bpl|bmi|bge|blt|bgt|ble)"
                    r"[swl]?\s+([0-9a-f]+)\b")

# 4. A word or long access at an odd displacement from an address register. This is what GCC's
#    bswap pass produced from FatFs's byte-assembly loaders before -fno-expensive-optimizations
#    disabled it: arithmetically correct, but misaligned, and the 68000 faults where the 68020
#    would not.
ODD_DISP = re.compile(r"(move|cmpi|cmp|tst|add|sub|and|or)[wl] .*%a[0-9]@\((\d+)\)")


def main():
    if len(sys.argv) != 3:
        sys.exit(__doc__)
    objdump, elf = sys.argv[1], sys.argv[2]
    raw = subprocess.run([objdump, "-d", elf], capture_output=True, text=True, check=True).stdout
    clean = subprocess.run([objdump, "-d", "--no-show-raw-insn", elf],
                           capture_output=True, text=True, check=True).stdout

    bad = []
    for line in clean.splitlines():
        if any(tok in line for tok in ONLY_68020):
            bad.append("68020 instruction:   " + line.strip())
        m = BRANCH.search(line)
        if m and int(m.group(2), 16) % 2:
            bad.append("odd branch target:   " + line.strip())
        m = ODD_DISP.search(line)
        if m and int(m.group(2)) % 2:
            bad.append("odd displacement:    " + line.strip())
    for line in raw.splitlines():
        if LONG_BRANCH.match(line):
            bad.append("bsr.l/bra.l (68020): " + line.strip())

    if bad:
        print(f"{elf}: {len(bad)} instruction(s) the 68000 cannot execute:", file=sys.stderr)
        for b in bad[:40]:
            print("  " + b, file=sys.stderr)
        sys.exit(1)
    print(f"{elf}: clean 68000 code")


if __name__ == "__main__":
    main()
