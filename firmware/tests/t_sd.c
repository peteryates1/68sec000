/* Layer 2: the SD card driver, on top of the FPGA's SPI master.
 *
 * The transport itself is measured separately and much harder by firmware/sdsweep, which sweeps
 * the clock rate. This suite is about the DRIVER's contract: that init works and is repeatable,
 * that a read returns the same bytes every time with a valid CRC16, and that the capacity and
 * card-detect answers are sane.
 */
#include "board.h"
#include "sd_spi.h"
#include "t.h"

void con_puts(const char *s);

#define SOAK_READS 60

static unsigned char ref[512];
static unsigned char buf[512];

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
    if (cap > 0 && cap < 0x08000000UL)
        t_check(sd_read_block(cap + 16UL, buf) != 0, "a read past the end fails cleanly");

    sd_crc_check(0);
    return t_end();
}
