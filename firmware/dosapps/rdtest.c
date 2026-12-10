/* Reads one file twice -- once through DOS_READ_RAW, which hands FatFs this program's own
 * buffer, and once through DOS_READ, which stages through DOS memory -- and prints the counts.
 *
 * The question is narrow: does f_read under-report when its destination is in the program's
 * address space? Both paths are in one DOS binary, so layout is held constant and the
 * destination pointer is the only thing that differs. cat.c is deliberately left untouched so
 * the original reproduction still exists.
 */
#include "dosabi.h"

long dos_call(long fn, long d1, void *a0, long d2);

static void put(char c)        { dos_call(DOS_PUTC, (long)(unsigned char)c, 0, 0); }
static void puts_(const char *s) { while (*s) { if (*s == '\n') put('\r'); put(*s++); } }
static void puthex(unsigned long v, int digits)
{
    int i;
    for (i = (digits - 1) * 4; i >= 0; i -= 4) {
        unsigned d = (unsigned)((v >> i) & 15);
        put((char)(d < 10 ? '0' + d : 'A' + d - 10));
    }
}

static char buf[256];

static long pass(const char *args, int fn, const char *label)
{
    long h, n, total = 0, iter = 0;

    h = dos_call(DOS_OPEN, 0, (void *)args, 0);
    if (h < 0) { puts_("cannot open\n"); return -1; }
    puts_(label);
    puts_(" buf=$"); puthex((unsigned long)(unsigned long)buf, 8);
    puts_(" size=$"); puthex((unsigned long)dos_call(DOS_SIZE, h, 0, 0), 8);
    puts_("\n");
    for (;;) {
        n = dos_call(fn, h, buf, (long)sizeof buf);
        if (n <= 0) break;
        total += n;
        if (++iter > 40) { puts_("  (too many iterations)\n"); break; }
    }
    dos_call(DOS_CLOSE, h, 0, 0);
    puts_("  total=$"); puthex((unsigned long)total, 8);
    puts_(" iters=$");  puthex((unsigned long)iter, 4);
    puts_("\n");
    return total;
}

int main(void)
{
    const char *args = (const char *)dos_call(DOS_ARGS, 0, 0, 0);
    long raw, staged;

    if (!*args) { puts_("usage: run rdtest.bin <file>\n"); return 1; }

    raw    = pass(args, DOS_READ_RAW, "RAW    (FatFs writes into the program)");
    staged = pass(args, DOS_READ,     "STAGED (FatFs writes into the DOS)");

    puts_("\nraw=$");    puthex((unsigned long)raw, 8);
    puts_(" staged=$");  puthex((unsigned long)staged, 8);
    puts_(raw == staged ? "  SAME\n" : "  *** DIFFERENT ***\n");
    return 0;
}
