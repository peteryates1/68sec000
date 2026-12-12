/* Layer 3b: FatFs writing, through our port -- diskio's disk_write, the SD driver's write path --
 * and the 68000 code GCC makes of FatFs's write paths, which is where the misaligned-store hazard
 * lives (see -fno-store-merging in build.sbt).
 *
 * Everything happens inside one directory, TESTDIR, which the suite removes before it starts, in
 * case a previous run died half-way, and again at the end. The rest of the card is only read:
 * test.txt is checked before and after, and the free-cluster count has to come back to where it
 * started, so a leaked cluster chain is a failure here rather than a slow leak.
 */
#include "board.h"
#include "ff.h"
#include "t.h"

void con_puts(const char *s);

#define TESTDIR   "fatw.tmp"
#define BIGFILE   TESTDIR "/big.bin"
#define MOVED     TESTDIR "/moved.bin"
#define LONGLEAF  "A long file name, Mixed Case.txt"
#define LONGNAME  TESTDIR "/" LONGLEAF
#define BIG       40000UL     /* more than two 16KB clusters, and not a multiple of 512 */
#define HOLE      20000UL     /* where the overwrite goes */
#define HOLELEN   100
#define CUT       5000UL      /* where the truncate goes */
#define SOAK      20

static FATFS fs;
static FIL f, g;
static FILINFO fno;
static DIR dir;
static unsigned char buf[1100];
static char path[300];

static unsigned char pat(unsigned long i, unsigned seed)
{
    return (unsigned char)(i * 7 + (i >> 8) * 3 + seed * 29);
}

/* What big.bin should hold at offset i, given what has been done to it so far. */
static int holed;
static unsigned char expect(unsigned long i)
{
    if (holed && i >= HOLE && i < HOLE + HOLELEN)
        return 0x55;
    return pat(i, 1);
}

static int same_str(const char *a, const char *b)
{
    while (*a && *a == *b) { a++; b++; }
    return *a == *b;
}

static int testtxt_ok(void)
{
    static const char want[10] = { 'T','e','s','t',' ','f','i','l','e','\n' };
    UINT n = 0;
    int ok, k;
    if (f_open(&g, "test.txt", FA_READ) != FR_OK)
        return 0;
    ok = f_read(&g, buf, sizeof buf, &n) == FR_OK && n == 10;
    for (k = 0; ok && k < 10; k++)
        if (buf[k] != (unsigned char)want[k])
            ok = 0;
    return (f_close(&g) == FR_OK) && ok;
}

/* Read a whole file in `chunk`-byte reads and compare every byte with expect(). A different
 * chunking from the writes, so a write bug cannot be mirrored by a matching read bug. */
static int verify(const char *p, unsigned long size, unsigned chunk)
{
    unsigned long off = 0;
    UINT n, k;
    int ok = 1;
    if (f_open(&g, p, FA_READ) != FR_OK)
        return 0;
    for (;;) {
        if (f_read(&g, buf, chunk, &n) != FR_OK) { ok = 0; break; }
        if (n == 0) break;
        for (k = 0; k < n; k++)
            if (buf[k] != expect(off + k)) { ok = 0; break; }
        off += n;
        if (!ok) break;
    }
    if (off != size) ok = 0;
    if (f_close(&g) != FR_OK) ok = 0;
    return ok;
}

static void join(const char *leaf)
{
    char *d = path;
    const char *s = TESTDIR "/";
    while (*s) *d++ = *s++;
    while (*leaf && d < path + sizeof path - 1) *d++ = *leaf++;
    *d = 0;
}

/* Remove TESTDIR and whatever is in it: one entry at a time, re-reading the directory each
 * time, so nothing is deleted from under an open directory read. */
static void scrub(void)
{
    int i;
    for (i = 0; i < 64; i++) {
        int found = 0;
        if (f_opendir(&dir, TESTDIR) != FR_OK)
            break;
        if (f_readdir(&dir, &fno) == FR_OK && fno.fname[0]) {
            join(fno.fname);
            found = 1;
        }
        f_closedir(&dir);
        if (!found || f_unlink(path) != FR_OK)
            break;
    }
    f_unlink(TESTDIR);
}

int main(void)
{
    static const UINT sizes[] = { 1, 2, 509, 512, 513, 1024, 1000, 3, 777 };
    FATFS *pfs;
    DWORD free0 = 0, free1 = 0;
    UINT bw, n;
    unsigned long off;
    int i, ok;

    t_begin("fatw");

    t_checku((unsigned long)f_mount(&fs, "", 1), FR_OK, "f_mount");
    t_check(testtxt_ok(), "test.txt reads correctly before");
    scrub();
    t_checku((unsigned long)f_stat(TESTDIR, &fno), FR_NO_FILE, "no test directory is left over");
    t_checku((unsigned long)f_getfree("", &free0, &pfs), FR_OK, "f_getfree");

    con_puts("   .. mkdir\r\n");
    t_checku((unsigned long)f_mkdir(TESTDIR), FR_OK, "f_mkdir");
    t_checku((unsigned long)f_mkdir(TESTDIR), FR_EXIST, "a second f_mkdir gives FR_EXIST");
    t_check(f_stat(TESTDIR, &fno) == FR_OK && (fno.fattrib & AM_DIR), "it is a directory");

    con_puts("   .. 40000 bytes in mixed chunk sizes\r\n");
    t_checku((unsigned long)f_open(&f, BIGFILE, FA_WRITE | FA_CREATE_NEW), FR_OK, "create big.bin");
    ok = 1;
    for (off = 0, i = 0; off < BIG; i++) {
        UINT k, len = sizes[i % (int)(sizeof sizes / sizeof sizes[0])];
        if (len > BIG - off)
            len = (UINT)(BIG - off);
        for (k = 0; k < len; k++)
            buf[k] = pat(off + k, 1);
        if (f_write(&f, buf, len, &bw) != FR_OK || bw != len)
            ok = 0;
        off += len;
    }
    t_check(ok, "every f_write wrote all it was given");
    t_checku((unsigned long)f_size(&f), BIG, "f_size while open");
    t_checku((unsigned long)f_close(&f), FR_OK, "f_close");
    t_checku((unsigned long)f_open(&f, BIGFILE, FA_WRITE | FA_CREATE_NEW), FR_EXIST,
             "FA_CREATE_NEW on an existing file gives FR_EXIST");
    t_check(f_stat(BIGFILE, &fno) == FR_OK && fno.fsize == BIG, "f_stat sees 40000 bytes");
    t_check(verify(BIGFILE, BIG, 700), "read back in 700-byte reads, every byte right");
    t_check(verify(BIGFILE, BIG, 1024), "and in 1024-byte reads");

    con_puts("   .. seek and overwrite\r\n");
    t_checku((unsigned long)f_open(&f, BIGFILE, FA_READ | FA_WRITE), FR_OK, "open for update");
    t_checku((unsigned long)f_lseek(&f, HOLE), FR_OK, "f_lseek to 20000");
    for (i = 0; i < HOLELEN; i++)
        buf[i] = 0x55;
    t_check(f_write(&f, buf, HOLELEN, &bw) == FR_OK && bw == HOLELEN, "overwrite 100 bytes");
    t_checku((unsigned long)f_size(&f), BIG, "an overwrite does not change the size");
    t_checku((unsigned long)f_close(&f), FR_OK, "f_close");
    holed = 1;
    t_check(verify(BIGFILE, BIG, 700), "the 100 bytes changed and nothing else did");

    con_puts("   .. append\r\n");
    t_checku((unsigned long)f_open(&f, BIGFILE, FA_WRITE | FA_OPEN_APPEND), FR_OK,
             "open for append");
    t_checku((unsigned long)f_tell(&f), BIG, "the position starts at the end");
    for (i = 0; i < 10; i++)
        buf[i] = pat(BIG + (unsigned long)i, 1);
    t_check(f_write(&f, buf, 10, &bw) == FR_OK && bw == 10, "append 10 bytes");
    t_checku((unsigned long)f_close(&f), FR_OK, "f_close");
    t_check(verify(BIGFILE, BIG + 10, 1000), "the file is 40010 bytes, all right");

    con_puts("   .. truncate\r\n");
    t_checku((unsigned long)f_open(&f, BIGFILE, FA_WRITE), FR_OK, "open for write");
    t_check(f_lseek(&f, CUT) == FR_OK && f_truncate(&f) == FR_OK, "f_truncate at 5000");
    t_checku((unsigned long)f_close(&f), FR_OK, "f_close");
    t_check(verify(BIGFILE, CUT, 512), "the file is 5000 bytes, all right");

    con_puts("   .. a long file name\r\n");
    t_checku((unsigned long)f_open(&f, LONGNAME, FA_WRITE | FA_CREATE_NEW), FR_OK,
             "create a file with a long, mixed-case name");
    t_check(f_write(&f, "hello", 5, &bw) == FR_OK && bw == 5, "write to it");
    t_checku((unsigned long)f_close(&f), FR_OK, "f_close");
    ok = 0;
    if (f_opendir(&dir, TESTDIR) == FR_OK) {
        while (f_readdir(&dir, &fno) == FR_OK && fno.fname[0])
            if (same_str(fno.fname, LONGLEAF) && fno.fsize == 5)
                ok = 1;
        f_closedir(&dir);
    }
    t_check(ok, "f_readdir returns the name exactly, case and all");

    con_puts("   .. rename, locks, and a remount\r\n");
    t_checku((unsigned long)f_rename(BIGFILE, MOVED), FR_OK, "f_rename");
    t_checku((unsigned long)f_stat(BIGFILE, &fno), FR_NO_FILE, "the old name is gone");
    t_check(f_stat(MOVED, &fno) == FR_OK && fno.fsize == CUT, "the new name has the file");
    t_checku((unsigned long)f_open(&f, MOVED, FA_WRITE), FR_OK, "open it for writing");
    t_checku((unsigned long)f_open(&g, MOVED, FA_READ), FR_LOCKED,
             "a file open for writing cannot be opened again");
    t_checku((unsigned long)f_unlink(MOVED), FR_LOCKED, "... or deleted");
    t_checku((unsigned long)f_close(&f), FR_OK, "f_close");
    t_checku((unsigned long)f_unlink(TESTDIR), FR_DENIED,
             "a directory that is not empty cannot be removed");
    f_mount(0, "", 0);
    t_checku((unsigned long)f_mount(&fs, "", 1), FR_OK, "unmount and mount again");
    t_check(verify(MOVED, CUT, 333), "the file survived the remount, every byte");
    t_checku((unsigned long)f_unlink(MOVED), FR_OK, "delete it");
    t_checku((unsigned long)f_unlink(LONGNAME), FR_OK, "delete the long-named file");
    t_checku((unsigned long)f_unlink(TESTDIR), FR_OK, "remove the now empty directory");

    con_puts("   .. create/write/read/delete soak\r\n");
    f_mkdir(TESTDIR);
    for (i = 0; i < SOAK; i++) {
        UINT k;
        ok = 0;
        for (k = 0; k < 1000; k++)
            buf[k] = pat(k, (unsigned)i + 7);
        if (f_open(&f, TESTDIR "/s.bin", FA_WRITE | FA_CREATE_NEW) == FR_OK) {
            ok = f_write(&f, buf, 1000, &bw) == FR_OK && bw == 1000;
            ok = (f_close(&f) == FR_OK) && ok;
            for (k = 0; k < 1000; k++)
                buf[k] = 0;
            if (ok && f_open(&g, TESTDIR "/s.bin", FA_READ) == FR_OK) {
                ok = f_read(&g, buf, sizeof buf, &n) == FR_OK && n == 1000;
                for (k = 0; ok && k < 1000; k++)
                    if (buf[k] != pat(k, (unsigned)i + 7))
                        ok = 0;
                ok = (f_close(&g) == FR_OK) && ok;
            } else {
                ok = 0;
            }
            if (f_unlink(TESTDIR "/s.bin") != FR_OK)
                ok = 0;
        }
        t_soak(ok);
    }
    t_soak_end("20 x create, write 1000, read back, delete", 0);
    f_unlink(TESTDIR);

    con_puts("   .. afterwards\r\n");
    t_checku((unsigned long)f_stat(TESTDIR, &fno), FR_NO_FILE, "the test directory is gone");
    t_check(f_getfree("", &free1, &pfs) == FR_OK, "f_getfree");
    t_checku((unsigned long)free1, (unsigned long)free0, "every cluster came back (free count)");
    t_check(testtxt_ok(), "test.txt reads correctly after");
    f_mount(0, "", 0);

    return t_end();
}
