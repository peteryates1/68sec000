| ---------------------------------------------------------------------------
| microSD card in SPI mode. Included by boot.S, so it shares that file's equates and console
| primitives rather than duplicating them.
| ---------------------------------------------------------------------------
|
| The FPGA provides a byte-at-a-time SPI master (see M68kGlueTop); everything protocol-shaped is
| here, in software, because that is where it can be changed without a two-minute Quartus
| compile. Cards are the least predictable part of this board and a card that misbehaves wants
| poking at interactively, not re-fitting.
|
| What this deliberately does NOT do is implement a filesystem. FAT16/32 read support is two to
| three kilobytes of fiddly assembly, it is the hardest thing here to debug, and it buys nothing
| the boot path needs: raw sectors plus a header is enough to boot, and the monitor can write
| those sectors itself over the serial loader. If dropping a file on the card from a PC ever
| matters, that is a job for loaded code, not for the boot ROM.
|
| Variables live above the monitor's line buffer, inside the region the SRAM test leaves alone.

        .equ    SDVARS,   VARS+128   | LINEBUF is LINELEN=128 bytes at VARS
        .equ    SDCTL,    SDVARS+0   | shadow of the write-only SPI control register
        .equ    SDTYPE,   SDVARS+1   | 0 = no card, 1 = byte addressed, 2 = block addressed
        .equ    SDLASTR1, SDVARS+2   | the last R1 any command got, for diagnosis
        .equ    SDBUF,    SDVARS+4   | 512 bytes of scratch, for commands that need a sector

        .equ    CSBIT,    0          | bits in SDCTL / the SPI control register
        .equ    FASTBIT,  1

| ---------------------------------------------------------------------------
| SPI primitives
| ---------------------------------------------------------------------------
| Exchange one byte: %d0 out, %d0 back. The only register it touches is %d0.
|
| There is no race in polling busy immediately after the write. The FPGA sets busy at the
| settling point inside the write bus cycle, roughly 580ns before that cycle even ends, and the
| poll cannot begin until the next cycle starts.
spixfer:
        move.b  %d0, SPIDAT(%a6)
sx_wait:
        btst    #SPIBUSY, SPISTA(%a6)
        bne     sx_wait
        move.b  SPIDAT(%a6), %d0
        rts

| Clock out $FF and keep what comes back. $FF, not $00, because MOSI must idle high while the
| card is talking -- a card reads a low MOSI as the start of a command.
spiin:
        moveq   #-1, %d0
        bra     spixfer

| CS and clock rate. The control register is write-only, so SDCTL shadows it; changing the chip
| select must not silently reset the clock rate back to 400kHz halfway through a sector.
sd_cs_on:
        bset    #CSBIT, SDCTL
        bra     sd_ctl_out
sd_cs_off:
        bclr    #CSBIT, SDCTL
        bra     sd_ctl_out
sd_slow:
        bclr    #FASTBIT, SDCTL
        bra     sd_ctl_out
sd_fast:
        bset    #FASTBIT, SDCTL
        bra     sd_ctl_out
sd_ctl_out:
        move.b  SDCTL, %d0
        move.b  %d0, SPICTL(%a6)
        rts

| ---------------------------------------------------------------------------
| Send a command and collect its R1.
|   in:  %d3 = command index, %d4 = 32-bit argument, %d5 = CRC byte (already shifted, stop bit
|        set). Only CMD0 and CMD8 need a real CRC, because CRC checking is off in SPI mode until
|        something turns it on; $01 is the universal "dummy CRC, stop bit set".
|   out: %d0 = R1, or $FF if the card never answered. Clobbers %d0-%d2.
| ---------------------------------------------------------------------------
sdcmd:
        bsr     spiin                | one idle byte first: cards want a clock between select
                                     | and command, and this is cheaper than reasoning about it
        move.b  %d3, %d0
        or.b    #0x40, %d0           | start bit clear, transmission bit set
        bsr     spixfer
        move.l  %d4, %d2
        rol.l   #8, %d2              | each rol brings the next-most-significant byte down
        move.b  %d2, %d0
        bsr     spixfer
        rol.l   #8, %d2
        move.b  %d2, %d0
        bsr     spixfer
        rol.l   #8, %d2
        move.b  %d2, %d0
        bsr     spixfer
        rol.l   #8, %d2
        move.b  %d2, %d0
        bsr     spixfer
        move.b  %d5, %d0
        bsr     spixfer
        | R1 is the first byte with bit 7 clear. The spec allows the card up to 8 bytes of
        | thinking time (NCR); 16 is given here because it costs nothing.
        moveq   #15, %d1
sc_wait:
        bsr     spiin
        btst    #7, %d0
        beq     sc_got
        dbra    %d1, sc_wait
        moveq   #-1, %d0
sc_got:
        move.b  %d0, SDLASTR1        | so a failure can say what the card actually said, not
        rts                          | merely that it said the wrong thing

| ---------------------------------------------------------------------------
| Bring the card up. %d0 = 0 on success, else an error code; SDTYPE is set on success.
|
| The sequence is the one the SD Physical Layer spec prescribes for SPI mode, and every step of
| it earns its place:
|   1. >=74 clocks with CS high, which is how a card is told to enter SPI mode at all.
|   2. CMD0 GO_IDLE_STATE, with its real CRC $95 -- CRC is still mandatory for this one.
|   3. CMD8 SEND_IF_COND. A v2 card echoes the check pattern back; a v1 card rejects the command
|      as illegal. This is the only way to tell them apart, and it decides whether ACMD41 may
|      carry the HCS bit.
|   4. ACMD41 (CMD55 then CMD41) until the card leaves idle, which can legitimately take a
|      second.
|   5. CMD58 READ_OCR, whose CCS bit says whether the card is addressed in 512-byte blocks
|      (SDHC/SDXC) or in bytes (standard capacity). Getting this wrong reads the right data from
|      the wrong place, which is far worse than failing.
|   6. CMD16 to fix the block length at 512, for byte-addressed cards only.
| Only then is the clock allowed up to 12.5MHz.
| ---------------------------------------------------------------------------
sdinit:
        clr.b   SDTYPE
        | Short-circuit on the card-detect switch. With an empty slot there is nothing to talk
        | to, and the alternative is a 13ms flush followed by ten CMD0 retries that can only
        | fail -- reported as "init failed, R1 = FF", which is indistinguishable from a card
        | that is present but broken.
        |
        | The polarity is established by observation rather than from a datasheet, because the
        | socket is unmarked: with a card in it the pin reads 0, with the slot empty it reads 1.
        | So the switch pulls the pin DOWN on insertion and the FPGA's internal weak pull-up
        | supplies the high. Set in the .qsf, since the board has no pull-up of its own.
        btst    #SPICD, SPISTA(%a6)
        beq     si_present
        moveq   #5, %d0              | nothing in the slot
        rts
si_present:
        clr.b   SDCTL                | CS released, slow clock
        bsr     sd_ctl_out
        | Flush first, then warm up, and 520 bytes rather than the spec's bare minimum of 74
        | clocks. The reason is a failure mode that cost an hour to understand: a card that was
        | interrupted part-way through sending a data block goes on driving MISO and ignores
        | every command until that block has been clocked out of it. Deasserting CS does not
        | clear it and neither does a reset of the FPGA, because the card's own power never went
        | away -- so a single mis-timed read poisons every attempt afterwards and the symptom is
        | "no response to CMD0", which looks exactly like a dead card or wrong wiring.
        |
        | 520 bytes covers a 512-byte block plus its token and CRC. It costs 13ms at 391kHz,
        | once, at startup.
        move.w  #519, %d7
si_warm:
        bsr     spiin
        dbra    %d7, si_warm

        bsr     sd_cs_on
        moveq   #9, %d7
si_cmd0:
        moveq   #0, %d3
        moveq   #0, %d4
        move.b  #0x95, %d5
        bsr     sdcmd
        cmp.b   #0x01, %d0           | in idle state, no other flags
        beq     si_idle
        dbra    %d7, si_cmd0
        moveq   #1, %d0
        bra     si_fail
si_idle:

        moveq   #8, %d3
        move.l  #0x000001AA, %d4     | 2.7-3.6V, check pattern $AA
        move.b  #0x87, %d5
        bsr     sdcmd
        move.b  %d0, %d6             | R1 from CMD8
        moveq   #3, %d7              | the R7 trailer is four bytes either way
si_r7:
        bsr     spiin
        move.b  %d0, %d2             | after the loop: the echoed check pattern
        dbra    %d7, si_r7
        btst    #2, %d6              | "illegal command"
        bne     si_v1
        cmp.b   #0xAA, %d2
        bne     si_badecho
        moveq   #2, %d6              | v2 or later
        bra     si_a41_start
si_v1:
        moveq   #1, %d6              | v1: no HCS, byte addressed for certain
si_a41_start:

        | Up to 20000 rounds. One round is CMD55 + CMD41 at 391kHz, roughly 330us, so this is
        | several seconds -- comfortably past the 1s the spec allows a card to take.
        move.w  #20000, %d7
si_a41:
        moveq   #55, %d3
        moveq   #0, %d4
        move.b  #0x01, %d5
        bsr     sdcmd
        moveq   #41, %d3
        moveq   #0, %d4
        cmp.b   #2, %d6
        bne     si_a41_go
        move.l  #0x40000000, %d4     | HCS: we understand high capacity
si_a41_go:
        move.b  #0x01, %d5
        bsr     sdcmd
        tst.b   %d0
        beq     si_ready
        dbra    %d7, si_a41
        moveq   #2, %d0
        bra     si_fail
si_ready:

        moveq   #58, %d3
        moveq   #0, %d4
        move.b  #0x01, %d5
        bsr     sdcmd
        tst.b   %d0
        bne     si_noocr
        bsr     spiin
        move.b  %d0, %d2             | OCR[31:24]
        moveq   #2, %d7
si_ocr:
        bsr     spiin
        dbra    %d7, si_ocr
        btst    #6, %d2              | CCS, i.e. OCR bit 30
        bne     si_block

        moveq   #16, %d3             | byte addressed: nail the block length to 512
        move.l  #512, %d4
        move.b  #0x01, %d5
        bsr     sdcmd
        move.b  #1, SDTYPE
        bra     si_done
si_block:
        move.b  #2, SDTYPE
si_done:
        bsr     sd_fast
        bsr     sd_cs_off
        moveq   #0, %d0
        rts

si_noocr:
        moveq   #3, %d0
        bra     si_fail
si_badecho:
        moveq   #4, %d0
si_fail:
        move.l  %d0, -(%sp)          | sd_cs_off clobbers %d0
        clr.b   SDTYPE
        bsr     sd_cs_off
        move.l  (%sp)+, %d0
        rts

| ---------------------------------------------------------------------------
| Read one 512-byte sector.
|   in:  %d4 = sector number, %a1 = destination
|   out: %d0 = 0 ok, 1 card said no, 2 not initialised. %d4 and %a1 are both consumed.
| ---------------------------------------------------------------------------
sdread:
        tst.b   SDTYPE
        beq     sr_nocard
        cmp.b   #2, SDTYPE
        beq     sr_lba
        lsl.l   #8, %d4              | byte addressed: the argument is sector * 512.
        add.l   %d4, %d4             | #9 would be one past the 68000's immediate shift limit
sr_lba:
        bsr     sd_cs_on
        moveq   #17, %d3             | READ_SINGLE_BLOCK
        move.b  #0x01, %d5
        bsr     sdcmd
        tst.b   %d0
        bne     sr_fail
        | The card sends $FF until it is ready, then either the data token $FE or an error token
        | (top four bits zero). Distinguishing the two is the difference between a clean failure
        | and 512 bytes of garbage.
        move.w  #20000, %d7
sr_tok:
        bsr     spiin
        cmp.b   #0xFE, %d0
        beq     sr_data
        cmp.b   #0xFF, %d0
        bne     sr_fail
        dbra    %d7, sr_tok
        bra     sr_fail
sr_data:
        move.w  #511, %d7
sr_byte:
        bsr     spiin
        move.b  %d0, (%a1)+
        dbra    %d7, sr_byte
        bsr     spiin                | two CRC bytes, discarded: CRC is off in SPI mode
        bsr     spiin
        bsr     sd_cs_off
        moveq   #0, %d0
        rts
sr_fail:
        bsr     sd_cs_off
        bsr     spiin                | clocks with CS high, so a card still mid-transfer lets go
        bsr     spiin                | of MISO instead of poisoning the next command
        moveq   #1, %d0
        rts
sr_nocard:
        moveq   #2, %d0
        rts

| ---------------------------------------------------------------------------
| Write one 512-byte sector.
|   in:  %d4 = sector number, %a1 = source
|   out: %d0 = 0 ok, 1 card said no, 2 not initialised. %d4 and %a1 are both consumed.
| ---------------------------------------------------------------------------
sdwrite:
        tst.b   SDTYPE
        beq     sw_nocard
        cmp.b   #2, SDTYPE
        beq     sw_lba
        lsl.l   #8, %d4              | as in sdread: two steps, because #9 is not encodable
        add.l   %d4, %d4
sw_lba:
        bsr     sd_cs_on
        moveq   #24, %d3             | WRITE_BLOCK
        move.b  #0x01, %d5
        bsr     sdcmd
        tst.b   %d0
        bne     sw_fail
        bsr     spiin                | one idle byte, then the data token
        move.b  #0xFE, %d0
        bsr     spixfer
        move.w  #511, %d7
sw_byte:
        move.b  (%a1)+, %d0
        bsr     spixfer
        dbra    %d7, sw_byte
        bsr     spiin                | two dummy CRC bytes
        bsr     spiin
        | Data response token: xxx0sss1, where sss = 010 means accepted.
        bsr     spiin
        and.b   #0x1F, %d0
        cmp.b   #0x05, %d0
        bne     sw_fail
        | The card now holds MISO low while it programs the flash, for up to 250ms. 200000 polls
        | at roughly 3.6us each is around 700ms, so a slow card finishes rather than failing.
        move.l  #200000, %d1
sw_busy:
        bsr     spiin
        tst.b   %d0
        bne     sw_done
        subq.l  #1, %d1
        bne     sw_busy
        bra     sw_fail
sw_done:
        bsr     sd_cs_off
        moveq   #0, %d0
        rts
sw_fail:
        bsr     sd_cs_off
        bsr     spiin                | clocks with CS high, so a card still mid-transfer lets go
        bsr     spiin                | of MISO instead of poisoning the next command
        moveq   #1, %d0
        rts
sw_nocard:
        moveq   #2, %d0
        rts

| ---------------------------------------------------------------------------
| Monitor commands
| ---------------------------------------------------------------------------
| C -- initialise the card and say what it is. Also reports the raw card-detect pin level,
| because the socket's switch polarity is not documented anywhere we can trust and the way to
| learn it is to look at it with and without a card in.
cmd_c:
        lea     msg_cd, %a0
        bsr     puts
        moveq   #0, %d0
        btst    #SPICD, SPISTA(%a6)
        beq     cc_cd0
        moveq   #1, %d0
cc_cd0:
        add.b   #'0', %d0
        bsr     putc
        lea     crlf, %a0
        bsr     puts
        bsr     sdinit
        tst.b   %d0
        bne     cc_fail
        lea     msg_card, %a0
        bsr     puts
        cmp.b   #2, SDTYPE
        beq     cc_block
        lea     msg_sdsc, %a0
        bra     cc_say
cc_block:
        lea     msg_sdhc, %a0
cc_say:
        bsr     puts
        bra     monitor
cc_fail:
        bsr     sd_initfail
        bra     monitor

| Report a failed sdinit; %d0 holds its code. Shared by C and I so the two cannot drift.
sd_initfail:
        cmp.b   #5, %d0
        bne     sif_code
        lea     msg_noslot, %a0
        bra     puts
sif_code:
        move.l  %d0, -(%sp)
        lea     msg_cardbad, %a0
        bsr     puts
        move.l  (%sp)+, %d0
        bsr     puthex8
        lea     msg_lastr1, %a0
        bsr     puts
        move.b  SDLASTR1, %d0
        bsr     puthex8
        lea     msg_rparen, %a0
        bra     puts

| R <sector> <addr> -- read one sector.  W <sector> <addr> -- write one sector.
| Both share their argument parsing, including the destination range check: 512 bytes have to
| land inside the SRAM, or a mistyped address would walk into the I/O page and transmit the
| sector down the UART one byte at a time.
cmd_r:
        bsr     sd_args
        bsr     sdread
        bra     sd_report
cmd_w:
        bsr     sd_args
        bsr     sdwrite
        bra     sd_report

sd_args:
        bsr     skipspace
        bsr     parsehex
        tst.w   %d1
        beq     sa_bad
        move.l  %d0, %d4             | sector
        bsr     skipspace
        bsr     parsehex
        tst.w   %d1
        beq     sa_bad
        cmp.l   #USERBASE, %d0
        bcs     sa_bad
        cmp.l   #0x17FE00, %d0       | 512 bytes must fit below the stack
        bhi     sa_bad
        move.l  %d0, %a1
        rts
sa_bad:
        addq.l  #4, %sp              | drop sd_args' return address: this goes back to the
        bra     cmd_err              | monitor, not to the caller

sd_report:
        tst.b   %d0
        bne     sr_say_bad
        lea     msg_ok, %a0
        bsr     puts
        bra     monitor
sr_say_bad:
        move.l  %d0, -(%sp)
        lea     msg_sdfail, %a0
        bsr     puts
        move.l  (%sp)+, %d0
        bsr     puthex8
        lea     crlf, %a0
        bsr     puts
        bra     monitor

msg_cd:       .asciz "card-detect pin reads "
msg_card:     .asciz "card: "
msg_sdsc:     .asciz "standard capacity, byte addressed\r\n"
msg_sdhc:     .asciz "high capacity (SDHC/SDXC), block addressed\r\n"
msg_noslot:   .asciz "no card in the slot\r\n"
msg_cardbad:  .asciz "card init failed, code "
msg_lastr1:   .asciz " (last R1 from the card: "
msg_rparen:   .asciz ")\r\n"
msg_sdfail:   .asciz "sd error "
        .even

| ---------------------------------------------------------------------------
| Booting from the card
| ---------------------------------------------------------------------------
| Sector 0 holds a 32-byte header and the image follows from sector 1. Raw sectors rather than a
| filesystem, for the reasons at the top of this file -- and the monitor writes the header
| itself, so a blank card needs no PC-side tooling and never leaves the slot.
|
|   +0   4  "68SB"
|   +4   4  load address
|   +8   4  length in bytes
|   +12  4  entry address
|   +16  4  checksum
|   +20 12  reserved, zero
|
| The checksum is the same rotate-then-add the serial loader uses. One algorithm for both paths
| is the point: an image that arrived over the UART and an image that came off the card are
| checked the same way, so there is exactly one thing to trust rather than two.
|
| Every field is validated before it is acted on. A header claiming a load address in the I/O
| page or a length that runs off the end of the SRAM is rejected, and so is an entry point
| outside the image it belongs to -- a blank card is full of $00 or $FF, and neither should be
| able to talk this code into jumping somewhere arbitrary.

        .equ    BOOTMAGIC, 0x36385342     | "68SB"
        .equ    HDRLOAD,   4
        .equ    HDRLEN,    8
        .equ    HDRENTRY,  12
        .equ    HDRSUM,    16
        .equ    HDRSIZE,   32

        .equ    BVARS,     SDBUF+512
        .equ    BSECTOR,   BVARS+0        | these live in memory rather than in registers
        .equ    BCOUNT,    BVARS+4        | because sdread, sdwrite and above all sdinit clobber
        .equ    BDEST,     BVARS+8        | almost every data register
        .equ    IADDR,     BVARS+12       | cmd_i's three parsed arguments, which have to survive
        .equ    ILEN,      BVARS+16       | sdinit -- it uses %d3, %d5 and %d6 itself
        .equ    IENTRY,    BVARS+20

| ---------------------------------------------------------------------------
| Try to boot from the card. On success this does not return. On any failure it prints why and
| returns, so the caller falls through to the monitor -- which is the whole reason the monitor
| lives in ROM: a bad image on the card costs a reset, not a reflash.
| ---------------------------------------------------------------------------
bootsd:
        bsr     sdinit
        tst.b   %d0
        bne     bs_initfail
        move.l  #SDBUF, %a1
        moveq   #0, %d4
        bsr     sdread
        tst.b   %d0
        bne     bs_noread
        move.l  SDBUF, %d0
        cmp.l   #BOOTMAGIC, %d0
        bne     bs_nomagic

        move.l  SDBUF+HDRLOAD, %d6
        move.l  SDBUF+HDRLEN, %d5
        tst.l   %d5
        beq     bs_badhdr
        cmp.l   #0x80000, %d5                | nothing legitimate is bigger than the SRAM
        bhi     bs_badhdr
        cmp.l   #USERBASE, %d6
        bcs     bs_badhdr            | below the user area, i.e. over the vector table
        | Round the length up to whole sectors and check THAT, not the length: the final sector
        | read writes a full 512 bytes whether the image needs them or not, and those bytes must
        | not land on the header still sitting in SDBUF.
        move.l  %d5, %d0
        add.l   #511, %d0
        lsr.l   #8, %d0
        lsr.l   #1, %d0
        move.l  %d0, BCOUNT                  | sectors to read
        lsl.l   #8, %d0
        add.l   %d0, %d0                     | * 512
        add.l   %d6, %d0
        cmp.l   #TESTEND, %d0
        bhi     bs_badhdr
        | The entry point has to be inside the image.
        move.l  SDBUF+HDRENTRY, %d0
        cmp.l   %d6, %d0
        bcs     bs_badhdr
        move.l  %d6, %d1
        add.l   %d5, %d1
        cmp.l   %d1, %d0
        bcc     bs_badhdr

        lea     msg_booting, %a0
        bsr     puts
        move.l  #1, BSECTOR
        move.l  %d6, BDEST
bs_loop:
        move.l  BSECTOR, %d4
        move.l  BDEST, %a1
        bsr     sdread
        tst.b   %d0
        bne     bs_noread
        addq.l  #1, BSECTOR
        add.l   #512, BDEST
        subq.l  #1, BCOUNT
        bne     bs_loop

        | Checksum what actually landed in memory, over the header's length rather than over
        | whole sectors, so the padding in the last sector is not part of it.
        move.l  %d6, %a1
        move.l  SDBUF+HDRLEN, %d5
        moveq   #0, %d4
bs_sum:
        moveq   #0, %d0
        move.b  (%a1)+, %d0
        rol.l   #1, %d4
        add.l   %d0, %d4
        subq.l  #1, %d5
        bne     bs_sum
        cmp.l   SDBUF+HDRSUM, %d4
        bne     bs_badsum

        lea     msg_bootok, %a0
        bsr     puts
        move.l  SDBUF+HDRENTRY, %a2
        | jsr, not jmp. A boot image is free to never return -- but one that does should land in
        | the monitor rather than popping whatever happened to be on the stack and jumping to it.
        | It costs four bytes of stack and makes a returning image a legitimate thing to install,
        | which is what lets the demo image double as a boot image.
        jsr     (%a2)
        lea     IOBASE, %a6          | the image owes us nothing, and we print next
        lea     msg_bootback, %a0
        bra     puts

bs_initfail:
        cmp.b   #5, %d0
        bne     bs_nocard
        lea     msg_bs_empty, %a0
        bra     puts
bs_nocard:
        lea     msg_bs_nocard, %a0
        bra     puts
bs_noread:
        lea     msg_bs_noread, %a0
        bra     puts
bs_nomagic:
        lea     msg_bs_nomagic, %a0
        bra     puts
bs_badhdr:
        lea     msg_bs_badhdr, %a0
        bra     puts
bs_badsum:
        lea     msg_bs_badsum, %a0
        bsr     puts
        move.l  %d4, %d0
        bsr     puthex32
        lea     msg_bs_wanted, %a0
        bsr     puts
        move.l  SDBUF+HDRSUM, %d0
        bsr     puthex32
        lea     crlf, %a0
        bra     puts

| ---------------------------------------------------------------------------
| I <addr> <len> [<entry>] -- install an image from SRAM onto the card so it boots.
|
| This is the command that makes a blank card usable with nothing but a serial line: load an
| image with L, install it with I, reset. The header is built here rather than on the host, so
| the checksum that gets written is computed by the same code that will later verify it.
| ---------------------------------------------------------------------------
cmd_i:
        bsr     skipspace
        bsr     parsehex
        tst.w   %d1
        beq     cmd_err
        move.l  %d0, %d6                     | load/source address
        bsr     skipspace
        bsr     parsehex
        tst.w   %d1
        beq     cmd_err
        move.l  %d0, %d5                     | length
        tst.l   %d5
        beq     cmd_err
        cmp.l   #USERBASE, %d6
        bcs     ci_range
        move.l  %d6, %d0
        add.l   %d5, %d0
        cmp.l   #TESTEND, %d0
        bhi     ci_range
        | Optional entry point, defaulting to the load address.
        move.l  %d6, %d3
        bsr     skipspace
        tst.b   (%a3)
        beq     ci_entry_done
        bsr     parsehex
        tst.w   %d1
        beq     cmd_err
        move.l  %d0, %d3
        cmp.l   %d6, %d3
        bcs     ci_range
        move.l  %d6, %d0
        add.l   %d5, %d0
        cmp.l   %d0, %d3
        bcc     ci_range
ci_entry_done:
        | Park all three before going near the card: sdinit drives commands of its own and uses
        | %d3 as the command index, %d5 as the CRC byte and %d6 as the card version.
        move.l  %d6, IADDR
        move.l  %d5, ILEN
        move.l  %d3, IENTRY

        bsr     sdinit
        tst.b   %d0
        bne     ci_nocard

        | Read sector 0 and patch only the header into it, rather than building a fresh sector.
        | This is what makes the card dual-use with a filesystem. On a card formatted to the SD
        | specification, sector 0 is an MBR, and an MBR has exactly two regions anything cares
        | about: the partition table at offset 446 and the $55AA signature at 510. Bytes 0-445
        | are x86 boot code, which nothing on this board will ever execute -- so the boot header
        | and a partition table coexist, and a PC can still mount the card's filesystem.
        |
        | The image itself needs no special placement, because the first partition on such a card
        | starts well into the device (8192 on the card this was developed against) and sectors
        | 1 onwards are an untouched gap. 8191 spare sectors is 4MB, eight times the whole SRAM,
        | so an image cannot outgrow it.
        |
        | A sector 0 that cannot be read -- a genuinely raw card that has never been formatted --
        | falls back to starting from zeros.
        lea     SDBUF, %a1
        moveq   #0, %d4
        bsr     sdread
        tst.b   %d0
        beq     ci_got0
        lea     SDBUF, %a1
        move.w  #511, %d7
ci_zero:
        clr.b   (%a1)+
        dbra    %d7, ci_zero
ci_got0:
        | Clear the header area only, so stale fields from an earlier install cannot survive
        | into this one, and leave every other byte of the sector exactly as it was.
        lea     SDBUF, %a1
        moveq   #HDRSIZE-1, %d7
ci_zhdr:
        clr.b   (%a1)+
        dbra    %d7, ci_zhdr

        | sdread clobbered these, which is why they were parked in memory.
        move.l  IADDR, %d6
        move.l  ILEN, %d5
        move.l  IENTRY, %d3

        move.l  #BOOTMAGIC, SDBUF
        move.l  %d6, SDBUF+HDRLOAD
        move.l  %d5, SDBUF+HDRLEN
        move.l  %d3, SDBUF+HDRENTRY

        move.l  %d6, %a1
        move.l  %d5, %d2
        moveq   #0, %d4
ci_sum:
        moveq   #0, %d0
        move.b  (%a1)+, %d0
        rol.l   #1, %d4
        add.l   %d0, %d4
        subq.l  #1, %d2
        bne     ci_sum
        move.l  %d4, SDBUF+HDRSUM

        | Image first, header last. If the write is interrupted -- card pulled, power lost --
        | a card with no valid magic falls back to the monitor, where a card with a good header
        | and half an image would checksum-fail at best and jump into rubbish at worst.
        move.l  %d5, %d0
        add.l   #511, %d0
        lsr.l   #8, %d0
        lsr.l   #1, %d0
        move.l  %d0, BCOUNT
        move.l  #1, BSECTOR
        move.l  %d6, BDEST
        lea     msg_installing, %a0
        bsr     puts
ci_loop:
        move.l  BSECTOR, %d4
        move.l  BDEST, %a1
        bsr     sdwrite
        tst.b   %d0
        bne     ci_wfail
        addq.l  #1, BSECTOR
        add.l   #512, BDEST
        subq.l  #1, BCOUNT
        bne     ci_loop

        lea     SDBUF, %a1
        moveq   #0, %d4
        bsr     sdwrite
        tst.b   %d0
        bne     ci_wfail

        lea     msg_installed, %a0
        bsr     puts
        bra     monitor

ci_wfail:
        move.l  %d0, -(%sp)
        lea     msg_sdfail, %a0
        bsr     puts
        move.l  (%sp)+, %d0
        bsr     puthex8
        lea     crlf, %a0
        bsr     puts
        bra     monitor
ci_nocard:
        bsr     sd_initfail
        bra     monitor
ci_range:
        lea     msg_range, %a0
        bsr     puts
        bra     monitor

msg_booting:      .asciz "booting from sd... "
msg_bootok:       .asciz "ok\r\n"
msg_bootback:     .asciz "boot image returned\r\n"
msg_installing:   .asciz "writing image... "
msg_installed:    .asciz "installed\r\n"
msg_bs_nocard:    .asciz "sd boot: card did not initialise\r\n"
msg_bs_empty:     .asciz "sd boot: slot is empty\r\n"
msg_bs_noread:    .asciz "sd boot: read failed\r\n"
msg_bs_nomagic:   .asciz "sd boot: no boot header on sector 0\r\n"
msg_bs_badhdr:    .asciz "sd boot: header rejected\r\n"
msg_bs_badsum:    .asciz "sd boot: checksum "
msg_bs_wanted:    .asciz " but the header says "
        .even
