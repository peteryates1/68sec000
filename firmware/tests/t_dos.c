/* The DOS system-call layer, from the program's side of TRAP #1.
 *
 * This suite is a DOS program, not a bare image: tools/runtests.py starts the DOS, loads this at
 * $120000 with the shell's `l` and runs it with `go test.txt`. So every check goes through the
 * same trap entry, register frame and dispatcher a real program does, and the layer under test
 * is the contract in dosabi.h -- arguments in, result in %d0, every other register preserved,
 * the documented error codes -- with FatFs and the card taken as given (t_fatfs covers those).
 *
 * The card holds one file, test.txt, ten bytes, "Test file\n". Everything here reads it.
 */
#include "dosabi.h"
#include "t.h"

long dos_call(long fn, long d1, void *a0, long d2);
long dos_call_regs(long fn, long d1, void *a0, long d2, unsigned long after[14]);
void con_puts(const char *s);

#define TESTFILE  "test.txt"
#define FILESIZE  10
#define SOAK      100

static const char want[FILESIZE] = { 'T','e','s','t',' ','f','i','l','e','\n' };

/* The destination, with guard bytes on both sides: a read must write exactly the bytes it
 * reports and nothing either side of them. */
#define GUARD 0xA5
static unsigned char area[1100];

static void fill(void)
{
    unsigned i;
    for (i = 0; i < sizeof area; i++)
        area[i] = GUARD;
}

/* area[from..to) still all GUARD */
static int untouched(unsigned from, unsigned to)
{
    for (; from < to; from++)
        if (area[from] != GUARD)
            return 0;
    return 1;
}

/* p[0..n) equals the file's bytes from offset off */
static int same(const unsigned char *p, unsigned off, unsigned n)
{
    unsigned i;
    for (i = 0; i < n; i++)
        if (p[i] != (unsigned char)want[off + i])
            return 0;
    return 1;
}

static int streq(const char *a, const char *b)
{
    while (*a && *a == *b) { a++; b++; }
    return *a == *b;
}

static long dopen(const char *path) { return dos_call(DOS_OPEN, 0, (void *)path, 0); }
static long dread(long h, void *p, long n) { return dos_call(DOS_READ, h, p, n); }
static long dclose(long h) { return dos_call(DOS_CLOSE, h, 0, 0); }
static long dsize(long h) { return dos_call(DOS_SIZE, h, 0, 0); }

/* The patterns dosregs.S loads, in after[] order: d1, d2, d3..d7, a0, a1..a6. d1, d2 and a0 are
 * the call's own arguments, so they must come back as passed. Returns a mask of the registers
 * that changed -- bit 0 is d1, bit 7 is a0, bit 13 is a6 -- so a failure names them. */
static unsigned long changed(const unsigned long after[14], long d1, void *a0, long d2,
                             int a0_is_result)
{
    static const unsigned long pat[14] = {
        0, 0, 0xD3D3D3D3, 0xD4D4D4D4, 0xD5D5D5D5, 0xD6D6D6D6, 0xD7D7D7D7,
        0, 0xA1A1A1A1, 0xA2A2A2A2, 0xA3A3A3A3, 0xA4A4A4A4, 0xA5A5A5A5, 0xA6A6A6A6 };
    unsigned long mask = 0;
    int i;
    for (i = 0; i < 14; i++) {
        unsigned long expect = pat[i];
        if (i == 0) expect = (unsigned long)d1;
        if (i == 1) expect = (unsigned long)d2;
        if (i == 7) {
            if (a0_is_result) continue;
            expect = (unsigned long)a0;
        }
        if (after[i] != expect)
            mask |= 1UL << i;
    }
    return mask;
}

int main(void)
{
    const char *args = (const char *)dos_call(DOS_ARGS, 0, 0, 0);
    unsigned long after[14];
    long h, h2, n, hs[DOS_NFILES];
    int i, ok;

    t_begin("dos");

    con_puts("   .. arguments and the call mechanism\r\n");
    t_check(streq(args, TESTFILE), "DOS_ARGS returns what followed `go`");
    t_checku((unsigned long)dos_call(DOS_NCALLS, 0, 0, 0), (unsigned long)DOS_EBADCALL,
             "the first unused function number is rejected");
    t_checku((unsigned long)dos_call(0x7FFF, 0, 0, 0), (unsigned long)DOS_EBADCALL,
             "function $7FFF is rejected");
    t_checku((unsigned long)dos_call(-1, 0, 0, 0), (unsigned long)DOS_EBADCALL,
             "function -1 is rejected");

    con_puts("   .. registers\r\n");
    h = dopen(TESTFILE);
    t_check(h >= 0 && h < DOS_NFILES, "DOS_OPEN returns a handle");
    /* The function number is a word: the upper half of %d0 is not part of it. */
    t_checku((unsigned long)dos_call(0x5A5A0000L | DOS_SIZE, h, 0, 0), FILESIZE,
             "only the low word of %d0 selects the function");
    n = dos_call_regs(DOS_SIZE, h, (void *)0x12345679UL, 0x2468ACE1L, after);
    t_checku((unsigned long)n, FILESIZE, "DOS_SIZE through the register check");
    t_checku(changed(after, h, (void *)0x12345679UL, 0x2468ACE1L, 0), 0,
             "DOS_SIZE preserves every register but d0 (mask of those changed)");
    fill();
    n = dos_call_regs(DOS_READ, h, area + 16, FILESIZE, after);
    t_checku((unsigned long)n, FILESIZE, "DOS_READ through the register check");
    t_checku(changed(after, h, area + 16, FILESIZE, 0), 0,
             "DOS_READ preserves every register but d0 (mask of those changed)");
    t_check(same(area + 16, 0, FILESIZE), "... and delivers the file's bytes");
    n = dos_call_regs(DOS_NCALLS, 0x11111111L, (void *)0x22222222UL, 0x33333333L, after);
    t_checku(changed(after, 0x11111111L, (void *)0x22222222UL, 0x33333333L, 0), 0,
             "a rejected call preserves every register but d0 (mask of those changed)");
    n = dos_call_regs(DOS_ARGS, 0, 0, 0, after);
    t_checku(after[7], (unsigned long)args, "DOS_ARGS also returns the string in a0");
    t_checku(changed(after, 0, 0, 0, 1), 0,
             "DOS_ARGS preserves every register but d0 and a0 (mask of those changed)");
    t_checku((unsigned long)dclose(h), 0, "DOS_CLOSE returns 0");

    con_puts("   .. open, size, read\r\n");
    t_checku((unsigned long)dopen("nosuch.txt"), (unsigned long)DOS_EIO,
             "opening a missing file gives DOS_EIO");
    h = dopen(TESTFILE);
    t_check(h >= 0 && h < DOS_NFILES, "DOS_OPEN of " TESTFILE);
    t_checku((unsigned long)dsize(h), FILESIZE, "DOS_SIZE of " TESTFILE);
    fill();
    t_checku((unsigned long)dread(h, area + 16, 256), FILESIZE,
             "a read larger than the file returns the file's size");
    t_check(same(area + 16, 0, FILESIZE), "... with the file's bytes");
    t_check(untouched(0, 16) && untouched(16 + FILESIZE, sizeof area),
            "... and writes nothing either side of them");
    t_checku((unsigned long)dread(h, area + 16, 256), 0, "a read at end of file returns 0");
    t_checku((unsigned long)dclose(h), 0, "DOS_CLOSE");

    /* The staging buffer is 512 bytes, so a count above that takes the chunking path. With a
     * ten-byte file it ends on the first chunk; a multi-chunk read needs a bigger file on the
     * card than there is. */
    h = dopen(TESTFILE);
    fill();
    t_checku((unsigned long)dread(h, area + 16, 1000), FILESIZE,
             "a count larger than the staging buffer");
    t_check(same(area + 16, 0, FILESIZE) && untouched(0, 16)
            && untouched(16 + FILESIZE, sizeof area), "... reads the file and nothing else");
    dclose(h);

    con_puts("   .. a byte at a time, odd addresses, zero and negative counts\r\n");
    h = dopen(TESTFILE);
    fill();
    ok = 1;
    for (i = 0; i < FILESIZE; i++)
        if (dread(h, area + 17 + i, 1) != 1)       /* odd first, then every alignment */
            ok = 0;
    t_check(ok, "ten one-byte reads each return 1");
    t_check(same(area + 17, 0, FILESIZE) && untouched(0, 17)
            && untouched(17 + FILESIZE, sizeof area), "... and assemble the file");
    t_checku((unsigned long)dread(h, area + 17, 1), 0, "an eleventh returns 0");
    dclose(h);

    h = dopen(TESTFILE);
    fill();
    t_checku((unsigned long)dread(h, area + 17, 3), 3, "a three-byte read to an odd address");
    t_check(same(area + 17, 0, 3) && untouched(0, 17) && untouched(20, sizeof area),
            "... writes exactly three bytes");
    t_checku((unsigned long)dread(h, area + 17, 0), 0, "a zero-byte read returns 0");
    t_checku((unsigned long)dread(h, area + 17, -1), (unsigned long)DOS_EBADCALL,
             "a negative count gives DOS_EBADCALL");
    t_check(untouched(20, sizeof area), "... and neither wrote anything");
    t_checku((unsigned long)dread(h, area + 40, 100), FILESIZE - 3,
             "the next read carries on from byte 3");
    t_check(same(area + 40, 3, FILESIZE - 3), "... with the rest of the file");
    dclose(h);

    con_puts("   .. handles\r\n");
    t_checku((unsigned long)dread(-1, area, 1), (unsigned long)DOS_EBADHANDLE,
             "DOS_READ of handle -1");
    t_checku((unsigned long)dread(DOS_NFILES, area, 1), (unsigned long)DOS_EBADHANDLE,
             "DOS_READ of the first handle past the table");
    t_checku((unsigned long)dsize(0x10000L), (unsigned long)DOS_EBADHANDLE,
             "DOS_SIZE of handle $10000");
    t_checku((unsigned long)dclose(-1), (unsigned long)DOS_EBADHANDLE, "DOS_CLOSE of handle -1");
    t_checku((unsigned long)dread(h, area, 1), (unsigned long)DOS_EBADHANDLE,
             "DOS_READ of a closed handle");
    t_checku((unsigned long)dclose(h), (unsigned long)DOS_EBADHANDLE,
             "closing a handle twice");
    ok = 1;
    for (i = 0; i < DOS_NFILES; i++) {
        int j;
        hs[i] = dopen(TESTFILE);
        if (hs[i] < 0 || hs[i] >= DOS_NFILES)
            ok = 0;
        for (j = 0; j < i; j++)
            if (hs[j] == hs[i])
                ok = 0;
    }
    t_check(ok, "DOS_NFILES opens give distinct handles");
    t_checku((unsigned long)dopen(TESTFILE), (unsigned long)DOS_EIO,
             "one more open fails with DOS_EIO");
    dclose(hs[1]);
    hs[1] = dopen(TESTFILE);
    t_check(hs[1] >= 0, "closing one frees a slot for the next open");
    for (i = 0; i < DOS_NFILES; i++)
        dclose(hs[i]);

    con_puts("   .. two handles on one file\r\n");
    h  = dopen(TESTFILE);
    h2 = dopen(TESTFILE);
    fill();
    t_checku((unsigned long)dread(h, area, 4), 4, "four bytes from the first handle");
    t_checku((unsigned long)dread(h2, area + 100, 2), 2, "two from the second");
    t_check(same(area + 100, 0, 2), "the second starts at the beginning");
    t_checku((unsigned long)dread(h, area + 200, 100), FILESIZE - 4,
             "the first carries on from byte 4");
    t_check(same(area + 200, 4, FILESIZE - 4), "... with its own position");
    dclose(h);
    dclose(h2);

    /* The regression soak. With the SRAM's original strobes this suite fails every run; the
     * count is what shows whether that ever comes back. */
    con_puts("   .. open/read/close soak\r\n");
    for (i = 0; i < SOAK; i++) {
        ok = 0;
        h = dopen(TESTFILE);
        if (h >= 0) {
            area[0] = area[9] = 0;
            ok = dread(h, area, 256) == FILESIZE && same(area, 0, FILESIZE);
            if (dclose(h) != 0)
                ok = 0;
        }
        t_soak(ok);
    }
    t_soak_end("100 x open/DOS_READ/close", 0);

    return t_end();
}
