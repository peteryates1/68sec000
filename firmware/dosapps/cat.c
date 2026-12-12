/* A DOS program: print a file, using nothing but system calls.
 *
 * The point of this program is what it does NOT contain. No UART register, no FatFs, no SPI, no
 * knowledge of where anything lives -- it asks the DOS. That is the whole argument for having a
 * system call interface, and it only became possible once RAM moved to zero and the DOS could
 * own TRAP #1.
 */
#include "dosabi.h"

long dos_call(long fn, long d1, void *a0, long d2);   /* dosabi.S */

static void put(char c)        { dos_call(DOS_PUTC, (long)(unsigned char)c, 0, 0); }
static void puts_(const char *s)
{
    while (*s) {
        if (*s == '\n')
            put('\r');
        put(*s++);
    }
}
static void puthex(unsigned long v, int digits)
{
    int i;
    for (i = (digits - 1) * 4; i >= 0; i -= 4) {
        unsigned d = (unsigned)((v >> i) & 15);
        put((char)(d < 10 ? '0' + d : 'A' + d - 10));
    }
}

static char buf[256];

int main(void)
{
    const char *args = (const char *)dos_call(DOS_ARGS, 0, 0, 0);
    long h, n, i;

    puts_("cat: args=[");
    puts_(args);
    puts_("]\n");

    if (!*args) {
        puts_("usage: cat.bin <file>   (or, after l: go <file>)\n");
        return 1;
    }

    h = dos_call(DOS_OPEN, 0, (void *)args, 0);
    if (h < 0) {
        puts_("cannot open it\n");
        return 1;
    }
    puts_("handle ");
    puthex((unsigned long)h, 1);
    puts_(", size $");
    puthex((unsigned long)dos_call(DOS_SIZE, h, 0, 0), 8);
    puts_("\n--\n");

    for (;;) {
        n = dos_call(DOS_READ, h, buf, (long)sizeof buf);
        if (n <= 0)
            break;
        for (i = 0; i < n; i++) {
            if (buf[i] == '\n')
                put('\r');
            put(buf[i]);
        }
    }
    dos_call(DOS_CLOSE, h, 0, 0);
    puts_("\n--\ndone\n");
    return 0;
}
