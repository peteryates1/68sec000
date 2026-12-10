/* Layer 3: FatFs on top of the driver.
 *
 * The library itself is not under test -- it is byte-identical to the copy running on the Pico
 * supervisor in atari800-spinalhdl, and proven there. What is under test is OUR port of it: the
 * diskio glue, the configuration in ffconf.h, and the 68000 code GCC produces for it. That is
 * where every FatFs problem on this board has actually been.
 *
 * The repeated open/read/close soak at the end is deliberate. The intermittent stack corruption
 * that is still open shows up on exactly that sequence, so this suite is also the regression
 * test for it, and the allowed failure count is zero.
 */
#include "ff.h"
#include "t.h"

void con_puts(const char *s);

#define TESTFILE "test.txt"
#define SOAK_OPENS 40

static FATFS   fs;
static FIL     fil;
static DIR     dir;
static FILINFO fno;
static char    buf[64];

int main(void)
{
    FRESULT fr;
    UINT n;
    int i, found;

    t_begin("fatfs");

    con_puts("   .. f_mount\r\n");
    fr = f_mount(&fs, "", 1);
    t_checku((unsigned long)fr, (unsigned long)FR_OK, "f_mount");
    if (fr != FR_OK) {
        con_puts("   (no filesystem: the rest of this suite cannot run)\r\n");
        return t_end();
    }

    con_puts("   .. f_stat\r\n");
    fr = f_stat(TESTFILE, &fno);
    t_checku((unsigned long)fr, (unsigned long)FR_OK, "f_stat " TESTFILE);
    if (fr == FR_OK)
        t_checku((unsigned long)fno.fsize, 10UL, TESTFILE " is 10 bytes");

    /* Long filenames are enabled, so f_readdir returns the name with its original case. A test
     * that expects the 8.3 name fails against correct output, which is how this looked like a
     * bug the first time. */
    con_puts("   .. f_opendir\r\n");
    fr = f_opendir(&dir, "");
    t_checku((unsigned long)fr, (unsigned long)FR_OK, "f_opendir");
    found = 0;
    if (fr == FR_OK) {
        for (i = 0; i < 64; i++) {
            if (f_readdir(&dir, &fno) != FR_OK || fno.fname[0] == 0)
                break;
            if (fno.fname[0] == 't' && fno.fname[1] == 'e' && fno.fname[2] == 's'
                && fno.fname[3] == 't' && fno.fname[4] == '.')
                found = 1;
        }
        f_closedir(&dir);
    }
    t_check(found, "f_readdir returns the long name, lower case");

    con_puts("   .. f_open\r\n");
    fr = f_open(&fil, TESTFILE, FA_READ);
    t_checku((unsigned long)fr, (unsigned long)FR_OK, "f_open");
    if (fr == FR_OK) {
        n = 0;
        fr = f_read(&fil, buf, sizeof buf, &n);
        t_checku((unsigned long)fr, (unsigned long)FR_OK, "f_read");
        t_checku((unsigned long)n, 10UL, "f_read returns 10 bytes");
        t_check(buf[0] == 'T' && buf[1] == 'e' && buf[2] == 's' && buf[3] == 't',
                "the contents start with Test");
        t_checku((unsigned long)f_size(&fil), 10UL, "f_size");
        t_checku((unsigned long)f_close(&fil), (unsigned long)FR_OK, "f_close");
    }

    con_puts("   .. f_open of a missing file\r\n");
    t_checku((unsigned long)f_open(&fil, "nosuch.txt", FA_READ),
             (unsigned long)FR_NO_FILE, "opening a missing file gives FR_NO_FILE");

    /* The regression test for the open stack-corruption fault: open, read, close, repeated. The
     * failure is intermittent, so the count is what matters and the budget is zero. */
    con_puts("   .. open/read/close soak\r\n");
    for (i = 0; i < SOAK_OPENS; i++) {
        int ok = 0;
        if (f_open(&fil, TESTFILE, FA_READ) == FR_OK) {
            n = 0;
            if (f_read(&fil, buf, sizeof buf, &n) == FR_OK && n == 10
                && buf[0] == 'T' && buf[9] == '\n')
                ok = 1;
            if (f_close(&fil) != FR_OK)
                ok = 0;
        }
        t_soak(ok);
    }
    t_soak_end("40 x open/read/close", 0);

    return t_end();
}
