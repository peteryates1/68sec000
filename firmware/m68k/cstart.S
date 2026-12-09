| Entry stub for C images. The serial loader and the SD boot both jump to the load address, so
| something executable has to be at offset 0 -- and it is linked first for exactly that reason.
| It also honours the same contract hello.S does: every register saved and restored, so an image
| that returns leaves the monitor exactly as it found it.
        .text
        .globl  _start
_start:
        movem.l %d0-%d7/%a0-%a6, -(%sp)
        jsr     cmain
        movem.l (%sp)+, %d0-%d7/%a0-%a6
        rts
