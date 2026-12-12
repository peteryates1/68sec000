| Read-only bus patterns for t_reads.c. None of these routines writes to the buffer it is given:
| the only bus writes they make are their own register saves, on the stack, nowhere near it.

        .text

| rd_movem(const void *p, unsigned long blocks): blocks x 52 bytes, by MOVEM.L, back to back.
| Thirteen longs per instruction is 26 consecutive data reads with no instruction fetch between
| them -- the densest run of SRAM read cycles the 68000 can make.
        .globl  rd_movem
rd_movem:
        movem.l %d2-%d7/%a2-%a6, -(%sp)     | 11 registers, 44 bytes
        move.l  48(%sp), %a0
        move.l  52(%sp), %d7
        subq.l  #1, %d7
1:      movem.l (%a0)+, %d0-%d6/%a1-%a6     | 13 longs = 52 bytes
        dbra    %d7, 1b
        movem.l (%sp)+, %d2-%d7/%a2-%a6
        rts

| rd_words(const void *p, unsigned long groups): groups x 16 MOVE.W (a0)+. Each is a one-word
| instruction, so the bus alternates an instruction fetch with a data read -- the shape of
| ordinary code, under which the corrupted cells were code being fetched.
        .globl  rd_words
rd_words:
        move.l  4(%sp), %a0
        move.l  8(%sp), %d1
        subq.l  #1, %d1
1:      .rept   16
        move.w  (%a0)+, %d0
        .endr
        dbra    %d1, 1b
        rts

| rd_mixed(const void *p, const void *rom, unsigned long groups): groups x 8 pairs of a read the
| FPGA answers (`rom`, chosen by the caller to hold $FFFF) followed by an SRAM read. The FPGA
| drives the data bus for the first and lets go of it; what the SRAM sees on the bus at the
| start of the next cycle is whatever that left behind.
        .globl  rd_mixed
rd_mixed:
        move.l  4(%sp), %a0
        move.l  8(%sp), %a1
        move.l  12(%sp), %d1
        subq.l  #1, %d1
1:      .rept   8
        move.w  (%a1), %d0
        move.w  (%a0)+, %d0
        .endr
        dbra    %d1, 1b
        rts
