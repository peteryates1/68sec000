/* Separate "heavy SRAM traffic corrupts memory" from "SD activity corrupts memory".
 *
 * Three phases, each watching its own code for damage as well as its data:
 *   1. pure memory: write and verify a buffer, no card activity at all
 *   2. SD reads: read the same sector repeatedly and compare against a reference copy
 *   3. SD reads interleaved with memory writes, which is what FatFs actually does
 *
 * The self-check is the important part. A corrupted data byte could be a driver bug; a corrupted
 * instruction byte, in code nothing writes to, can only be the bus or the memory. */
#include "board.h"
#include "sd_spi.h"

extern char _start[];
extern char __bss_start[];

#define STRESS_WORDS 4096
static unsigned short area[STRESS_WORDS];
static unsigned char ref[512];
static unsigned char buf[512];

static unsigned long code_sum(void)
{
    const unsigned char *p = (const unsigned char *)_start;
    const unsigned char *e = (const unsigned char *)__bss_start;
    unsigned long s = 0;
    while (p < e) {
        s = (s << 1) | (s >> 31);
        s += *p++;
    }
    return s;
}

static void report(const char *tag, unsigned long iters, unsigned long dataerr,
                   unsigned long codeerr)
{
    con_puts(tag);
    con_puts(": ");
    con_putdec(iters);
    con_puts(" passes, data errors ");
    con_putdec(dataerr);
    con_puts(", code errors ");
    con_putdec(codeerr);
    con_puts("\n");
}

int main(void)
{
    unsigned long good, i, n, dataerr, codeerr;
    int j;

    con_puts("\nbus stress\n");
    good = code_sum();
    con_puts("code checksum ");
    con_puthex32(good);
    con_puts(" over ");
    con_putdec((unsigned long)(__bss_start - _start));
    con_puts(" bytes\n");

    /* ---- phase 1: memory only ---- */
    dataerr = codeerr = 0;
    for (n = 0; n < 60; n++) {
        for (i = 0; i < STRESS_WORDS; i++)
            area[i] = (unsigned short)(i ^ (unsigned short)n ^ 0xA5A5);
        for (i = 0; i < STRESS_WORDS; i++)
            if (area[i] != (unsigned short)(i ^ (unsigned short)n ^ 0xA5A5))
                dataerr++;
        if (code_sum() != good)
            codeerr++;
    }
    report("memory only  ", n, dataerr, codeerr);

    if (!sd_present()) { con_puts("no card in the slot\n"); return 1; }
    if (sd_init() != 0) { con_puts("sd_init failed\n"); return 1; }

    /* ---- phase 2: SD reads only ---- */
    if (sd_read_block(0, ref) != 0) { con_puts("reference read failed\n"); return 1; }
    dataerr = codeerr = 0;
    for (n = 0; n < 200; n++) {
        if (sd_read_block(0, buf) != 0) { dataerr++; continue; }
        for (j = 0; j < 512; j++)
            if (buf[j] != ref[j]) { dataerr++; break; }
        if (code_sum() != good)
            codeerr++;
    }
    report("sd reads     ", n, dataerr, codeerr);

    /* ---- phase 3: both at once, which is the FatFs workload ---- */
    dataerr = codeerr = 0;
    for (n = 0; n < 200; n++) {
        for (i = 0; i < STRESS_WORDS; i++)
            area[i] = (unsigned short)(i ^ (unsigned short)n);
        if (sd_read_block(0, buf) != 0) { dataerr++; continue; }
        for (j = 0; j < 512; j++)
            if (buf[j] != ref[j]) { dataerr++; break; }
        for (i = 0; i < STRESS_WORDS; i++)
            if (area[i] != (unsigned short)(i ^ (unsigned short)n)) { dataerr++; break; }
        if (code_sum() != good)
            codeerr++;
    }
    report("sd + memory  ", n, dataerr, codeerr);

    con_puts("done\n");
    return 0;
}
