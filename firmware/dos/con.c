/* Console on UART1, polled. The boot ROM has equivalents, but reaching into ROM would tie this
 * image to a ROM build; 60 bytes of duplication is the cheaper dependency. */
#include "board.h"

void con_putc(char c)
{
    while (UART_STAT & UART_TXBUSY)
        ;
    UART_DATA = (unsigned char)c;
}

void con_puts(const char *s)
{
    while (*s) {
        if (*s == '\n')
            con_putc('\r');
        con_putc(*s++);
    }
}

static void nib(unsigned char n)
{
    con_putc((char)(n < 10 ? '0' + n : 'A' + n - 10));
}

void con_puthex8(unsigned char v)
{
    nib((unsigned char)(v >> 4));
    nib((unsigned char)(v & 15));
}

void con_puthex32(unsigned long v)
{
    int i;
    for (i = 28; i >= 0; i -= 4)
        nib((unsigned char)((v >> i) & 15));
}

void con_putdec(unsigned long v)
{
    char buf[11];
    int i = 0;
    if (!v) { con_putc('0'); return; }
    /* The 68000 has no 32-bit divide; this becomes a __udivsi3 call, which libgcc
     * implements in 68000-safe assembly. See docs/board-notes.md. */
    while (v) { buf[i++] = (char)('0' + (v % 10)); v /= 10; }
    while (i--) con_putc(buf[i]);
}

int con_getc(void)
{
    while (!(UART_STAT & UART_RXRDY))
        ;
    return UART_DATA;
}

/* Line input with echo and backspace, for a person at a terminal. Returns the length. */
int con_gets(char *buf, int max)
{
    int n = 0;
    for (;;) {
        int c = con_getc();
        if (c == '\r' || c == '\n') { con_puts("\n"); break; }
        if (c == 8 || c == 127) {
            if (n) { n--; con_puts("\b \b"); }
            continue;
        }
        if (c < 32 || n >= max - 1)
            continue;
        buf[n++] = (char)c;
        con_putc((char)c);
    }
    buf[n] = 0;
    return n;
}
