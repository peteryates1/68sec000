/* t.c's console for a suite that runs as a DOS program: every character goes out through
 * TRAP #1 rather than to the UART directly. So the suite reports through the same system call
 * path it is testing, and a DOS that cannot carry DOS_PUTS fails loudly -- no RESULT line --
 * rather than quietly. */
#include "dosabi.h"

long dos_call(long fn, long d1, void *a0, long d2);

void con_putc(char c)        { dos_call(DOS_PUTC, (long)(unsigned char)c, 0, 0); }
void con_puts(const char *s) { dos_call(DOS_PUTS, 0, (void *)s, 0); }

void con_puthex32(unsigned long v)
{
    int i;
    for (i = 28; i >= 0; i -= 4) {
        unsigned d = (unsigned)((v >> i) & 15);
        con_putc((char)(d < 10 ? '0' + d : 'A' + d - 10));
    }
}

void con_putdec(unsigned long v)
{
    char buf[11];
    int i = 0;
    if (!v) { con_putc('0'); return; }
    while (v) { buf[i++] = (char)('0' + (v % 10)); v /= 10; }
    while (i--) con_putc(buf[i]);
}
