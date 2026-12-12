/* microSD over the FPGA's SPI master, in SPI mode.
 *
 * A port of the boot ROM's firmware/m68k/sd.S, which was debugged on this hardware -- the
 * sequence, the retry counts and the 520-byte flush are all carried over deliberately rather
 * than rewritten from the specification. The ROM's copy stays where it is: it is the frozen
 * bootstrap that loads this image, and it only needs to read sectors. This is the driver the
 * operating system uses, and it can grow (multi-block reads, better retry policy) without a
 * Quartus compile.
 *
 * There is no timer on this board, so every timeout is a counted loop. The counts are generous
 * because the cost of being wrong is a hang.
 */
#include "board.h"
#include "sd_spi.h"

#define TYPE_NONE  0
#define TYPE_BYTE  1   /* standard capacity: command argument is a byte offset */
#define TYPE_BLOCK 2   /* SDHC/SDXC: command argument is a sector number */

/* The card always sends a CRC16 after a data block, and until now this driver read it and threw
 * it away -- so a corrupted transfer was indistinguishable from a good one, which is exactly the
 * wrong property when the SPI transport is the thing under suspicion. Checking is off by default
 * because it costs 4096 shifts per sector and the DOS reads a lot of sectors; the sweep turns it
 * on. A table-driven CRC would make it cheap enough to leave on permanently.
 *
 * CRC-16-CCITT, polynomial x^16 + x^12 + x^5 + 1, initial value zero, as the SD specification
 * requires for data blocks. */
static int           sd_crc_on;
static unsigned long sd_crc_bad;

static unsigned short crc16(const unsigned char *p, int n)
{
    unsigned short c = 0;
    int i, j;
    for (i = 0; i < n; i++) {
        c = (unsigned short)(c ^ ((unsigned short)p[i] << 8));
        for (j = 0; j < 8; j++)
            c = (unsigned short)((c & 0x8000u) ? (unsigned short)((c << 1) ^ 0x1021u)
                                               : (unsigned short)(c << 1));
    }
    return c;
}

void sd_crc_check(int on)        { sd_crc_on = on; }
unsigned long sd_crc_errors(void) { return sd_crc_bad; }
void sd_crc_reset(void)          { sd_crc_bad = 0; }

static unsigned char sd_ctl;
static unsigned char sd_type;
static unsigned char sd_last_r1;
static unsigned long sd_blocks;

static void ctl_write(unsigned char v)
{
    sd_ctl = v;
    SPI_CTL = v;
}

/* No race in polling busy straight after the write: the FPGA raises busy at the settling point
 * inside the write bus cycle, well before that cycle ends, and the poll cannot begin until the
 * next one starts. */
static unsigned char xfer(unsigned char b)
{
    SPI_DATA = b;
    while (SPI_STAT & SPI_BUSY)
        ;
    return SPI_DATA;
}

static unsigned char rx(void)
{
    return xfer(0xFF);   /* MOSI must idle high while the card talks */
}

static void cs(int on)
{
    ctl_write((unsigned char)(on ? (sd_ctl | SPI_CS) : (sd_ctl & ~SPI_CS)));
}

static void fast(int on)
{
    ctl_write((unsigned char)(on ? (sd_ctl | SPI_FAST) : (sd_ctl & ~SPI_FAST)));
}

/* Only CMD0 and CMD8 need a real CRC: checking is off in SPI mode until something turns it on,
 * and 0x01 is the universal "dummy CRC, stop bit set". */
static unsigned char sd_cmd(unsigned char idx, unsigned long arg, unsigned char crc)
{
    unsigned char r;
    int n;

    rx();                /* one idle byte: cards want a clock between select and command */
    xfer((unsigned char)(0x40 | idx));
    xfer((unsigned char)(arg >> 24));
    xfer((unsigned char)(arg >> 16));
    xfer((unsigned char)(arg >> 8));
    xfer((unsigned char)arg);
    xfer(crc);

    for (n = 0; n < 16; n++) {      /* the spec allows 8 bytes of NCR; 16 costs nothing */
        r = rx();
        if (!(r & 0x80)) {
            sd_last_r1 = r;
            return r;
        }
    }
    sd_last_r1 = 0xFF;
    return 0xFF;
}

int sd_present(void)
{
    return (SPI_STAT & SPI_CDPIN) ? 0 : 1;   /* active low, established by observation */
}

int sd_initialized(void)
{
    return sd_type != TYPE_NONE;
}

unsigned long sd_capacity_blocks(void)
{
    return sd_blocks;
}

/* CMD9 SEND_CSD. Only the CSD v2 layout (SDHC/SDXC) is decoded: C_SIZE is bits 69:48, and the
 * capacity is (C_SIZE + 1) * 512KB, so (C_SIZE + 1) * 1024 sectors. v1 cards report 0, which
 * only matters to f_mkfs and f_fdisk -- neither is compiled in. */
static void read_capacity(void)
{
    unsigned char csd[16];
    int i;

    sd_blocks = 0;
    cs(1);
    if (sd_cmd(9, 0, 0x01) == 0) {
        for (i = 0; i < 20000; i++) {
            unsigned char t = rx();
            if (t == 0xFE)
                break;
            if (t != 0xFF) { cs(0); return; }
        }
        for (i = 0; i < 16; i++)
            csd[i] = rx();
        rx(); rx();                      /* CRC */
        if ((csd[0] >> 6) == 1) {        /* CSD version 2 */
            unsigned long c_size = ((unsigned long)(csd[7] & 0x3F) << 16)
                                 | ((unsigned long)csd[8] << 8)
                                 | (unsigned long)csd[9];
            sd_blocks = (c_size + 1UL) << 10;
        }
    }
    cs(0);
}

int sd_init(void)
{
    int i, v2;

    sd_type = TYPE_NONE;

    /* Short-circuit on the card-detect switch: with an empty slot the alternative is a flush
     * followed by ten CMD0 retries that can only fail, reported as R1 = FF -- indistinguishable
     * from a card that is present but broken. */
    if (!sd_present())
        return 5;

    ctl_write(0);                        /* CS released, 391kHz */

    /* 520 bytes, not the spec's 74 clocks. A card interrupted part-way through sending a data
     * block goes on driving MISO and ignores every command until that block has been clocked
     * out of it; 520 covers a 512-byte block plus its token and CRC. 13ms, once. */
    for (i = 0; i < 520; i++)
        rx();

    cs(1);

    for (i = 0; i < 10; i++)
        if (sd_cmd(0, 0, 0x95) == 0x01)  /* GO_IDLE_STATE, real CRC still mandatory */
            break;
    if (i == 10) { cs(0); return 1; }

    /* CMD8 tells v1 from v2, which decides whether ACMD41 may carry the HCS bit. A v2 card
     * echoes the check pattern; a v1 card rejects the command as illegal. */
    {
        unsigned char r1 = sd_cmd(8, 0x000001AAUL, 0x87);
        unsigned char echo = 0;
        for (i = 0; i < 4; i++)
            echo = rx();                 /* the trailer is four bytes either way */
        if (r1 & 0x04) {
            v2 = 0;
        } else if (echo == 0xAA) {
            v2 = 1;
        } else {
            cs(0);
            return 4;
        }
    }

    /* A card is allowed up to a second to leave idle. One round is CMD55 + CMD41 at 391kHz. */
    for (i = 0; i < 20000; i++) {
        sd_cmd(55, 0, 0x01);
        if (sd_cmd(41, v2 ? 0x40000000UL : 0UL, 0x01) == 0)
            break;
    }
    if (i == 20000) { cs(0); return 2; }

    /* CMD58 READ_OCR: the CCS bit (OCR bit 30) decides block versus byte addressing. Getting it
     * wrong reads the right data from the wrong place, which is worse than failing. */
    if (sd_cmd(58, 0, 0x01) != 0) { cs(0); return 3; }
    {
        unsigned char ocr = rx();
        rx(); rx(); rx();
        if (ocr & 0x40) {
            sd_type = TYPE_BLOCK;
        } else {
            sd_type = TYPE_BYTE;
            sd_cmd(16, 512, 0x01);       /* byte addressed: nail the block length to 512 */
        }
    }

    cs(0);
    fast(1);
    read_capacity();
    return 0;
}

static unsigned long arg_for(unsigned long lba)
{
    return (sd_type == TYPE_BLOCK) ? lba : (lba << 9);
}

/* Failure reporting, kept in the driver rather than inferred by the caller. FatFs collapses
 * everything disk_read can say into FR_DISK_ERR, which tells you nothing about which sector or
 * which stage of the transfer went wrong -- and "intermittent" is exactly the case where that
 * matters. */
/* Recovery after any failed transfer. Worked out on this card with a probe rather than read off
 * the specification, because the specification did not predict it:
 *
 *  - After a read's error token the card is still in its sending-data state, even for a single
 *    block: every later read got R1=0 and then no token at all. Extra clocks and CMD13 did not
 *    help; CMD12 (stop transmission) did, and it answered with R1=40 rather than "illegal
 *    command", which is what says the card thought a transfer was still running.
 *  - OUT_OF_RANGE is a clear-on-read status bit that the card reports as a parameter error
 *    (R1=40) in the NEXT command's response until something reads it. A write past the end is
 *    even ACCEPTED by its data response (E5); only CMD13 shows the error (R2 = 40 80).
 *
 * So: CMD12, wait out its busy, then CMD13 so the status reads clear. CMD12 when nothing needs
 * stopping answered R1=0 here; on another card it might set illegal-command in its own response,
 * which is harmless. Without this, a failed read took the next one down with it. */
static void recover(void)
{
    unsigned long n;

    cs(1);
    sd_cmd(12, 0, 0x01);
    for (n = 0; n < 200000UL && rx() != 0xFF; n++)
        ;                                /* R1b: busy while it stops */
    cs(0);
    rx();
    cs(1);
    sd_cmd(13, 0, 0x01);
    rx();                                /* R2's second byte */
    cs(0);
    rx();
}

static void read_fail(unsigned long lba, int stage, unsigned char tok)
{
    con_puts("[sd read fail lba=");
    con_puthex32(lba);
    con_puts(" stage=");
    con_putdec((unsigned long)stage);
    con_puts(" r1=");
    con_puthex8(sd_last_r1);
    con_puts(" tok=");
    con_puthex8(tok);
    con_puts("]\n");
}

int sd_read_block(unsigned long lba, unsigned char *buf)
{
    int i;
    int stage = 0;
    unsigned char tok = 0;

    if (sd_type == TYPE_NONE)
        return 2;
    cs(1);
    if (sd_cmd(17, arg_for(lba), 0x01) != 0) {
        stage = 1;                       /* the card rejected or ignored CMD17 */
        goto fail;
    }

    /* The card sends FF until ready, then either the data token FE or an error token (top four
     * bits zero). Telling them apart is the difference between a clean failure and 512 bytes of
     * garbage. */
    for (i = 0; i < 20000; i++) {
        tok = rx();
        if (tok == 0xFE)
            goto data;
        if (tok != 0xFF) {
            stage = 2;                   /* an error token: the card says why in its low bits */
            goto fail;
        }
    }
    stage = 3;                           /* the card never produced a token at all */
    goto fail;

data:
    for (i = 0; i < 512; i++)
        buf[i] = rx();
    {
        /* The CRC16 is always sent and always meaningful, whatever SPI mode does to COMMAND
         * CRC checking. It is counted rather than returned as an error so that enabling the
         * check cannot change what the DOS does -- the count is the diagnostic. */
        unsigned short got = (unsigned short)((unsigned short)rx() << 8);
        got = (unsigned short)(got | rx());
        if (sd_crc_on && got != crc16(buf, 512))
            sd_crc_bad++;
    }
    cs(0);
    return 0;

fail:
    cs(0);
    rx(); rx();                          /* clocks with CS high, so a stuck card lets go */
    read_fail(lba, stage, tok);          /* first, so it reports the failing command's R1 */
    recover();
    return 1;
}

static void write_fail(unsigned long lba, int stage, unsigned char tok)
{
    con_puts("[sd write fail lba=");
    con_puthex32(lba);
    con_puts(" stage=");
    con_putdec((unsigned long)stage);
    con_puts(" r1=");
    con_puthex8(sd_last_r1);
    con_puts(" tok=");
    con_puthex8(tok);
    con_puts("]\n");
}

/* One 512-byte block, CMD24. Stages, as write_fail reports them:
 *   1  the card rejected CMD24 -- out of range, or not ready
 *   2  the data response was not "accepted" (tok holds it: 0x0B CRC error, 0x0D write error)
 *   3  the card was still busy programming after the counted time limit
 *   4  CMD13 reports an error (r1, and tok = the second status byte): a failed program, or
 *      OUT_OF_RANGE for a block past the end, which the data response does not show
 * The data response only says the card took the block; whether the flash was programmed is in
 * the status register, so a write is not reported done until CMD13 says so. */
int sd_write_block(unsigned long lba, const unsigned char *buf)
{
    int i;
    int stage = 0;
    unsigned char tok = 0;
    unsigned long n;

    if (sd_type == TYPE_NONE)
        return 2;
    cs(1);
    if (sd_cmd(24, arg_for(lba), 0x01) != 0) {
        stage = 1;
        goto fail;
    }
    rx();                                /* at least one byte between response and token */
    xfer(0xFE);
    for (i = 0; i < 512; i++)
        xfer(buf[i]);
    rx(); rx();                          /* CRC: ignored in SPI mode unless CMD59 turned it on */
    tok = rx();
    if ((tok & 0x1F) != 0x05) {          /* data response: xxx0sss1, 010 = accepted */
        stage = 2;
        goto fail;
    }
    /* The card now holds MISO low while it programs flash, for up to 250ms. */
    for (n = 0; n < 200000UL; n++)
        if (rx())
            goto programmed;
    stage = 3;
    goto fail;

programmed:
    /* CMD13's R2 response is R1 followed by a second status byte; both are zero when the
     * programming succeeded. A write past the end gets this far -- its data response says
     * accepted -- and only shows up here, as 40 80. Both bytes are read either way. */
    {
        unsigned char r1 = sd_cmd(13, 0, 0x01);
        tok = rx();
        if (r1 != 0 || tok != 0) {
            stage = 4;
            goto fail;
        }
    }
    cs(0);
    rx();
    return 0;

fail:
    cs(0);
    rx(); rx();
    write_fail(lba, stage, tok);
    recover();
    return 1;
}
