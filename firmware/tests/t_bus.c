/* Layer 0: the CPU bus itself, under the access pattern that actually failed.
 *
 * t_sram checks that memory holds what is written, with simple loops, and it passes. The fault
 * still open is different: a MOVEM restore in dir_next read two longs back with the LOW byte
 * wrong ($0017FF54 came back $0017FFDD, $001027A8 came back $0010277B -- the second was a return
 * address), and the bus trace showed no write in between carrying either bad value. That points
 * at the bus or the board, not at software, so this suite hammers that exact pattern with
 * nothing else running, and classifies every error it finds.
 */
#include "t.h"

void con_puts(const char *s);
void con_puthex8(unsigned char v);
void con_puthex32(unsigned long v);
void con_putdec(unsigned long v);

void bus_burst(const unsigned long *in, unsigned long *out1, unsigned long *out2);

#define ITERS 12000UL        /* per pattern group; ~1s each at 6.25MHz */

static unsigned long in[6], o1[6], o2[6];
static unsigned long lfsr = 0xACE1UL;
static unsigned long transient, sticky, shown;

static unsigned long rnd(void)
{
    /* 32-bit Galois LFSR: cheap, and every bit pattern gets a turn. */
    lfsr = (lfsr >> 1) ^ (-(long)(lfsr & 1UL) & 0xD0000001UL);
    return lfsr;
}

static void report(unsigned long iter, int k)
{
    if (shown >= 6) return;
    shown++;
    con_puts("   bad long ");
    con_putdec((unsigned long)k);
    con_puts(" iter ");
    con_putdec(iter);
    con_puts(": wrote $");  con_puthex32(in[k]);
    con_puts(" read1 $");   con_puthex32(o1[k]);
    con_puts(" read2 $");   con_puthex32(o2[k]);
    con_puts(o1[k] == o2[k] ? "  (both reads agree: the cell changed)\r\n"
                            : "  (reads disagree: transient)\r\n");
}

static void run(const char *name, void (*fill)(unsigned long))
{
    unsigned long it;
    int k;
    for (it = 0; it < ITERS; it++) {
        fill(it);
        bus_burst(in, o1, o2);
        for (k = 0; k < 6; k++) {
            int ok = (o1[k] == in[k]) && (o2[k] == in[k]);
            t_soak(ok);
            if (!ok) {
                if (o1[k] == o2[k]) sticky++; else transient++;
                report(it, k);
            }
        }
    }
    t_soak_end(name, 0);
}

/* The frame that failed in dir_next, verbatim: d2-d5, a2, a3. */
static void fill_failed(unsigned long it)
{
    (void)it;
    in[0] = 0x0000001CUL; in[1] = 0x00000009UL; in[2] = 0x05E1A800UL;
    in[3] = 0x0000FFFFUL; in[4] = 0x0017FF54UL; in[5] = 0x00103A05UL;
}

/* Low-byte walks: the lane that failed, one bit at a time, and inverted. */
static void fill_lowbyte(unsigned long it)
{
    int k;
    for (k = 0; k < 6; k++) {
        unsigned long b = 1UL << ((it + (unsigned long)k) & 7UL);
        in[k] = ((it + (unsigned long)k) & 8UL) ? (0x0017FF00UL | (~b & 0xFFUL))
                                                : (0x00102700UL | b);
    }
}

static void fill_random(unsigned long it)
{
    int k;
    (void)it;
    for (k = 0; k < 6; k++) in[k] = rnd();
}

int main(void)
{
    t_begin("bus");
    run("the dir_next frame that failed, 12000x", fill_failed);
    run("low-byte walking ones and zeros, 12000x", fill_lowbyte);
    run("random longs, 12000x", fill_random);

    con_puts("   errors: ");
    con_putdec(transient); con_puts(" transient, ");
    con_putdec(sticky);    con_puts(" with both reads agreeing\r\n");
    return t_end();
}
