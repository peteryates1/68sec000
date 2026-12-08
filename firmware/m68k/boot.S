| 68sec000 boot ROM -- stage 1: prove the CPU runs, with no dependence on SRAM.
|
| This deliberately uses NO STACK: no bsr, no jsr, no push, no link. That is the whole point of
| this stage. The CPU's reset sequence fetches the initial SSP from $000000 and the initial PC
| from $000004, both out of this ROM, so the vector table alone does not touch RAM -- but the
| first `bsr` would, and if the SRAM path were wrong the failure would be indistinguishable from
| a broken ROM read, a bad /DTACK, or a dead UART. Keeping the stack out of stage 1 means a
| banner on the terminal proves, on its own: reset sequencing, the CPU clock, ROM reads through
| the FPGA's M9K, /DTACK termination, address decode, and UART writes.
|
| Stage 2 (the monitor) is where the stack and the SRAM come in, and by then a silent board means
| the SRAM, because everything else has already spoken.
|
| GNU as syntax: `|` starts a comment, registers take a % prefix. Assembled with -m68000.

        .equ    IOBASE,  0xF00000   | region $F -- see M68kGlueTop's decode
        .equ    UDATA,   1          | $F00001: odd, so a byte access lands on /LDS and D7-D0
        .equ    USTAT,   3          | $F00003: bit 0 = RX ready, bit 1 = TX busy
        .equ    TXBUSY,  1
        .equ    SRAMTOP, 0x180000   | top of the 512KB window at $100000 -- stage 2 uses it

        .text
        .globl  _start

| ---- exception vector table ----
| Only the two the reset sequence actually reads. The rest of the table is whatever the ROM
| image holds, which is fine while interrupts are masked and nothing takes an exception; stage 2
| fills it in properly.
        .long   SRAMTOP             | $000000: initial supervisor stack pointer
        .long   _start              | $000004: initial program counter

_start:
        move.w  #0x2700, %sr        | supervisor, all interrupts masked
        lea     IOBASE, %a1         | %a1 holds the I/O base for the whole routine
        lea     banner, %a0

putloop:
        move.b  (%a0)+, %d0
        beq     done                | NUL terminates
txwait:
        btst    #TXBUSY, USTAT(%a1) | spin until the holding register is free
        bne     txwait
        move.b  %d0, UDATA(%a1)
        bra     putloop

done:
| Stop here rather than returning: there is nowhere to return to without a stack, and a tight
| branch is easier to recognise on a logic analyser than a halted bus.
        bra     done

banner:
        .ascii  "\r\n"
        .ascii  "68SEC000 ALIVE\r\n"
        .ascii  "  ROM read, address decode, /DTACK and UART1 TX all working.\r\n"
        .ascii  "  No stack used, so this says nothing about the SRAM yet.\r\n"
        .byte   0
        .even
