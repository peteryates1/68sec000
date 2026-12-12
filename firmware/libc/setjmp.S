| setjmp and longjmp for the ported-program C library. A jmp_buf holds the return address, then
| %d2-%d7 and %a2-%a7 -- the registers a C function must find as it left them. longjmp puts the
| stack pointer back to where it was inside setjmp, over that call's own return address, so its
| rts lands after the setjmp call with %d0 = val (1 if val was 0).

        .text
        .globl  setjmp
setjmp:
        move.l  4(%sp), %a0
        move.l  (%sp), (%a0)+
        movem.l %d2-%d7/%a2-%a7, (%a0)
        moveq   #0, %d0
        rts

        .globl  longjmp
longjmp:
        move.l  4(%sp), %a0
        move.l  8(%sp), %d0
        bne     1f
        moveq   #1, %d0
1:      move.l  (%a0)+, %a1
        movem.l (%a0), %d2-%d7/%a2-%a7
        move.l  %a1, (%sp)
        rts
