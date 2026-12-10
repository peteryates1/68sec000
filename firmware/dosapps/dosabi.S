| The DOS system call shim, linked into every program.
|
|   long dos_call(long fn, long d1, void *a0, long d2);
|
| The DOS's handler saves and restores the whole register set, so the only thing that comes back
| is %d0 -- which is exactly where the C ABI wants a return value, so no wrapper is needed on
| the way out. %d2 is callee-saved in the m68k ABI and the call uses it as an argument register,
| hence the save around the trap.

        .text
        .globl  dos_call
dos_call:
        move.l  %d2, -(%sp)          | everything below is +4 because of this push
        move.l  8(%sp), %d0          | function number
        move.l  12(%sp), %d1
        move.l  16(%sp), %a0
        move.l  20(%sp), %d2
        trap    #1
        move.l  (%sp)+, %d2
        rts
