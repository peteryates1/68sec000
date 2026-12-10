/* Layer 1: the SRAM and the FPGA's bus timing for it.
 *
 * The boot ROM already does an address-as-data pass over the whole chip, so this is not about
 * finding dead cells. It is about the access WIDTHS and patterns the compiler actually emits --
 * byte, word and long, aligned and read-modify-write -- because the glue terminates every cycle
 * itself and a width it gets wrong would look like memory corruption from software.
 */
#include "t.h"

#define SCRATCH ((volatile unsigned char *)0x110000UL)
#define SCRATCH_LONGS 2048            /* 8KB, above this image and well below the stack */

void con_puts(const char *s);

int main(void)
{
    volatile unsigned char  *b = SCRATCH;
    volatile unsigned short *w = (volatile unsigned short *)SCRATCH;
    volatile unsigned long  *l = (volatile unsigned long *)SCRATCH;
    unsigned long i;

    t_begin("sram");

    /* Widths, one at a time, at an aligned address. */
    b[0] = 0x5A;              t_checku(b[0], 0x5A, "byte write/read");
    b[1] = 0xA5;              t_checku(b[1], 0xA5, "byte write/read, odd address");
    t_checku(b[0], 0x5A, "neighbouring byte undisturbed");
    w[0] = 0x1234;            t_checku(w[0], 0x1234, "word write/read");
    t_checku(b[0], 0x12, "word write lands big-endian (high byte first)");
    t_checku(b[1], 0x34, "word write lands big-endian (low byte second)");
    l[0] = 0x89ABCDEFUL;      t_checku(l[0], 0x89ABCDEFUL, "long write/read");
    t_checku(w[0], 0x89AB, "long write, high word");
    t_checku(w[1], 0xCDEF, "long write, low word");

    /* Read-modify-write, which is a separate bus pattern from either a read or a write. */
    l[0] = 0;
    for (i = 0; i < 8; i++)
        l[0] |= (1UL << (i * 4));
    t_checku(l[0], 0x11111111UL, "read-modify-write accumulates");

    /* Address-as-data over a block, written then verified as a second pass, so a write that
     * lands at the wrong address is caught rather than being read back from where it went. */
    for (i = 0; i < SCRATCH_LONGS; i++)
        l[i] = (unsigned long)(SCRATCH + i * 4);
    for (i = 0; i < SCRATCH_LONGS; i++)
        t_soak(l[i] == (unsigned long)(SCRATCH + i * 4));
    t_soak_end("address-as-data, 2048 longs", 0);

    /* The inverse pattern too: a stuck high bit would pass the test above at every address
     * whose own value happens to have that bit set. */
    for (i = 0; i < SCRATCH_LONGS; i++)
        l[i] = ~(unsigned long)(SCRATCH + i * 4);
    for (i = 0; i < SCRATCH_LONGS; i++)
        t_soak(l[i] == ~(unsigned long)(SCRATCH + i * 4));
    t_soak_end("inverted address-as-data", 0);

    /* Byte-granular walk over a smaller block, which exercises /UDS and /LDS separately on
     * every cycle rather than always together. */
    for (i = 0; i < 4096; i++)
        b[i] = (unsigned char)(i ^ 0x5A);
    for (i = 0; i < 4096; i++)
        t_soak(b[i] == (unsigned char)(i ^ 0x5A));
    t_soak_end("byte walk, 4096 bytes", 0);

    return t_end();
}
