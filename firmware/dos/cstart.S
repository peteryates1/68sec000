| Startup stub for C images on this board.
|
| Linked FIRST, deliberately: the serial loader and the SD boot both jump to the load address,
| so something executable has to be at offset 0.
|
| It does the one thing C cannot do for itself here. The image on disk holds .text, .rodata and
| .data; .bss is NOBITS and therefore absent, so every zero-initialised static would otherwise
| start out holding whatever the SRAM test left behind. FatFs has plenty of those.
|
| Registers are all saved and restored, the same contract hello.S honours, so an image that
| returns leaves the monitor exactly as it found it.

        .text
        .globl  _start
_start:
        movem.l %d0-%d7/%a0-%a6, -(%sp)

        lea     __bss_start, %a0
        lea     __bss_end, %a1
bss_loop:
        cmpa.l  %a1, %a0
        bcc     bss_done
        clr.b   (%a0)+
        bra     bss_loop
bss_done:

        jsr     main
        movem.l (%sp)+, %d0-%d7/%a0-%a6
        rts
