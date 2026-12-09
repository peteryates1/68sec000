| A demo image for the serial loader -- the smallest thing that proves the whole path rather
| than just part of it.
|
| Loaded with `sbt loadDemo` (or tools/m68kload.py --run), which pushes it into SRAM and then
| `G`s it. What it prints distinguishes three failures a bare "hello" could not:
|
|   - It reports its OWN address, recovered from the stack via bsr, so a loader that wrote the
|     image to the wrong place, or an image linked for the wrong address, shows up as a wrong
|     number instead of as silence.
|   - It sums 1..100 in a loop, which is a known answer ($13BA): arithmetic, branches and a
|     counter all running out of SRAM rather than out of the FPGA's M9K.
|   - It returns with rts, so cmd_g's "returned" proves the stack survived.
|
| Self-contained: it does not call into the boot ROM, because ROM addresses move whenever the
| monitor is rebuilt and a demo that depends on them would be a trap. It does assume the monitor
| left it a usable stack.
|
| Linked at $100000 by ram.ld. Every register it touches is saved and restored, so the monitor
| is untouched when it comes back.

        .equ    IOBASE, 0xF00000
        .equ    UDATA,  1
        .equ    USTAT,  3
        .equ    TXBUSY, 1

        .text
        .globl  _start

_start:
        movem.l %d0-%d7/%a0-%a6, -(%sp)
        lea     IOBASE, %a6

        lea     msg_hello, %a0
        bsr     puts
        bsr     h_here               | the return address IS this instruction's successor
h_here:
        move.l  (%sp)+, %d0
        sub.l   #h_here-_start, %d0  | the assembler knows the offset; do not guess at it
        bsr     puthex24
        lea     crlf, %a0
        bsr     puts

        lea     msg_sum, %a0
        bsr     puts
        moveq   #0, %d1
        moveq   #1, %d2
h_loop:
        add.l   %d2, %d1
        addq.l  #1, %d2
        cmp.l   #100, %d2
        ble     h_loop
        move.l  %d1, %d0
        bsr     puthex16
        lea     crlf, %a0
        bsr     puts

        movem.l (%sp)+, %d0-%d7/%a0-%a6
        rts

| ---- console primitives, same shape as the monitor's ----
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
        bls     puthex4_out
        add.b   #7, %d0
puthex4_out:
        bra     putc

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

puthex24:
        move.l  %d0, -(%sp)
        swap    %d0
        bsr     puthex8
        move.l  (%sp)+, %d0
        bra     puthex16

crlf:       .asciz "\r\n"
msg_hello:  .asciz "hello from SRAM, running at "
msg_sum:    .asciz "sum 1..100 = "
        .even
