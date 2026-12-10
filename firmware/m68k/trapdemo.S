| Proof that loaded code can own an exception vector -- the entire point of remapping RAM to
| zero. Before the remap this program could not exist: the vector table was ROM.
|
| It installs its own TRAP #1 handler, executes TRAP #1, and restores the old vector on the way
| out. TRAP #1 is the vector a DOS would claim for its system calls, exactly as CP/M-68K's BDOS
| did, so this is the mechanism rather than a toy.
|
| The vector is written through $100084, not $000084. Those are the same cells, but $100000 is
| not region 0 and so is exempt from the vector write protection -- which is what makes the
| protection usable rather than something to be switched off and forgotten.

        .equ    IOBASE,    0xF00000
        .equ    UDATA,     1
        .equ    USTAT,     3
        .equ    TXBUSY,    1
        .equ    VEC_TRAP1, 0x100084  | vector 33 = 33 * 4 = $84, via the alias

        .text
        .globl  _start

_start:
        movem.l %d0-%d7/%a0-%a6, -(%sp)
        lea     IOBASE, %a6

        move.l  VEC_TRAP1, -(%sp)    | keep the ROM's handler to put back
        move.l  #my_trap, VEC_TRAP1

        lea     msg_installed, %a0
        bsr     puts
        move.l  #my_trap, %d0
        bsr     puthex32
        lea     crlf, %a0
        bsr     puts

        trap    #1                   | into our own handler, via RAM at $000084

        lea     msg_back, %a0
        bsr     puts

        move.l  (%sp)+, VEC_TRAP1    | leave the table as we found it
        movem.l (%sp)+, %d0-%d7/%a0-%a6
        rts

| Entered in supervisor mode with the SR and PC on the stack; rte returns to the instruction
| after the TRAP.
my_trap:
        lea     IOBASE, %a6
        lea     msg_trap, %a0
        bsr     puts
        rte

putc:
        btst    #TXBUSY, USTAT(%a6)
        bne     putc
        move.b  %d0, UDATA(%a6)
        rts
puts:
        move.b  (%a0)+, %d0
        beq     puts_done
        bsr     putc
        bra     puts
puts_done:
        rts
puthex4:
        and.b   #0x0F, %d0
        add.b   #0x30, %d0
        cmp.b   #0x39, %d0
        bls     ph4
        add.b   #7, %d0
ph4:    bra     putc
puthex8:
        move.l  %d0, -(%sp)
        lsr.b   #4, %d0
        bsr     puthex4
        move.l  (%sp)+, %d0
        bra     puthex4
puthex16:
        move.l  %d0, -(%sp)
        lsr.w   #8, %d0
        bsr     puthex8
        move.l  (%sp)+, %d0
        bra     puthex8
puthex32:
        move.l  %d0, -(%sp)
        swap    %d0
        bsr     puthex16
        move.l  (%sp)+, %d0
        bra     puthex16

crlf:          .asciz "\r\n"
msg_installed: .asciz "installed my own TRAP #1 handler at "
msg_trap:      .asciz "  -> in MY handler, reached through RAM at $000084\r\n"
msg_back:      .asciz "rte came back; vector restored\r\n"
        .even
