/* Mount the card with FatFs and read it, checking our own code after every call.
 *
 * The code check is the diagnostic that matters. Nothing here writes to .text, so if the
 * checksum changes, some earlier call wrote through a bad pointer -- and reporting it per call
 * localises which one, which the eventual fault PC does not: every FatFs entry point begins by
 * revalidating the volume through mount_volume, so a corrupted instruction there can be hit by
 * any later call rather than by the one that caused it. */
#include "board.h"
#include "sd_spi.h"
#include "lib/fatfs/ff.h"

extern char _start[];
extern char __bss_start[];

static FATFS fs;
static FIL   fil;
static DIR   dir;
static FILINFO fno;
static char  buf[128];
static unsigned long code_good;

static unsigned long code_sum(void)
{
    const unsigned char *p = (const unsigned char *)_start;
    const unsigned char *e = (const unsigned char *)__bss_start;
    unsigned long s = 0;
    while (p < e) { s = (s << 1) | (s >> 31); s += *p++; }
    return s;
}

static void probe(const char *tag)
{
    unsigned long now = code_sum();
    if (now != code_good) {
        con_puts("*** CODE CHANGED after ");
        con_puts(tag);
        con_puts(": ");
        con_puthex32(code_good);
        con_puts(" -> ");
        con_puthex32(now);
        con_puts("\n");
        code_good = now;
    }
}

static void fail(const char *what, FRESULT fr)
{
    con_puts(what); con_puts(" failed, FRESULT="); con_putdec((unsigned long)fr); con_puts("\n");
}

int main(void)
{
    FRESULT fr;
    UINT n;
    int ents = 0;

    con_puts("\nFatFs on the 68SEC000\n");
    code_good = code_sum();

    if (!sd_present()) { con_puts("no card in the slot\n"); return 1; }

    fr = f_mount(&fs, "", 1);
    probe("f_mount");
    if (fr != FR_OK) { fail("f_mount", fr); return 1; }
    con_puts("mounted: FAT type "); con_putdec((unsigned long)fs.fs_type);
    con_puts(", cluster "); con_putdec((unsigned long)fs.csize * 512);
    con_puts(" bytes, card "); con_putdec(sd_capacity_blocks() / 2048); con_puts(" MB\n");

    fr = f_opendir(&dir, "/");
    probe("f_opendir");
    if (fr != FR_OK) { fail("f_opendir", fr); return 1; }
    con_puts("root directory:\n");
    for (;;) {
        fr = f_readdir(&dir, &fno);
        probe("f_readdir");
        if (fr != FR_OK) { fail("f_readdir", fr); break; }
        if (!fno.fname[0]) break;
        ents++;
        con_puts("  ");
        con_puts((fno.fattrib & AM_DIR) ? "<DIR> " : "      ");
        con_puts(fno.fname);
        if (!(fno.fattrib & AM_DIR)) {
            con_puts("  "); con_putdec((unsigned long)fno.fsize); con_puts(" bytes");
        }
        con_puts("\n");
    }
    f_closedir(&dir);
    probe("f_closedir");

    con_puts("reading /test.txt:\n");
    fr = f_open(&fil, "/test.txt", FA_READ);
    probe("f_open");
    if (fr != FR_OK) { fail("f_open", fr); return 1; }
    for (;;) {
        fr = f_read(&fil, buf, sizeof buf - 1, &n);
        probe("f_read");
        if (fr != FR_OK) { fail("f_read", fr); break; }
        if (!n) break;
        buf[n] = 0;
        con_puts(buf);
    }
    f_close(&fil);
    probe("f_close");
    con_puts("\n");
    f_mount(0, "", 0);
    return 0;
}
