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
|   $000000  this ROM until the remap below, then SRAM -- a writable vector table
|   $E00000  this ROM, 8KB, read-only, always visible. Vector table at the bottom.
|   $100000  SRAM, 512KB. Also visible at $000000 after the remap: the same cells.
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
        .equ    SPIDAT,   5          | write starts a byte transfer, read gives the byte back
        .equ    SPISTA,   7          | bit 0 = transfer busy, bit 1 = card-detect pin level
        .equ    SPICTL,   9          | bit 0 = select the card, bit 1 = 12.5MHz instead of 391kHz
        .equ    SPIBUSY,  0
        .equ    SPICD,    1
        .equ    MAPCTL,   11         | bit 0 = RAM at zero, bit 1 = allow writes below $400
        .equ    MAP_RAMZERO, 1

        .equ    ROMBASE,  0xE00000   | where this ROM is linked and actually executes

        .equ    SRAMBASE, 0x100000
        .equ    VECBASE,  SRAMBASE          | the 256-byte exception vector table. These are the
                                            | SAME CELLS as $000000 after the remap, which is why
                                            | nothing loaded may be placed here.
        .equ    USERBASE, SRAMBASE+0x1000   | lowest address a loaded image may use. 4KB rather
                                            | than 256 bytes, so there is room for system
                                            | variables below it later.
        .equ    SRAMTOP,  0x180000   | initial SSP; stack grows down from here
        .equ    VARS,     0x17F000
        .equ    TESTEND,  0x17F000   | test SRAMBASE .. TESTEND-4
        .equ    LINEBUF,  VARS
        .equ    LINELEN,  128

| Receive timeout for the loader, in iterations of getcto's poll loop. That loop is about 46 CPU
| clocks, so 0x100000 is roughly 7.7 seconds at 6.25MHz. One constant covers both jobs it has to
| do: give a person time to start the host tool after typing L, and stop a stalled transfer from
| wedging the board forever. There is no timer in this design, which is why it is counted.
        .equ    TIMEOUT,  0x100000

        .text
        .globl  _start

| ---- exception vector table ----
| Vectors 2 and 3 get their own handler because the 68000 pushes a seven-word frame for bus and
| address errors and a three-word frame for everything else, so the stacked SR and PC are at
| different offsets. Every access in this design is acknowledged with /DTACK, so vector 2 should
| be unreachable -- but an unexplained hang is worth more as a printed message than as silence.
        .long   SRAMTOP              | 0: initial SSP
        .long   _start               | 1: initial PC
        .long   exc_v2               | 2: bus error
        .long   exc_v3               | 3: address error
        .long   exc_v4               | 4: illegal instruction
        .long   exc_v5               | 5: divide by zero
        .long   exc_v6               | 6: CHK
        .long   exc_v7               | 7: TRAPV
        .long   exc_v8               | 8: privilege violation
        .long   exc_v9               | 9: trace
        .long   exc_v10              | 10: line A emulator
        .long   exc_v11              | 11: line F emulator
        .long   exc_v12              | 12-15: reserved
        .long   exc_v13
        .long   exc_v14
        .long   exc_v15
        .rept   48
        .long   exc_vother           | 16-63: uninitialised, spurious, autovector, TRAP, reserved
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
        | SDTYPE lives above TESTEND, so the SRAM test does not clear it and at power-on it holds
        | whatever the chip came up with. Clearing it here means that skipping the SD boot cannot
        | leave R or W believing a card is initialised when it is not.
        clr.b   SDTYPE
        move.l  #SRAMBASE, %d0       | boot pass: the whole chip, before the vectors go in
        bsr     sramtest

| ---- hand the vector table over to RAM ----
| The 68000 has no VBR, so whatever sits at $000000 owns every exception, TRAP and interrupt
| vector. Copying this ROM's table into RAM and then remapping gives loaded code a writable one,
| while every vector it has not hooked still points into this ROM -- so the monitor remains the
| floor you cannot fall through, which was the point of putting it here.
|
| The copy goes to the $100000 alias rather than to $000000, because $000000 is still read-only
| ROM at this moment. They are the same cells, so after the remap the table is simply there.
| It has to happen after sramtest, which fills all of the SRAM with its own addresses.
        lea     ROMBASE, %a0
        lea     SRAMBASE, %a1
        move.w  #63, %d7             | 64 vectors, copied as longs
vec_copy:
        move.l  (%a0)+, (%a1)+
        dbra    %d7, vec_copy
        move.b  #MAP_RAMZERO, MAPCTL(%a6)
        lea     msg_ramzero, %a0
        bsr     puts

| Try the card, unless someone is already typing. A character waiting in the UART means "give me
| the monitor" -- which is the recovery path for a boot image that runs but misbehaves, since a
| reset comes back through here. An image that fails to load needs no escape: bootsd prints why
| and returns, and the monitor is the next thing after it.
        btst    #RXRDY, USTAT(%a6)
        bne     no_sd_boot
        bsr     bootsd               | does not return if it succeeds
no_sd_boot:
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
        cmp.b   #'L', %d3
        beq     cmd_l
        cmp.b   #'C', %d3
        beq     cmd_c
        cmp.b   #'R', %d3
        beq     cmd_r
        cmp.b   #'W', %d3
        beq     cmd_w
        cmp.b   #'I', %d3
        beq     cmd_i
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
        move.l  #USERBASE, %d0       | skip the vector table, which is live now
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
        lea     IOBASE, %a6          | loaded code owes us nothing, and we print next
        lea     msg_back, %a0
        bsr     puts
        bra     monitor

| ---------------------------------------------------------------------------
| L <addr> <len> -- load a raw image over the UART, so code can be run without a Quartus
| compile. The stream is <len> raw bytes followed by a 32-bit big-endian checksum; nothing is
| echoed and nothing is framed. Host side: tools/m68kload.py.
|
| Both parameters are on the command line and validated BEFORE the board says READY, which is
| the point of putting them there rather than in the stream. By the time the first raw byte is
| accepted the destination range is known good and the stream is bounded, so a mistyped command
| cannot be mistaken for data and a wrong length cannot be used to scribble over the monitor's
| own variables. READY is also the last thing printed before the receive loop, so a host that
| waits for it cannot arrive early.
|
| Timing, which is what makes this lossless at full line rate: 115200 baud is a byte every 87us,
| which is 543 clocks at 6.25MHz. The loop below costs about 150, including the bsr/rts. The
| margin matters because the UART has exactly one byte of buffering and no overrun flag, so a
| byte that arrives before the previous one is read is lost silently -- the checksum would catch
| it, but nothing else would.
|
| The checksum is a rotate-then-add rather than a plain sum: `rol.l #1` costs 10 clocks and makes
| the result order-dependent, so a pair of transposed or duplicated bytes is caught too.
cmd_l:
        bsr     skipspace
        bsr     parsehex
        tst.w   %d1
        beq     cmd_err
        move.l  %d0, %d6             | destination
        bsr     skipspace
        bsr     parsehex
        tst.w   %d1
        beq     cmd_err
        move.l  %d0, %d5             | length
        tst.l   %d5
        beq     cmd_err
        cmp.l   #USERBASE, %d6
        bcs     l_range              | below the SRAM, or over the vector table
        move.l  %d6, %d0
        add.l   %d5, %d0
        cmp.l   #TESTEND, %d0
        bhi     l_range              | would run into the variables or the stack
        move.l  %d6, %a2
        lea     msg_ready, %a0
        bsr     puts
        moveq   #0, %d4              | running checksum
l_loop:
        bsr     getcto
        tst.w   %d1
        bne     l_timeout
        move.b  %d0, (%a2)+
        rol.l   #1, %d4
        add.l   %d0, %d4
        subq.l  #1, %d5
        bne     l_loop
        bsr     get32                | the host's checksum
        tst.w   %d1
        bne     l_timeout
        lea     msg_loaded, %a0
        bsr     puts
        move.l  %a2, %d0
        sub.l   %d6, %d0
        bsr     puthex32
        lea     msg_bytesat, %a0
        bsr     puts
        move.l  %d6, %d0
        bsr     puthex24
        lea     msg_dots, %a0
        bsr     puts
        move.l  %a2, %d0
        subq.l  #1, %d0
        bsr     puthex24
        lea     msg_sum, %a0
        bsr     puts
        move.l  %d4, %d0
        bsr     puthex32
        cmp.l   %d3, %d4
        bne     l_sumbad
        lea     msg_sumok, %a0
        bsr     puts
        bra     monitor
l_sumbad:
        lea     msg_sumbad, %a0
        bsr     puts
        move.l  %d3, %d0
        bsr     puthex32
        lea     crlf, %a0
        bsr     puts
        bra     monitor
l_timeout:
        lea     msg_tmo, %a0
        bsr     puts
        bra     monitor
l_range:
        lea     msg_range, %a0
        bsr     puts
        bra     monitor

| ---------------------------------------------------------------------------
| SRAM test. Every long is filled with its own address, so one pass catches stuck or shorted
| DATA lines (the value read back differs) and stuck or shorted ADDRESS lines (two locations
| would otherwise alias and hold the same value). A plain pattern test cannot do the second.
| ---------------------------------------------------------------------------
| %d0 in: where to start. The boot pass covers the whole chip because it runs BEFORE the vector
| table is copied into RAM; the T command starts at USERBASE instead, so rerunning it from the
| monitor cannot wipe the vectors the board is now relying on.
sramtest:
        move.l  %d0, %d1             | %d1 holds the start across both passes
        lea     msg_testing, %a0
        bsr     puts
        move.l  %d1, %a2
st_fill:
        move.l  %a2, (%a2)
        addq.l  #4, %a2
        cmpa.l  #TESTEND, %a2
        blt     st_fill
        move.l  %d1, %a2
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
| Each vector that can actually fire gets its own stub, for one reason: the 68000 does NOT push
| a vector number (the 68010 and later push a format word that carries one), and it has no VBR,
| so the table is permanently at $000000. The only way to know which exception fired is to have
| arrived by a different route. Thirty-two bytes of stubs turns "EXCEPTION" into "illegal
| instruction" or "divide by zero", which is the difference between a guess and a diagnosis.
exc_v2:   moveq #2, %d6
          bra   exc_group0
exc_v3:   moveq #3, %d6
          bra   exc_group0
exc_v4:   moveq #4, %d6
          bra   exc_handler
exc_v5:   moveq #5, %d6
          bra   exc_handler
exc_v6:   moveq #6, %d6
          bra   exc_handler
exc_v7:   moveq #7, %d6
          bra   exc_handler
exc_v8:   moveq #8, %d6
          bra   exc_handler
exc_v9:   moveq #9, %d6
          bra   exc_handler
exc_v10:  moveq #10, %d6
          bra   exc_handler
exc_v11:  moveq #11, %d6
          bra   exc_handler
exc_v12:  moveq #12, %d6
          bra   exc_handler
exc_v13:  moveq #13, %d6
          bra   exc_handler
exc_v14:  moveq #14, %d6
          bra   exc_handler
exc_v15:  moveq #15, %d6
          bra   exc_handler
exc_vother:
          moveq #-1, %d6             | reported as FF: vector 16-63, identity not narrowed
          bra   exc_handler

| Print " op=XXXX": the word actually sitting in memory at the faulting PC. This is the field
| that distinguishes a genuinely illegal instruction from a CORRUPTED INSTRUCTION FETCH -- if
| the vector says "illegal" but the opcode printed here is a valid instruction, then the word
| the CPU fetched is not the word in memory, and the fault is electrical rather than logical.
|
| Guarded, because the report must not itself fault: an odd PC would take an address error, and
| the handler would recurse until the stack ate the machine.
| %d1 in: the PC. Clobbers %d0 and %a0.
show_op:
        btst    #0, %d1
        bne     so_done              | odd PC: dereferencing it would fault
        cmp.l   #0x180000, %d1
        bcs     so_read              | in RAM (or ROM before the remap)
        cmp.l   #ROMBASE, %d1
        bcs     so_done              | unmapped: nothing worth reading
        cmp.l   #ROMBASE+0x2000, %d1
        bcc     so_done
so_read:
        lea     msg_op, %a0
        bsr     puts
        move.l  %d1, %a0
        move.w  (%a0), %d0
        bra     puthex16
so_done:
        rts

| Three-word frame: SR at 0(%sp), PC at 2(%sp).
exc_handler:
        lea     IOBASE, %a6          | the faulting code may have clobbered it
        lea     msg_exc, %a0
        bsr     puts
        move.l  %d6, %d0
        bsr     puthex8
        lea     msg_sr, %a0
        bsr     puts
        move.w  (%sp), %d0
        bsr     puthex16
        lea     msg_at, %a0
        bsr     puts
        move.l  2(%sp), %d0
        bsr     puthex32
        move.l  2(%sp), %d1
        bsr     show_op
        lea     crlf, %a0
        bsr     puts
        bra     monitor              | monitor resets %sp itself

| Seven-word frame, confirmed against Figure B-2 of the M68000 Family Programmer's Reference
| Manual (M68000PM/AD): special status word at 0(%sp), access address at 2(%sp), instruction
| register at 6(%sp), SR at 8(%sp), PC at 10(%sp).
|
| The special status word is worth decoding rather than printing raw. Bit 4 is R/W -- "WRITE = 0,
| READ = 1" -- and bits 2-0 are the function code, so a bus or address error can say whether the
| faulting access was a read or a write and which address space it was in. That is the difference
| between "something went wrong near this address" and "this was a write to supervisor data
| space", which is most of the way to knowing what did it.
exc_group0:
        lea     IOBASE, %a6
        lea     msg_bus, %a0
        bsr     puts
        move.l  %d6, %d0
        bsr     puthex8
        lea     msg_sr, %a0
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
        | Decode the special status word: direction, then the function code.
        move.w  (%sp), %d1
        lea     msg_wr, %a0
        btst    #4, %d1              | R/W: 0 = write, 1 = read
        beq     g0_dir
        lea     msg_rd, %a0
g0_dir:
        bsr     puts
        lea     msg_fc, %a0
        bsr     puts
        move.w  (%sp), %d0
        and.w   #7, %d0
        add.b   #'0', %d0
        bsr     putc
        move.l  10(%sp), %d1
        bsr     show_op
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

| getc with a timeout, for the loader: %d0 = the byte (zero-extended, so it can be added to a
| checksum directly), %d1 = 0 if a byte arrived and 1 if it gave up. %d7 is the countdown and is
| reloaded per call -- 12 clocks, which the margin above absorbs. Nothing else in the monitor
| uses %d7.
getcto:
        move.l  #TIMEOUT, %d7
gt_loop:
        btst    #RXRDY, USTAT(%a6)
        bne     gt_got
        subq.l  #1, %d7
        bne     gt_loop
        moveq   #1, %d1
        rts
gt_got:
        moveq   #0, %d0
        move.b  UDATA(%a6), %d0
        moveq   #0, %d1
        rts

| Four bytes, big-endian, into %d3. %d1 != 0 if it timed out partway, in which case %d3 holds
| however much arrived -- the caller reports the timeout and does not look.
get32:
        moveq   #0, %d3
        moveq   #4, %d2
g32_loop:
        bsr     getcto
        tst.w   %d1
        bne     g32_done
        lsl.l   #8, %d3
        or.b    %d0, %d3
        subq.w  #1, %d2
        bne     g32_loop
g32_done:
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
msg_exc:      .asciz "\r\nEXCEPTION v="
msg_bus:      .asciz "\r\nBUS/ADDRESS ERROR v="
msg_sr:       .asciz " sr="
msg_op:       .asciz " op="
msg_wr:       .asciz " on a WRITE"
msg_rd:       .asciz " on a read"
msg_fc:       .asciz " fc="
msg_at:       .asciz " pc="
msg_addr:     .asciz " addr="
msg_nostack:  .asciz "SRAM FAIL at the stack -- cannot continue\r\n"
msg_ramzero:  .asciz "vector table in ram; rom at E00000\r\n"
msg_ready:    .asciz "READY\r\n"
msg_loaded:   .asciz "loaded "
msg_bytesat:  .asciz " bytes at "
msg_dots:     .asciz ".."
msg_sum:      .asciz " sum "
msg_sumok:    .asciz " ok\r\n"
msg_sumbad:   .asciz " MISMATCH -- host said "
msg_tmo:      .asciz "\r\ntimeout, transfer abandoned\r\n"
msg_range:    .asciz "range: the image must fit inside 101000..17F000\r\n"

banner:
        .ascii  "\r\n"
        .ascii  "68SEC000 MONITOR\r\n"
        .ascii  "  ROM, decode, /DTACK and UART1 all working; no stack used yet.\r\n"
        .byte   0

msg_help:
        .ascii  "  M <addr>            dump 16 bytes\r\n"
        .ascii  "  D <addr> <bb> ...   deposit bytes\r\n"
        .ascii  "  G <addr>            call it (rts returns here)\r\n"
        .ascii  "  L <addr> <len>      load a raw image (tools/m68kload.py)\r\n"
        .ascii  "  C                   bring up the SD card, report what it is\r\n"
        .ascii  "  R <sector> <addr>   read one 512-byte sector\r\n"
        .ascii  "  W <sector> <addr>   write one 512-byte sector\r\n"
        .ascii  "  I <addr> <len> [<e>] install an image on the card so it boots\r\n"
        .ascii  "  T                   rerun the sram test\r\n"
        .ascii  "  ?                   this\r\n"
        .byte   0
        .even

| The SD card driver and its monitor commands. Included rather than linked separately so that it
| shares the equates and console primitives above instead of duplicating them.
        .include "sd.S"
