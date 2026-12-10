#include "t.h"

void con_puts(const char *s);
void con_putc(char c);
void con_puthex32(unsigned long v);
void con_putdec(unsigned long v);

static const char *t_suite = "?";
static unsigned long t_pass, t_fail;
static unsigned long s_ok, s_bad;

void t_begin(const char *suite)
{
    t_suite = suite;
    t_pass = t_fail = 0;
    con_puts("\r\n-- suite ");
    con_puts(suite);
    con_puts("\r\n");
}

void t_check(int ok, const char *name)
{
    if (ok) {
        t_pass++;
    } else {
        t_fail++;
        con_puts("   FAIL ");
        con_puts(name);
        con_puts("\r\n");
    }
}

void t_checku(unsigned long got, unsigned long want, const char *name)
{
    if (got == want) {
        t_pass++;
        return;
    }
    t_fail++;
    con_puts("   FAIL ");
    con_puts(name);
    con_puts(" got $");
    con_puthex32(got);
    con_puts(" want $");
    con_puthex32(want);
    con_puts("\r\n");
}

void t_soak(int ok)
{
    if (ok) s_ok++; else s_bad++;
}

void t_soak_end(const char *name, unsigned long allowed)
{
    unsigned long total = s_ok + s_bad;
    if (s_bad > allowed) {
        t_fail++;
        con_puts("   FAIL ");
    } else {
        t_pass++;
        con_puts("   ok   ");
    }
    con_puts(name);
    con_puts(": ");
    con_putdec(s_bad);
    con_puts(" bad of ");
    con_putdec(total);
    con_puts("\r\n");
    s_ok = s_bad = 0;
}

int t_end(void)
{
    con_puts("RESULT ");
    con_puts(t_suite);
    con_puts(" pass=");
    con_putdec(t_pass);
    con_puts(" fail=");
    con_putdec(t_fail);
    con_puts("\r\n");
    return (int)t_fail;
}
