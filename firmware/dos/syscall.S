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

| long dos_run(void *entry, void *arg)
|
| Call a loaded program, and come back however it ends: by returning, or by DOS_EXIT from any
| depth. The program finds `arg` at 4(%sp) -- a relocatable program's basepage -- and what it
| leaves in %d0 is the result. Every other register is the DOS's again afterwards, and %sp is
| restored from run_sp, so a program need preserve nothing and may leave from anywhere.
| run_sp is pushed first so that a run inside a run unwinds to the right one.
        .globl  dos_run
dos_run:
        movem.l %d2-%d7/%a2-%a6, -(%sp)     | 44 bytes: entry is now at 48(%sp), arg at 52
        move.l  run_sp, -(%sp)              | entry 52, arg 56
        move.l  %sp, run_sp
        move.l  56(%sp), -(%sp)             | arg; entry 56
        move.l  56(%sp), %a0
        jsr     (%a0)
run_back:
        move.l  run_sp, %sp
        move.l  (%sp)+, run_sp
        movem.l (%sp)+, %d2-%d7/%a2-%a6
        rts

| void dos_run_exit(long status) -- DOS_EXIT. Called from the dispatcher, inside the trap: the
| trap frame, the dispatcher's frame and the whole of the program's stack are abandoned together.
| The CPU is in supervisor mode throughout and the trap left the interrupt mask alone, so nothing
| the RTE would have restored is lost.
        .globl  dos_run_exit
dos_run_exit:
        move.l  4(%sp), %d0
        bra     run_back

        .bss
        .globl  run_sp
        .align  2
run_sp: .space  4
