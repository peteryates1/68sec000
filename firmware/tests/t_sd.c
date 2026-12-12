/* Layer 2: the SD card driver, on top of the FPGA's SPI master.
 *
 * The transport itself is measured separately and much harder by firmware/sdsweep, which sweeps
 * the clock rate. This suite is about the DRIVER's contract: that init works and is repeatable,
 * that a read returns the same bytes every time with a valid CRC16, and that the capacity and
 * card-detect answers are sane -- and that a write lands where it was sent, reads back exactly,
 * and touches nothing else.
 */
#include "board.h"
#include "sd_spi.h"
#include "t.h"

void con_puts(const char *s);

#define SOAK_READS  60
#define SOAK_WRITES 32
#define SCRATCH     8190UL

static unsigned char ref[512];
static unsigned char buf[512];
static unsigned char mbr[512], save[512], below[512], above[512];

static unsigned long le32(const unsigned char *p)
{
    return (unsigned long)p[0] | ((unsigned long)p[1] << 8) | ((unsigned long)p[2] << 16)
           | ((unsigned long)p[3] << 24);
}

static unsigned long be32(const unsigned char *p)
{
    return ((unsigned long)p[0] << 24) | ((unsigned long)p[1] << 16) | ((unsigned long)p[2] << 8)
           | (unsigned long)p[3];
}

/* Different for every seed and every byte, so a block written to the wrong place or a stale
 * read cannot match by accident. */
static void pattern(unsigned char *p, unsigned seed)
{
    int j;
    for (j = 0; j < 512; j++)
        p[j] = (unsigned char)(j * 7 + seed * 13 + (j >> 8) + (seed >> 3));
}

static int same(const unsigned char *a, const unsigned char *b)
{
    int j;
    for (j = 0; j < 512; j++)
        if (a[j] != b[j])
            return 0;
    return 1;
}

int main(void)
{
    int i, j;
    unsigned long cap;

    t_begin("sd");

    t_check(sd_present(), "a card is in the slot");
    if (!sd_present()) {
        con_puts("   (no card: the rest of this suite cannot run)\r\n");
        return t_end();
    }

    t_checku((unsigned long)sd_init(), 0, "sd_init succeeds");
    t_check(sd_initialized(), "sd_initialized agrees afterwards");

    /* Idempotent: calling init on an already-initialised card must not break it. The boot ROM
     * and the DOS both init the same card in one session, so this is a real sequence. */
    t_checku((unsigned long)sd_init(), 0, "sd_init is repeatable");

    cap = sd_capacity_blocks();
    t_check(cap > 1024UL, "capacity is more than 512KB");
    t_check(cap < 0x10000000UL, "capacity is less than 128GB");

    sd_crc_check(1);
    sd_crc_reset();
    t_checku((unsigned long)sd_read_block(0, ref), 0, "read block 0");
    t_checku(sd_crc_errors(), 0, "block 0 CRC16 is valid");

    /* The same block many times. A driver that works once but corrupts occasionally is the
     * failure mode that matters here, and it is invisible to a single read. */
    sd_crc_reset();
    for (i = 0; i < SOAK_READS; i++) {
        unsigned long before = sd_crc_errors();
        int ok = (sd_read_block(0, buf) == 0) && (sd_crc_errors() == before);
        if (ok) {
            for (j = 0; j < 512; j++)
                if (buf[j] != ref[j]) { ok = 0; break; }
        }
        t_soak(ok);
    }
    t_soak_end("60 reads of block 0 agree and pass CRC", 0);

    /* Different blocks, so an address path fault shows up rather than being masked by always
     * reading the same sector. */
    sd_crc_reset();
    for (i = 0; i < 16; i++) {
        unsigned long lba = (unsigned long)i * 37UL;
        unsigned long before = sd_crc_errors();
        t_soak(sd_read_block(lba, buf) == 0 && sd_crc_errors() == before);
    }
    t_soak_end("16 scattered blocks read with valid CRC", 0);

    /* A read past the end must fail cleanly rather than hang or return stale data. */
    if (cap > 0 && cap < 0x08000000UL) {
        t_check(sd_read_block(cap + 16UL, buf) != 0, "a read past the end fails cleanly");
        t_check(sd_read_block(0, buf) == 0 && same(buf, ref), "... and the next read works");
    }

    /* Writes. They go to one scratch sector in the gap between the MBR and the first partition,
     * where nothing lives: the boot image starts at sector 1 and is a few dozen sectors long,
     * and on this card the FAT volume starts at 8192. The MBR and the boot header are checked
     * first, so on a card laid out differently the writes are refused rather than landing in a
     * filesystem or a boot image. The sector's contents, and its two neighbours', are read first
     * and the sector is put back at the end. */
    con_puts("   .. writes, to scratch sector 8190\r\n");
    sd_crc_reset();
    {
        int safe = sd_read_block(0, mbr) == 0 && mbr[510] == 0x55 && mbr[511] == 0xAA
                   && mbr[450] != 0 && le32(mbr + 454) > SCRATCH + 1;
        if (safe && mbr[0] == '6' && mbr[1] == '8' && mbr[2] == 'S' && mbr[3] == 'B')
            safe = 1UL + (be32(mbr + 8) + 511UL) / 512UL < SCRATCH - 1;
        t_check(safe, "sector 8190 is outside the partition and the boot image");
        if (!safe) {
            sd_crc_check(0);
            return t_end();
        }
    }
    t_checku((unsigned long)(sd_read_block(SCRATCH - 1, below) | sd_read_block(SCRATCH, save)
                             | sd_read_block(SCRATCH + 1, above)), 0,
             "read the scratch sector and its neighbours");

    pattern(ref, 1);
    t_checku((unsigned long)sd_write_block(SCRATCH, ref), 0, "write a pattern");
    t_checku((unsigned long)sd_read_block(SCRATCH, buf), 0, "read it back");
    t_check(same(buf, ref), "... and it is the pattern");
    for (j = 0; j < 512; j++)
        ref[j] = (unsigned char)~ref[j];
    t_checku((unsigned long)sd_write_block(SCRATCH, ref), 0, "write its inverse");
    t_checku((unsigned long)sd_read_block(SCRATCH, buf), 0, "read that back");
    t_check(same(buf, ref), "... and every bit flipped");

    for (i = 0; i < SOAK_WRITES; i++) {
        unsigned long before = sd_crc_errors();
        pattern(ref, (unsigned)i + 2);
        t_soak(sd_write_block(SCRATCH, ref) == 0 && sd_read_block(SCRATCH, buf) == 0
               && sd_crc_errors() == before && same(buf, ref));
    }
    t_soak_end("32 writes, each read back with valid CRC", 0);

    t_check(sd_read_block(SCRATCH - 1, buf) == 0 && same(buf, below)
            && sd_read_block(SCRATCH + 1, buf) == 0 && same(buf, above),
            "the neighbouring sectors are untouched");

    t_checku((unsigned long)sd_write_block(SCRATCH, save), 0, "put the scratch sector back");
    t_check(sd_read_block(SCRATCH, buf) == 0 && same(buf, save), "... as it was");

    /* A write past the end must fail cleanly, and leave the card usable. */
    if (cap > 0 && cap < 0x08000000UL) {
        t_check(sd_write_block(cap + 16UL, ref) != 0, "a write past the end fails cleanly");
        t_check(sd_read_block(0, buf) == 0 && same(buf, mbr), "... and the card still reads");
    }

    sd_crc_check(0);
    return t_end();
}
