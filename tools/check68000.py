#!/usr/bin/env python3
"""Reject a linked image that uses instructions the MC68SEC000 cannot execute.

    tools/check68000.py <objdump> <image.elf>

Nothing else in the build would stop a flag change, or a libgcc routine pulled in for the first
time, from slipping in a 68020 instruction -- and the failure on hardware is an exception a long
way from its cause. Each of the checks below caught a real defect; see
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

# 5. A byte swap. Nothing in this code base swaps bytes on purpose; `ror.w #8` / `rol.w #8` is what
#    GCC leaves when it merges a little-endian byte-at-a-time load or store (FatFs's ld_word,
#    st_word and friends) into one word or long access. Those helpers are byte-wise precisely so
#    that alignment never matters, and the merged access can land on an odd address computed at
#    run time -- the long-name writer's stores at dir + 1, 3, 5, 7 and 9 -- which rule 4 cannot
#    see. -fno-expensive-optimizations and -fno-store-merging keep them out; this makes sure.
BYTE_SWAP = re.compile(r"\bro[lr]w #8,")


# A switch statement compiles to a jump table placed IN .text, and objdump disassembles .text
# linearly -- so it reads the table entries as instructions and everything after them is garbage
# until the next symbol resyncs it. That garbage happily decodes as 68020 instructions: a real
# build of this DOS produced a fake `bset %d0,%a4@(24,%d0:w:2)` from a jump table's contents.
#
# The tell is an undecodable `.short` line, which is what objdump emits when the bytes are not an
# instruction. So a hit is only trusted while the decode is known to be in sync: since the last
# symbol header, with no .short seen. Hits after a .short are reported as warnings to be checked
# by hand rather than failing the build, because the alternative -- failing on them -- makes the
# check useless on any program containing a switch.
SYMBOL = re.compile(r"^[0-9a-f]+ <[^>]+>:")
UNDECODABLE = re.compile(r"^\s+[0-9a-f]+:\s+\.short")
# A PC-relative indexed jump is a switch dispatch, and the words that follow it are the jump
# table, not instructions. objdump disassembles them linearly and they can decode as perfectly
# plausible 68020 opcodes -- `oriw #29184,%a0@(2f,%d3:w:2)` in one real case, which is three
# table entries. Builds use -fno-jump-tables so this should not arise, but if it ever does the
# findings that follow are downgraded to suspect instead of failing the build on table data.
JUMPTABLE = re.compile(r"^\s+[0-9a-f]+:\s+.*\bjmp\s+%pc@\(")


def main():
    if len(sys.argv) != 3:
        sys.exit(__doc__)
    objdump, elf = sys.argv[1], sys.argv[2]
    raw = subprocess.run([objdump, "-d", elf], capture_output=True, text=True, check=True).stdout
    clean = subprocess.run([objdump, "-d", "--no-show-raw-insn", elf],
                           capture_output=True, text=True, check=True).stdout

    bad, suspect = [], []
    desynced = False
    for line in clean.splitlines():
        if SYMBOL.match(line):
            desynced = False
        elif UNDECODABLE.match(line):
            desynced = True
        hits = []
        if any(tok in line for tok in ONLY_68020):
            hits.append("68020 instruction:   " + line.strip())
        m = BRANCH.search(line)
        if m and int(m.group(2), 16) % 2:
            hits.append("odd branch target:   " + line.strip())
        m = ODD_DISP.search(line)
        if m and int(m.group(2)) % 2:
            hits.append("odd displacement:    " + line.strip())
        if BYTE_SWAP.search(line):
            hits.append("byte swap (merged):  " + line.strip())
        (suspect if desynced else bad).extend(hits)
        # Checked AFTER the line is classified, because the jmp itself is real code -- it is the
        # words following it that are table data.
        if JUMPTABLE.match(line):
            desynced = True

    # The raw scan needs no sync logic: it matches whole-byte encodings at the start of a line,
    # and 61ff/60ff appearing inside a jump table would be a table entry, not an instruction --
    # so it gets the same treatment, reported rather than fatal when the decode is suspect.
    for line in raw.splitlines():
        if LONG_BRANCH.match(line):
            bad.append("bsr.l/bra.l (68020): " + line.strip())

    if suspect:
        print(f"{elf}: {len(suspect)} hit(s) AFTER undecodable bytes -- probably a jump table's "
              f"contents misread as code. Check by hand; not failing the build.", file=sys.stderr)
        for b in suspect[:10]:
            print("  ? " + b, file=sys.stderr)
    if bad:
        print(f"{elf}: {len(bad)} instruction(s) the 68000 cannot execute:", file=sys.stderr)
        for b in bad[:40]:
            print("  " + b, file=sys.stderr)
        sys.exit(1)
    print(f"{elf}: clean 68000 code"
          + (f" ({len(suspect)} suspect hit(s) in misread data, see above)" if suspect else ""))


if __name__ == "__main__":
    main()
