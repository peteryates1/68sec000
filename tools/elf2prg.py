#!/usr/bin/env python3
"""Make a relocatable DOS program -- an Atari ST executable, see firmware/dos/dosabi.h -- from a
GCC link.

    elf2prg.py program.elf program

The ELF must be linked at address 0, with its entry point at 0, and with --emit-relocs (gcc -Wl,-q)
so that it still records every place the linker wrote an address. Those are what the fixup list
is made of: each R_68K_32 against a symbol inside the program becomes a fixup, and the loader adds
the program's address to that longword. PC-relative relocations need nothing, and a 32-bit one
against an absolute symbol (an I/O register, a constant from the link script) must not be
touched. A 16- or 8-bit absolute reference to the program itself cannot be relocated at all in
this format, so it is an error, as is anything at an odd address or outside the loaded image.

Every allocated section that has contents goes in, from 0 up: the read-only part is the text, and
the first writable section starts the data. The sections without contents (the bss) must come
last, and only their size is recorded. There is no symbol table.
"""
import struct
import sys

SHT_PROGBITS, SHT_SYMTAB, SHT_RELA, SHT_NOBITS, SHT_REL = 1, 2, 4, 8, 9
SHF_WRITE, SHF_ALLOC = 1, 2
SHN_UNDEF, SHN_ABS = 0, 0xFFF1
R_68K_NONE, R_68K_32, R_68K_16, R_68K_8, R_68K_PC32, R_68K_PC16, R_68K_PC8 = range(7)
MAGIC, HDR = 0x601A, 28


def die(msg):
    sys.exit("elf2prg: " + msg)


def main(argv):
    if len(argv) != 3:
        die("usage: elf2prg.py <program.elf> <program>")
    raw = open(argv[1], "rb").read()
    if raw[:4] != b"\x7fELF" or raw[4] != 1 or raw[5] != 2:
        die("not a 32-bit big-endian ELF file")
    (e_type, e_machine, _, e_entry, _, e_shoff, _, _, _, _, e_shentsize, e_shnum,
     e_shstrndx) = struct.unpack_from(">HHIIIIIHHHHHH", raw, 16)
    if e_machine != 4:
        die("not an m68k ELF file")
    if e_entry != 0:
        die("the entry point is at $%X, not 0: link the startup code first" % e_entry)
    secs = []
    for i in range(e_shnum):
        secs.append(struct.unpack_from(">IIIIIIIIII", raw, e_shoff + i * e_shentsize))
    strtab = secs[e_shstrndx]

    def name(sec):
        o = strtab[4] + sec[0]
        return raw[o:raw.index(b"\0", o)].decode()

    alloc = sorted((s for s in secs if s[2] & SHF_ALLOC and s[5]), key=lambda s: s[3])
    image_end = 0
    data_start = None
    bss_end = 0
    for s in alloc:
        nm, typ, flags, addr, size = name(s), s[1], s[2], s[3], s[5]
        if typ == SHT_NOBITS:
            bss_end = max(bss_end, addr + size)
            continue
        if bss_end:
            die("%s has contents but comes after the bss" % nm)
        if flags & SHF_WRITE and data_start is None:
            data_start = addr
        image_end = max(image_end, addr + size)
    image = bytearray(image_end)
    for s in alloc:
        if s[1] != SHT_NOBITS:
            image[s[3]:s[3] + s[5]] = raw[s[4]:s[4] + s[5]]
    if len(image) & 1:
        image.append(0)
    tlen = len(image) if data_start is None else data_start
    if tlen & 1:
        die("the data starts at an odd address, $%X" % tlen)
    dlen = len(image) - tlen
    blen = max(0, bss_end - len(image))
    blen += blen & 1

    loaded = {i for i, s in enumerate(secs) if s[2] & SHF_ALLOC and s[1] != SHT_NOBITS}
    fixups = set()
    for s in secs:
        if s[1] == SHT_REL:
            die("%s: REL relocations; expected RELA" % name(s))
        if s[1] != SHT_RELA or s[7] not in loaded:
            continue
        symtab = secs[s[6]]
        for o in range(s[4], s[4] + s[5], 12):
            r_offset, r_info, _ = struct.unpack_from(">IIi", raw, o)
            typ, sym = r_info & 0xFF, r_info >> 8
            if typ in (R_68K_NONE, R_68K_PC32, R_68K_PC16, R_68K_PC8):
                continue
            st_name, st_value, _, _, _, st_shndx = struct.unpack_from(
                ">IIIBBH", raw, symtab[4] + sym * 16)
            if sym == 0 or st_shndx in (SHN_ABS, SHN_UNDEF):
                continue                     # an absolute value, or an undefined weak symbol
            if typ != R_68K_32:
                die("relocation type %d at $%X in %s cannot be relocated in this format"
                    % (typ, r_offset, name(secs[s[7]])))
            if r_offset & 1 or r_offset + 4 > len(image):
                die("a fixup at $%X is odd or outside the image" % r_offset)
            fixups.add(r_offset)

    fix = bytearray()
    last = None
    for off in sorted(fixups):
        if last is None:
            fix += struct.pack(">I", off)
        else:
            d = off - last
            if d < 4:
                die("fixups overlap at $%X" % off)
            while d > 254:
                fix.append(1)
                d -= 254
            fix.append(d)
        last = off
    if last is None:
        fix += struct.pack(">I", 0)
    else:
        fix.append(0)

    hdr = struct.pack(">HIIIIIIH", MAGIC, tlen, dlen, blen, 0, 0, 0, 0)
    assert len(hdr) == HDR
    with open(argv[2], "wb") as f:
        f.write(hdr + image + fix)
    print("%s: text %d, data %d, bss %d, %d fixups, %d bytes"
          % (argv[2], tlen, dlen, blen, len(fixups), HDR + len(image) + len(fix)))


if __name__ == "__main__":
    main(sys.argv)
