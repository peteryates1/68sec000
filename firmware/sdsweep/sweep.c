/* SD transport sweep: exercise the card over SPI at a range of clock rates and find where it
 * stops being reliable.
 *
 * WHY THIS EXISTS. The SPI master in the FPGA had to be de-rated from 12.5MHz to 3.125MHz during
 * bring-up because every fast transfer failed, and the fix was found empirically rather than
 * derived -- so the margin at the rate we settled on has never been measured. An intermittent
 * stack corruption elsewhere in the system is currently unexplained, and a transport that
 * occasionally returns bad data would send the SD and FatFs layers down rare error paths, which
 * is one of the two hypotheses that fit the evidence. This measures the transport directly.
 *
 * It deliberately involves nothing above the driver: no FatFs, no DOS, no system calls. The only
 * things being tested are the FPGA's SPI master, the wiring and the card.
 *
 * Errors are detected three ways, strongest first:
 *   - the data-block CRC16, which the card always computes and which this driver now checks;
 *   - comparison against a reference block read at the slowest rate;
 *   - the driver's own failure return, which catches a missing or error data token.
 */
#include "board.h"
#include "sd_spi.h"

void con_puts(const char *s);
void con_putc(char c);
void con_puthex8(unsigned char v);
void con_puthex32(unsigned long v);
void con_putdec(unsigned long v);

/* Two builds from one source. The sweep walks the whole rate range to find the cliff; the soak
 * hammers the operating rate and one step up, because "we found no errors in 96 reads" and "we
 * found no errors in 1000" are very different claims when the thing being exonerated is a
 * suspect in an intermittent fault. */
#ifdef SOAK
#define REPEATS 250
#else
#define REPEATS 24        /* reads per rate per LBA */
#endif
#define NLBA    4

static unsigned char ref[NLBA][512];
static unsigned char buf[512];

/* Half-period values to try, slowest first. rate = 50000 / (2 * (d + 1)) kHz. */
#ifdef SOAK
static const unsigned char divs[] = { 7, 3 };      /* 3.125MHz, the rate in use, and 6.25MHz */
#else
static const unsigned char divs[] = { 63, 31, 15, 11, 7, 5, 4, 3, 2, 1 };
#endif

static const unsigned long lbas[NLBA] = { 0, 1, 64, 1024 };

static void pad(unsigned long v, int w)
{
    unsigned long t = v;
    int n = 1;
    while (t >= 10) { t /= 10; n++; }
    while (n++ < w) con_putc(' ');
    con_putdec(v);
}

static unsigned long khz(unsigned char d)
{
    return 50000UL / (2UL * ((unsigned long)d + 1UL));
}

static int slow_reinit(void)
{
    SPI_DIV = 0;                 /* hand the rate back to SPI_FAST, i.e. 391kHz for init */
    return sd_init();
}

int main(void)
{
    int i, k, r;
    unsigned char d;

    con_puts("\r\nSD transport sweep\r\n");
    con_puts("nothing above the driver is involved: no FatFs, no DOS\r\n\r\n");

    if (!sd_present()) {
        con_puts("no card in the slot\r\n");
        return 1;
    }
    if (slow_reinit() != 0) {
        con_puts("card would not initialise at 391kHz -- stopping\r\n");
        return 1;
    }
    sd_crc_check(1);

    /* A reference for each LBA, taken at the slowest rate and only accepted if two consecutive
     * reads agree and both pass CRC. Without that the whole sweep could be measured against a
     * bad reference. */
    con_puts("reference blocks at ");
    con_putdec(khz(63));
    con_puts("kHz: ");
    for (k = 0; k < NLBA; k++) {
        int tries;
        for (tries = 0; tries < 6; tries++) {
            sd_crc_reset();
            if (sd_read_block(lbas[k], ref[k]) != 0) continue;
            if (sd_crc_errors() != 0) continue;
            if (sd_read_block(lbas[k], buf) != 0) continue;
            if (sd_crc_errors() != 0) continue;
            for (i = 0; i < 512; i++) if (ref[k][i] != buf[i]) break;
            if (i == 512) break;
        }
        if (tries == 6) {
            con_puts("\r\nLBA ");
            con_puthex32(lbas[k]);
            con_puts(" would not read consistently even at the slowest rate -- stopping\r\n");
            return 1;
        }
        con_putc('.');
    }
    con_puts(" ok\r\n\r\n");

    con_puts("  rate   div   reads   CRC bad   mismatch   failed\r\n");
    con_puts("  -----------------------------------------------------\r\n");

    for (r = 0; r < (int)(sizeof divs / sizeof divs[0]); r++) {
        unsigned long bad = 0, diff = 0, failed = 0, reads = 0;

        d = divs[r];
        SPI_DIV = d;
        sd_crc_reset();

        for (k = 0; k < NLBA; k++) {
            for (i = 0; i < REPEATS; i++) {
                int j;
                unsigned long before = sd_crc_errors();
                reads++;
                if (sd_read_block(lbas[k], buf) != 0) { failed++; continue; }
                if (sd_crc_errors() != before) bad++;
                for (j = 0; j < 512; j++) {
                    if (buf[j] != ref[k][j]) { diff++; break; }
                }
            }
        }

        pad(khz(d), 6);
        con_puts("k ");
        pad(d, 5);
        pad(reads, 8);
        pad(bad, 10);
        pad(diff, 11);
        pad(failed, 9);
        if (bad || diff || failed) con_puts("   <-- unreliable");
        con_puts("\r\n");

        /* Recover the card before the next rate: a failed fast transfer can leave it mid-block,
         * and carrying that into the next measurement would blame the wrong rate. */
        if (bad || diff || failed) {
            if (slow_reinit() != 0) {
                con_puts("  card did not come back -- stopping the sweep\r\n");
                break;
            }
            sd_crc_check(1);
        }
    }

    SPI_DIV = 0;
    con_puts("\r\nrate handed back to the SPI_FAST bit\r\n");
    return 0;
}
