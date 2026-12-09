/* Freestanding C for the 68sec000 board: no libc, no startup files, no libgcc. */
#define IOBASE 0xF00000UL
#define UDATA  (*(volatile unsigned char *)(IOBASE + 1))
#define USTAT  (*(volatile unsigned char *)(IOBASE + 3))
#define TXBUSY 0x02

static void put1(char c) { while (USTAT & TXBUSY) ; UDATA = (unsigned char)c; }
static void puts_(const char *s) { while (*s) put1(*s++); }

static void puthex16(unsigned short v)
{
    static const char hex[] = "0123456789ABCDEF";
    int i;
    for (i = 12; i >= 0; i -= 4) put1(hex[(v >> i) & 0xF]);
}

int cmain(void)
{
    unsigned short sum = 0, i;
    puts_("hello from C, gcc -m68000, freestanding\r\n");
    for (i = 1; i <= 100; i++) sum = (unsigned short)(sum + i);
    puts_("sum 1..100 = ");
    puthex16(sum);
    puts_("\r\n");
    return 0;
}
