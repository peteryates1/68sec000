| bus_burst(in, out1, out2): the exact access pattern that came back wrong in dir_next.
|
| dir_next saved six registers with MOVEM, ran, and restored them with MOVEM (sp)+; two of the
| six longs came back with a wrong low byte, and no write in between carried the bad values.
| This reproduces the push and the pop with nothing else around it -- no FatFs, no SD, no C --
| and reads the frame back TWICE: once in place, once with the real post-increment pop. That
| split is the point. Read #1 wrong and read #2 right means a transient read glitch; both wrong
| the same way means the cell itself changed.
|
| Every register the popped values land in is cleared first, so a read that never happened can
| never pass by coincidence.

        .text
        .globl  bus_burst
bus_burst:
        movem.l %d2-%d7/%a2-%a6, -(%sp)     | 11 callee-saved registers, 44 bytes
        move.l  48(%sp), %a0                | in
        move.l  52(%sp), %a4                | out1
        move.l  56(%sp), %a5                | out2

        movem.l (%a0), %d2-%d5/%a2-%a3
        movem.l %d2-%d5/%a2-%a3, -(%sp)     | the push under test

        moveq   #0, %d2
        moveq   #0, %d3
        moveq   #0, %d4
        moveq   #0, %d5
        sub.l   %a2, %a2
        sub.l   %a3, %a3
        movem.l (%sp), %d2-%d5/%a2-%a3      | read #1, in place
        movem.l %d2-%d5/%a2-%a3, (%a4)

        moveq   #0, %d2
        moveq   #0, %d3
        moveq   #0, %d4
        moveq   #0, %d5
        sub.l   %a2, %a2
        sub.l   %a3, %a3
        movem.l (%sp)+, %d2-%d5/%a2-%a3     | read #2: the real pop, as dir_next does it
        movem.l %d2-%d5/%a2-%a3, (%a5)

        movem.l (%sp)+, %d2-%d7/%a2-%a6
        rts
