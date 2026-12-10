| TRAP #1 entry: the DOS system call.
|
| The 68000 arrives here in supervisor mode with SR and PC pushed. Everything the program had in
| its registers is saved into a frame and a POINTER to that frame is handed to C, which is what
| makes the whole register set usable as an ABI without any of it being special-cased here: the
| dispatcher reads its arguments out of the frame and writes the result back into the caller's
| saved %d0, and the restore on the way out delivers it.
|
| `movem.l <list>,-(%sp)` leaves the registers at increasing addresses in the order d0..d7,
| a0..a6, so the C side sees a plain 15-element array and needs no knowledge of the encoding.
|
| There is only one stack to worry about. The ROM puts the CPU in supervisor mode at reset and
| nothing lowers it, so a TRAP from supervisor mode stays on the same stack -- no USP/SSP
| switching, and a C dispatcher can simply be called.

        .text
        .globl  trap1_entry
trap1_entry:
        movem.l %d0-%d7/%a0-%a6, -(%sp)
        move.l  %sp, -(%sp)          | the frame pointer, as dos_syscall's argument
        jsr     dos_syscall
        addq.l  #4, %sp
        movem.l (%sp)+, %d0-%d7/%a0-%a6
        rte
