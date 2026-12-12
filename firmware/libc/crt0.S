| Startup for C programs ported to the DOS. They are relocatable programs (see dosabi.h): linked
| at 0 by prog.ld, made into Atari-format executables by tools/elf2prg.py, and placed by the DOS.
|
| The DOS calls _start with the basepage at 4(%sp), having cleared the bss. The program's memory is
| everything from the end of its bss to p_hitpa. The top STACK bytes of it become a stack of the
| program's own -- the DOS's, under $180000, is less than 4KB, and a recursive-descent compiler
| needs more -- and the rest is the heap. The stack is painted first so that exit() can say how
| deep it went. TRAP #1 calls run on it too, which is fine: the CPU is in supervisor mode
| throughout, so a trap frame goes wherever %sp points.
|
| exit() leaves through DOS_EXIT, which unwinds to the DOS from any depth, so nothing is saved here.

        .equ    STACK, 32768
        .equ    PAINT, 0x5AA55AA5
        .equ    P_HITPA, 0x04
        .equ    P_BBASE, 0x18
        .equ    P_BLEN, 0x1C

        .text
        .globl  _start
_start:
        move.l  4(%sp), %a0                 | the basepage
        move.l  %a0, __basepage
        move.l  P_BBASE(%a0), %d0
        add.l   P_BLEN(%a0), %d0
        add.l   #15, %d0
        and.l   #-16, %d0
        move.l  %d0, __heap_start           | from the end of the bss, rounded up
        move.l  P_HITPA(%a0), %d1
        and.l   #-4, %d1
        move.l  %d1, __stack_top
        sub.l   #STACK, %d1
        move.l  %d1, __stack_limit
        move.l  %d1, __heap_end
        cmp.l   %d0, %d1
        bcs     nomem                       | not even room for the stack
        move.l  %d1, %a0
        move.l  __stack_top, %a1
        move.l  #PAINT, %d0
1:      move.l  %d0, (%a0)+
        cmpa.l  %a1, %a0
        bcs     1b
        move.l  %a1, %sp
        jsr     __libc_start                | calls main, then exit(); never returns
nomem:  moveq   #-1, %d0                    | the DOS's stack is still the one in use
        rts

        .bss
        .align  2
        .globl  __basepage, __heap_start, __heap_end, __stack_limit, __stack_top
__basepage:     .space  4
__heap_start:   .space  4
__heap_end:     .space  4
__stack_limit:  .space  4
__stack_top:    .space  4
