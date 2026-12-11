/* A fast reproducer for the fault still open after the /WE fix.
 *
 * In t_fatfs the first f_stat after f_mount failed about one run in fifteen, while the 600
 * later f_opens -- which go through the same follow_path and dir_next -- never did. What is
 * unique to the first lookup after a mount is that the directory sector is not yet cached, so
 * it is the lookup that drives an SD transfer. This loop recreates exactly that, every
 * iteration: mount, stat, unmount. A failure is a crash, so the count printed last is the
 * number of iterations survived, and repeated runs give a mean time to failure -- a rate that
 * can be compared across CPU clock speeds, which a 1-in-15 per-run failure cannot.
 */
#include "ff.h"
#include "t.h"

void con_puts(const char *s);
void con_putdec(unsigned long v);

#define ITERS 600UL

static FATFS   fs;
static FILINFO fno;

int main(void)
{
    unsigned long i, bad = 0;
    t_begin("mstat");
    for (i = 1; i <= ITERS; i++) {
        if (f_mount(&fs, "", 1) != FR_OK) { bad++; continue; }
        if (f_stat("test.txt", &fno) != FR_OK || fno.fsize != 10) bad++;
        f_mount(0, "", 0);
        if (i % 25 == 0) {
            con_puts("   survived ");
            con_putdec(i);
            con_puts("\r\n");
        }
    }
    t_checku(bad, 0, "600 x mount / stat / unmount, every stat right");
    return t_end();
}
