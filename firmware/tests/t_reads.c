/* Layer 0b: reads, and nothing else.
 *
 * The fault left after the /WE fix changes SRAM cells that no CPU write cycle addressed (see
 * docs/board-notes.md, "The fault left after the /WE fix is electrical"). Every corrupted cell
 * was being READ at about the time it changed, and six of seven corruptions only SET bits. So
 * this suite fills memory and then only reads it, in the bus patterns that matter, and counts
 * the words that changed. Nothing between a fill and a check writes to the buffer, so any change
 * is a write the CPU never made.
 *
 * What it produces is a RATE, and that is the point of it. The FatFs failure is one deterministic
 * event whose position moves with every FPGA build: it can say "this build fails" but never
 * "this build is better". Changed words per million reads can compare builds -- and I/O
 * settings -- on a number.
 *
 * Every check repairs what it finds, so each round starts from a clean buffer and one bad cell
 * is not counted again round after round.
 */
#include "t.h"
#include "board.h"

void rd_movem(const void *p, unsigned long blocks);
void rd_words(const void *p, unsigned long groups);
void rd_mixed(const void *p, const void *rom, unsigned long groups);

extern const unsigned short __text_end[];
#define TEXT_START ((const unsigned short *)0x101000UL)

#define BUF      ((volatile unsigned short *)0x120000UL)
#define BLOCKS   1260UL                    /* x 52 bytes = 65520 bytes */
#define WORDS    (BLOCKS * 26UL)           /* 32760 */
#define CODE     0x140000UL
#define REPS     2000UL                    /* x 5 words: 20000 bytes of code */
#define CWORDS   (REPS * 5UL + 1UL)
#define ROM      ((const volatile unsigned short *)0xE00000UL)
#define ROMWORDS 4096UL

/* Optional selection, deposited by tools/readstress.py with the monitor's D command before the
 * image is started: "RS", then a style mask, a pattern mask, passes per round and rounds. Absent
 * (which is how tools/runtests.py runs it), everything runs with the defaults. */
#define CFG      ((volatile unsigned char *)0x11FFF0UL)
/* Defaults sized to finish inside tools/runtests.py's 180s per suite: about a million reads per
 * style, which at the ~5,600 per million this measured before the fix is thousands of events. */
static int sel_style = 0x1F, sel_pat = 0xFF, passes = 8, rounds = 2;

static unsigned long shown, bits_set, bits_clr;
static volatile unsigned short sink;
static const volatile unsigned short *rom_ffff;

static void puthex16(unsigned short v)
{
    con_puthex8((unsigned char)(v >> 8));
    con_puthex8((unsigned char)v);
}

static unsigned short want(int pat, unsigned long i)
{
    switch (pat) {
    case 0:  return (i & 1UL) ? 0x0000 : 0xFFFF;          /* $FFFF then $0000 */
    case 1:  return (i & 3UL) ? 0x0000 : 0xFFFF;          /* one $FFFF, three $0000 */
    case 2:  return (i & 1UL) ? 0x00FF : 0xFF00;          /* the byte lanes opposed */
    /* How many data lines switch at once, with everything else equal: 8, 8, 12, and 8 under a
     * high byte that never moves. Corruption that tracks this count is the SRAM's own output
     * switching; corruption that does not is something else on the bus. */
    case 4:  return (i & 1UL) ? 0x0000 : 0x00FF;
    case 5:  return (i & 1UL) ? 0x0000 : 0xFF00;
    case 6:  return (i & 1UL) ? 0x0000 : 0x0FFF;
    case 7:  return (i & 1UL) ? 0xFF00 : 0xFFFF;
    case 3: {                                             /* scrambled */
        unsigned long x = i ^ (i << 7) ^ (i >> 5) ^ 0x5A3CUL;
        return (unsigned short)(x ^ (x << 3));
    }
    }
    return 0;
}

static const char *const pat_name[] = { "FFFF/0000", "FFFF/0000x3", "FF00/00FF", "scrambled",
                                        "00FF/0000", "FF00/0000", "0FFF/0000", "FFFF/FF00" };

static void note(volatile unsigned short *p, unsigned short got, unsigned short w,
                 const char *style, const char *pat, int round)
{
    unsigned short s = (unsigned short)(got & ~w), c = (unsigned short)(w & ~got);
    int b;
    for (b = 0; b < 16; b++) {
        if (s & (1u << b)) bits_set++;
        if (c & (1u << b)) bits_clr++;
    }
    if (shown >= 16) return;
    shown++;
    con_puts("   changed $"); con_puthex32((unsigned long)p);
    con_puts(" want $");      puthex16(w);
    con_puts(" got $");       puthex16(got);
    con_puts("  ");           con_puts(style);
    con_puts(" / ");          con_puts(pat);
    if (round < 0) con_puts(" (fill)");
    else { con_puts(" round "); con_putdec((unsigned long)round); }
    con_puts("\r\n");
}

static unsigned long fill_bad;

static unsigned long check(int pat, const char *style, int round)
{
    unsigned long i, bad = 0;
    for (i = 0; i < WORDS; i++) {
        unsigned short w = want(pat, i), g = BUF[i];
        if (g != w) {
            bad++;
            note(&BUF[i], g, w, style, pat_name[pat], round);
            BUF[i] = w;
        }
    }
    return bad;
}

/* SRAM reads while the SPI clock runs. The card is deselected, so it ignores the clock; the
 * point is the edges on sdSclk, sdMosi -- and that sdCsN is the FPGA pin next to /WE. */
static void rd_spi(unsigned long n)
{
    unsigned long i;
    unsigned short acc = 0;
    for (i = 0; i + 8UL <= n; i += 8UL) {
        SPI_DATA = 0x55;                    /* ignored while a transfer is in progress */
        acc += BUF[i];     acc += BUF[i + 1]; acc += BUF[i + 2]; acc += BUF[i + 3];
        acc += BUF[i + 4]; acc += BUF[i + 5]; acc += BUF[i + 6]; acc += BUF[i + 7];
    }
    sink = acc;
}

static const char *const style_name[] = {
    "MOVEM reads", "MOVE.W reads", "FPGA read then SRAM read", "SRAM reads under SPI clock"
};

static void style(int which)
{
    int pat, round, p;
    unsigned long bad = 0, reads = 0, patbad = 0;
    if (which == 2) {
        /* rd_mixed wants an FPGA-answered word that drives every data line high. Searched for
         * here rather than up front: this loop is itself a long run of FPGA reads followed by
         * SRAM fetches, and corrupted its neighbours before any other style had run. */
        unsigned long i;
        rom_ffff = ROM;
        for (i = 0; i < ROMWORDS; i++)
            if (ROM[i] == 0xFFFF) { rom_ffff = &ROM[i]; break; }
        con_puts("   FPGA-side read: $");
        con_puthex32((unsigned long)rom_ffff);
        con_puts(" = $");
        puthex16(*rom_ffff);
        con_puts("\r\n");
    }
    if (which == 3) { SPI_CTL = 0; SPI_DIV = 1; }        /* card deselected; 12.5MHz SCLK */
    for (pat = 0; pat < 8; pat++) {
        unsigned long i;
        if (!(sel_pat & (1 << pat))) continue;
        for (i = 0; i < WORDS; i++) BUF[i] = want(pat, i);
        /* Checked once BEFORE any read pass: a change found here happened during the fill's
         * writes, not during the reads this suite is about. */
        fill_bad += check(pat, "after fill, before reads", -1);
        for (round = 0; round < rounds; round++) {
            unsigned long b;
            for (p = 0; p < passes; p++) {
                switch (which) {
                case 0: rd_movem((const void *)BUF, BLOCKS); break;
                case 1: rd_words((const void *)BUF, WORDS / 16UL); break;
                case 2: rd_mixed((const void *)BUF, (const void *)rom_ffff, WORDS / 8UL); break;
                default: rd_spi(WORDS); break;
                }
                reads += WORDS;
            }
            b = check(pat, style_name[which], round);
            t_soak(b == 0);
            bad += b;
            patbad += b;
        }
        con_puts("   pattern "); con_puts(pat_name[pat]); con_puts(": ");
        con_putdec(patbad); con_puts(" changed\r\n");
        patbad = 0;
    }
    if (which == 3) SPI_DIV = 0;
    con_puts("   ");
    con_puts(style_name[which]);
    con_puts(": ");
    con_putdec(bad);
    con_puts(" words changed in ");
    con_putdec(reads);
    con_puts(" word reads\r\n");
    t_soak_end(style_name[which], 0);
}

/* Code that is only ever fetched: MOVE.L #$FFFFFFFF,D0 then ORI.B #0,D0, repeated -- so every
 * fetch of a $0000 word follows a fetch of $FFFF, as $1020FA followed $1020F8 = $FFFF when that
 * cell was found changed at its first fetch. */
static unsigned short cwant(unsigned long k)
{
    static const unsigned short unit[5] = { 0x203C, 0xFFFF, 0xFFFF, 0x0000, 0x0000 };
    return k == CWORDS - 1UL ? 0x4E75 : unit[k % 5UL];
}

static void code_style(void)
{
    volatile unsigned short *c = (volatile unsigned short *)CODE;
    unsigned long k, bad = 0, fetches = 0;
    int round, p;
    for (k = 0; k < CWORDS; k++) c[k] = cwant(k);
    for (k = 0; k < CWORDS; k++) {
        unsigned short w = cwant(k), g = c[k];
        if (g != w) { fill_bad++; note(&c[k], g, w, "after fill, before fetches", "code", -1); c[k] = w; }
    }
    for (round = 0; round < rounds * 4; round++) {
        unsigned long b = 0;
        for (p = 0; p < passes * 4; p++) {
            ((void (*)(void))CODE)();
            fetches += CWORDS;
        }
        for (k = 0; k < CWORDS; k++) {
            unsigned short w = cwant(k), g = c[k];
            if (g != w) { b++; note(&c[k], g, w, "code fetch", "FFFF then 0000", round); c[k] = w; }
        }
        t_soak(b == 0);
        bad += b;
    }
    con_puts("   code fetch: ");
    con_putdec(bad);
    con_puts(" words changed in ");
    con_putdec(fetches);
    con_puts(" fetches\r\n");
    t_soak_end("code fetched, never written", 0);
}

static unsigned long text_sum(void)
{
    const unsigned short *p;
    unsigned long s = 0;
    for (p = TEXT_START; p < __text_end; p++) s = (s << 1 | s >> 31) ^ *p;
    return s;
}

int main(void)
{
    unsigned long i, sum0;
    t_begin("reads");
    sum0 = text_sum();

    if (CFG[0] == 'R' && CFG[1] == 'S') {
        sel_style = CFG[2]; sel_pat = CFG[3]; passes = CFG[4]; rounds = CFG[5];
        CFG[0] = 0;                         /* one-shot: a rerun without the tool gets defaults */
        con_puts("   selected: styles $"); con_puthex8((unsigned char)sel_style);
        con_puts(" patterns $");  con_puthex8((unsigned char)sel_pat);
        con_puts(" passes ");     con_putdec((unsigned long)passes);
        con_puts(" rounds ");     con_putdec((unsigned long)rounds);
        con_puts("\r\n");
    }
    for (i = 0; i < 4; i++)
        if (sel_style & (1 << i)) style((int)i);
    if (sel_style & 0x10) code_style();

    con_puts("   changed by the fills (writes), not the reads: ");
    con_putdec(fill_bad);
    con_puts("\r\n");

    con_puts("   bits: ");
    con_putdec(bits_set);
    con_puts(" set, ");
    con_putdec(bits_clr);
    con_puts(" cleared\r\n");
    t_checku(text_sum(), sum0, "this suite's own code unchanged");
    return t_end();
}
