| 68sec000 boot ROM -- stage 2: SRAM, exception vectors and a monitor.
|
| Stage 1 proved reset sequencing, the CPU clock, ROM reads through the FPGA's M9K, /DTACK
| termination, address decode and UART1 TX, all without touching RAM: it used no stack at all, so
| a banner could not be confused with the SRAM working. That property is kept here. _start still
| prints its banner inline, then proves the stack's own memory with a single long write and read
| back -- still without a bsr -- and only then starts calling subroutines. If the SRAM is dead the
| failure is a clear message rather than a crash inside puts.
|
| Memory map (see M68kGlueTop):
|   $000000  this ROM, 8KB, read-only. Vector table at the bottom.
|   $100000  SRAM, 512KB.
|   $F00001  UART data, $F00003 UART status. Odd addresses, so move.b uses /LDS and D7-D0.
|
| SRAM is carved up as: $100000-$17EFFC testable, $17F000 variables, stack growing down from
| $180000. The test stops below the variables so it cannot destroy the line buffer it needs to
| report with.
|
| %a6 holds the I/O base for the whole program and no routine may clobber it.
|
| GNU as syntax: `|` starts a comment, registers take a % prefix. Assembled with -m68000.

        .equ    IOBASE,   0xF00000
        .equ    UDATA,    1
        .equ    USTAT,    3
        .equ    RXRDY,    0          | status bit 0
        .equ    TXBUSY,   1          | status bit 1

        .equ    SRAMBASE, 0x100000
        .equ    SRAMTOP,  0x180000   | initial SSP; stack grows down from here
        .equ    VARS,     0x17F000
        .equ    TESTEND,  0x17F000   | test SRAMBASE .. TESTEND-4
        .equ    LINEBUF,  VARS
        .equ    LINELEN,  128

        .text
        .globl  _start

| ---- exception vector table ----
| Vectors 2 and 3 get their own handler because the 68000 pushes a seven-word frame for bus and
| address errors and a three-word frame for everything else, so the stacked SR and PC are at
| different offsets. Every access in this design is acknowledged with /DTACK, so vector 2 should
| be unreachable -- but an unexplained hang is worth more as a printed message than as silence.
        .long   SRAMTOP              | 0: initial SSP
        .long   _start               | 1: initial PC
        .long   exc_group0           | 2: bus error
        .long   exc_group0           | 3: address error
        .rept   60
        .long   exc_handler          | 4-63
        .endr

| ---------------------------------------------------------------------------
_start:
        move.w  #0x2700, %sr         | supervisor, all interrupts masked
        lea     IOBASE, %a6

| Inline banner: no bsr, so this cannot depend on the stack.
        lea     banner, %a0
b_loop:
        move.b  (%a0)+, %d0
        beq     b_done
b_wait:
        btst    #TXBUSY, USTAT(%a6)
        bne     b_wait
        move.b  %d0, UDATA(%a6)
        bra     b_loop
b_done:

| Prove the stack's memory before using the stack. One long, written and read back at the word
| just below the initial SSP -- the first location a bsr would touch.
        move.l  #0xA5A5A5A5, %d1
        lea     SRAMTOP-8, %a0
        move.l  %d1, (%a0)
        move.l  (%a0), %d2
        cmp.l   %d1, %d2
        beq     stack_ok
        lea     msg_nostack, %a0
n_loop:
        move.b  (%a0)+, %d0
        beq     n_halt
n_wait:
        btst    #TXBUSY, USTAT(%a6)
        bne     n_wait
        move.b  %d0, UDATA(%a6)
        bra     n_loop
n_halt:
        bra     n_halt

stack_ok:
        lea     msg_stackok, %a0
        bsr     puts                 | subroutines are safe from here
        bsr     sramtest
        bra     monitor

| ---------------------------------------------------------------------------
| Monitor
| ---------------------------------------------------------------------------
monitor:
        lea     SRAMTOP, %sp         | a command that corrupted the stack cannot wedge the prompt
        lea     prompt, %a0
        bsr     puts
        bsr     getline
        lea     LINEBUF, %a3
        bsr     skipspace
        move.b  (%a3)+, %d3
        tst.b   %d3
        beq     monitor              | empty line
        cmp.b   #'?', %d3
        beq     cmd_help
        and.b   #0xDF, %d3           | fold to upper case
        cmp.b   #'H', %d3
        beq     cmd_help
        cmp.b   #'M', %d3
        beq     cmd_m
        cmp.b   #'D', %d3
        beq     cmd_d
        cmp.b   #'G', %d3
        beq     cmd_g
        cmp.b   #'T', %d3
        beq     cmd_t
cmd_err:
        lea     msg_what, %a0
        bsr     puts
        bra     monitor

cmd_help:
        lea     msg_help, %a0
        bsr     puts
        bra     monitor

cmd_t:
        bsr     sramtest
        bra     monitor

| M <addr> -- dump 16 bytes as hex and ASCII
cmd_m:
        bsr     skipspace
        bsr     parsehex
        tst.w   %d1
        beq     cmd_err
        move.l  %d0, %a2
        move.l  %a2, %d0
        bsr     puthex24
        move.b  #':', %d0
        bsr     putc
        move.l  %a2, %a4
        moveq   #15, %d4
m_hex:
        move.b  #' ', %d0
        bsr     putc
        move.b  (%a4)+, %d0
        bsr     puthex8
        dbra    %d4, m_hex
        lea     msg_gap, %a0
        bsr     puts
        move.l  %a2, %a4
        moveq   #15, %d4
m_asc:
        move.b  (%a4)+, %d0
        cmp.b   #32, %d0
        blt     m_dot
        cmp.b   #126, %d0
        bgt     m_dot
        bra     m_put
m_dot:
        move.b  #'.', %d0
m_put:
        bsr     putc
        dbra    %d4, m_asc
        lea     crlf, %a0
        bsr     puts
        bra     monitor

| D <addr> <bb> [<bb> ...] -- deposit bytes
cmd_d:
        bsr     skipspace
        bsr     parsehex
        tst.w   %d1
        beq     cmd_err
        move.l  %d0, %a2
d_loop:
        bsr     skipspace
        tst.b   (%a3)
        beq     d_done
        bsr     parsehex
        tst.w   %d1
        beq     cmd_err
        move.b  %d0, (%a2)+
        bra     d_loop
d_done:
        lea     msg_ok, %a0
        bsr     puts
        bra     monitor

| G <addr> -- call it, so an rts comes back to the prompt
cmd_g:
        bsr     skipspace
        bsr     parsehex
        tst.w   %d1
        beq     cmd_err
        move.l  %d0, %a2
        jsr     (%a2)
        lea     msg_back, %a0
        bsr     puts
        bra     monitor

| ---------------------------------------------------------------------------
| SRAM test. Every long is filled with its own address, so one pass catches stuck or shorted
| DATA lines (the value read back differs) and stuck or shorted ADDRESS lines (two locations
| would otherwise alias and hold the same value). A plain pattern test cannot do the second.
| ---------------------------------------------------------------------------
sramtest:
        lea     msg_testing, %a0
        bsr     puts
        lea     SRAMBASE, %a2
st_fill:
        move.l  %a2, (%a2)
        addq.l  #4, %a2
        cmpa.l  #TESTEND, %a2
        blt     st_fill
        lea     SRAMBASE, %a2
st_check:
        move.l  (%a2), %d0
        cmp.l   %a2, %d0
        bne     st_fail
        addq.l  #4, %a2
        cmpa.l  #TESTEND, %a2
        blt     st_check
        lea     msg_testok, %a0
        bra     puts

st_fail:
        lea     msg_testbad, %a0
        bsr     puts
        move.l  %a2, %d0
        bsr     puthex24
        lea     msg_wrote, %a0
        bsr     puts
        move.l  %a2, %d0
        bsr     puthex32
        lea     msg_read, %a0
        bsr     puts
        move.l  (%a2), %d0
        bsr     puthex32
        lea     crlf, %a0
        bra     puts

| ---------------------------------------------------------------------------
| Exception handlers
| ---------------------------------------------------------------------------
| Three-word frame: SR at 0(%sp), PC at 2(%sp).
exc_handler:
        lea     IOBASE, %a6          | the faulting code may have clobbered it
        lea     msg_exc, %a0
        bsr     puts
        move.w  (%sp), %d0
        bsr     puthex16
        lea     msg_at, %a0
        bsr     puts
        move.l  2(%sp), %d0
        bsr     puthex32
        lea     crlf, %a0
        bsr     puts
        bra     monitor              | monitor resets %sp itself

| Seven-word frame: SR at 8(%sp), PC at 10(%sp), faulted address at 2(%sp).
exc_group0:
        lea     IOBASE, %a6
        lea     msg_bus, %a0
        bsr     puts
        move.w  8(%sp), %d0
        bsr     puthex16
        lea     msg_at, %a0
        bsr     puts
        move.l  10(%sp), %d0
        bsr     puthex32
        lea     msg_addr, %a0
        bsr     puts
        move.l  2(%sp), %d0
        bsr     puthex32
        lea     crlf, %a0
        bsr     puts
        bra     monitor

| ---------------------------------------------------------------------------
| Console primitives. putc takes its character in %d0 and preserves it; everything that formats
| clobbers %d0. Nothing here touches %a6.
| ---------------------------------------------------------------------------
putc:
        btst    #TXBUSY, USTAT(%a6)
        bne     putc
        move.b  %d0, UDATA(%a6)
        rts

getc:
        btst    #RXRDY, USTAT(%a6)
        beq     getc
        move.b  UDATA(%a6), %d0
        rts

puts:
        move.b  (%a0)+, %d0
        beq     puts_done
        bsr     putc
        bra     puts
puts_done:
        rts

puthex4:
        and.b   #0x0F, %d0
        add.b   #0x30, %d0
        cmp.b   #0x39, %d0
        bls     puthex4_out
        add.b   #7, %d0              | '0'+10 -> 'A'
puthex4_out:
        bra     putc

puthex8:
        move.l  %d0, -(%sp)
        lsr.b   #4, %d0
        bsr     puthex4
        move.l  (%sp)+, %d0
        bra     puthex4

puthex16:
        move.l  %d0, -(%sp)
        lsr.w   #8, %d0
        bsr     puthex8
        move.l  (%sp)+, %d0
        bra     puthex8

| Six digits: addresses are 24-bit on this part, so the top byte is noise.
puthex24:
        move.l  %d0, -(%sp)
        swap    %d0
        bsr     puthex8
        move.l  (%sp)+, %d0
        bra     puthex16

puthex32:
        move.l  %d0, -(%sp)
        swap    %d0
        bsr     puthex16
        move.l  (%sp)+, %d0
        bra     puthex16

| ---------------------------------------------------------------------------
| Line input, with echo and backspace. The monitor's input path is for a person typing.
| ---------------------------------------------------------------------------
getline:
        lea     LINEBUF, %a2
        moveq   #0, %d2
gl_loop:
        bsr     getc
        cmp.b   #13, %d0
        beq     gl_done
        cmp.b   #10, %d0
        beq     gl_done
        cmp.b   #8, %d0
        beq     gl_bs
        cmp.b   #127, %d0
        beq     gl_bs
        cmp.b   #32, %d0
        blt     gl_loop              | ignore other control characters
        cmp.w   #LINELEN-1, %d2
        bge     gl_loop              | full
        move.b  %d0, (%a2)+
        addq.w  #1, %d2
        bsr     putc                 | echo
        bra     gl_loop
gl_bs:
        tst.w   %d2
        beq     gl_loop
        subq.w  #1, %d2
        subq.l  #1, %a2
        move.b  #8, %d0
        bsr     putc
        move.b  #32, %d0
        bsr     putc
        move.b  #8, %d0
        bsr     putc
        bra     gl_loop
gl_done:
        clr.b   (%a2)
        lea     crlf, %a0
        bra     puts

| ---------------------------------------------------------------------------
| Parsing. %a3 is the cursor into LINEBUF and advances.
| ---------------------------------------------------------------------------
skipspace:
        cmp.b   #32, (%a3)
        bne     ss_done
        addq.l  #1, %a3
        bra     skipspace
ss_done:
        rts

| Up to eight hex digits -> %d0, digit count -> %d1. Zero count means "no number here".
parsehex:
        moveq   #0, %d0
        moveq   #0, %d1
ph_loop:
        move.b  (%a3), %d2
        bsr     hexval
        tst.w   %d2
        bmi     ph_done
        lsl.l   #4, %d0
        or.b    %d2, %d0
        addq.l  #1, %a3
        addq.w  #1, %d1
        cmp.w   #8, %d1
        blt     ph_loop
ph_done:
        rts

| %d2 in: a character. Out: 0-15, or negative if it is not a hex digit.
hexval:
        cmp.b   #'0', %d2
        blt     hv_bad
        cmp.b   #'9', %d2
        bgt     hv_alpha
        sub.b   #'0', %d2
        and.w   #0x00FF, %d2
        rts
hv_alpha:
        and.b   #0xDF, %d2           | fold to upper case
        cmp.b   #'A', %d2
        blt     hv_bad
        cmp.b   #'F', %d2
        bgt     hv_bad
        sub.b   #'A'-10, %d2
        and.w   #0x00FF, %d2
        rts
hv_bad:
        moveq   #-1, %d2
        rts

| ---------------------------------------------------------------------------
crlf:         .asciz "\r\n"
prompt:       .asciz "> "
msg_gap:      .asciz "  "
msg_ok:       .asciz "ok\r\n"
msg_what:     .asciz "?\r\n"
msg_back:     .asciz "returned\r\n"
msg_stackok:  .asciz "stack memory ok\r\n"
msg_testing:  .asciz "sram test (address-as-data, 512K)... "
msg_testok:   .asciz "pass\r\n"
msg_testbad:  .asciz "FAIL at "
msg_wrote:    .asciz " wrote "
msg_read:     .asciz " read "
msg_exc:      .asciz "\r\nEXCEPTION sr="
msg_bus:      .asciz "\r\nBUS/ADDRESS ERROR sr="
msg_at:       .asciz " pc="
msg_addr:     .asciz " addr="
msg_nostack:  .asciz "SRAM FAIL at the stack -- cannot continue\r\n"

banner:
        .ascii  "\r\n"
        .ascii  "68SEC000 MONITOR\r\n"
        .ascii  "  ROM, decode, /DTACK and UART1 all working; no stack used yet.\r\n"
        .byte   0

msg_help:
        .ascii  "  M <addr>            dump 16 bytes\r\n"
        .ascii  "  D <addr> <bb> ...   deposit bytes\r\n"
        .ascii  "  G <addr>            call it (rts returns here)\r\n"
        .ascii  "  T                   rerun the sram test\r\n"
        .ascii  "  ?                   this\r\n"
        .byte   0
        .even
