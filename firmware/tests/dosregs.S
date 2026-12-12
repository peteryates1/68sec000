| long dos_call_regs(long fn, long d1, void *a0, long d2, unsigned long after[14]);
|
| Makes one DOS call with every register the caller does not pass loaded with a known pattern,
| then stores d1-d7 and a0-a6 as the call left them into after[0..13]. dosabi.h promises that
| every register but %d0 survives a call, and dos_call cannot show that: the compiler owns
| those registers around it. The crashes the DOS_READ hunt kept hitting were saved registers and
| return addresses replaced in a stack frame, which is exactly what this would see.

        .text
        .globl  dos_call_regs
dos_call_regs:
        movem.l %d2-%d7/%a2-%a6, -(%sp)   | 11 longs: fn is now at 48(%sp), after[] at 64
        move.l  64(%sp), -(%sp)           | keep after[] on the stack; all offsets +4 from here
        move.l  52(%sp), %d0              | fn
        move.l  56(%sp), %d1
        movea.l 60(%sp), %a0
        move.l  64(%sp), %d2
        move.l  #0xD3D3D3D3, %d3
        move.l  #0xD4D4D4D4, %d4
        move.l  #0xD5D5D5D5, %d5
        move.l  #0xD6D6D6D6, %d6
        move.l  #0xD7D7D7D7, %d7
        movea.l #0xA1A1A1A1, %a1
        movea.l #0xA2A2A2A2, %a2
        movea.l #0xA3A3A3A3, %a3
        movea.l #0xA4A4A4A4, %a4
        movea.l #0xA5A5A5A5, %a5
        movea.l #0xA6A6A6A6, %a6
        trap    #1
        move.l  %a1, -(%sp)               | free %a1 to address after[]
        movea.l 4(%sp), %a1
        movem.l %d1-%d7/%a0, (%a1)        | after[0..7]  = d1..d7, a0
        move.l  (%sp)+, 32(%a1)           | after[8]     = a1
        movem.l %a2-%a6, 36(%a1)          | after[9..13] = a2..a6
        addq.l  #4, %sp
        movem.l (%sp)+, %d2-%d7/%a2-%a6
        rts
