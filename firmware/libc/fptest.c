/* Soft-float on the board, step by step, against the IEEE results the host computes (fpcases.inc).
 * Each operation is forced through the library routine named in the case by volatile operands. */
#include "stdio.h"
#include "string.h"

static const struct { const char *what; unsigned long long want; } cases[] = {
#include "fpcases.inc"
};

static unsigned long long d2u(double d) { unsigned long long u; memcpy(&u, &d, 8); return u; }
static unsigned long long f2u(float f) { unsigned long u; memcpy(&u, &f, 4); return u; }

int main(void)
{
    volatile double tenth = 0.1, ten = 10.0, e10 = 1e10, em10 = 1e-10, zero = 0.0, one = 1.0;
    volatile int i1 = 1, i7 = 7;
    volatile float ft = 0.1f, fe = 1e10f;
    unsigned long long got[15];
    int i, fail = 0;

    got[0] = d2u((double)i1);     got[1] = d2u((double)i7);
    got[2] = d2u(tenth * one);    got[3] = d2u(tenth * tenth);
    got[4] = d2u(zero + tenth);   got[5] = d2u(one + tenth);
    got[6] = d2u(one * e10);      got[7] = d2u(one * em10);
    got[8] = d2u(one / ten);      got[9] = d2u(one - tenth);
    got[10] = f2u((float)tenth);  got[11] = f2u((float)e10);  got[12] = f2u((float)em10);
    got[13] = d2u((double)ft);    got[14] = d2u((double)fe);

    printf("\n-- suite softfp\n");
    for (i = 0; i < 15; i++) {
        int ok = got[i] == cases[i].want;
        fail += !ok;
        printf("   %s %-22s %08lx%08lx  want %08lx%08lx\n", ok ? "ok  " : "FAIL", cases[i].what,
               (unsigned long)(got[i] >> 32), (unsigned long)got[i],
               (unsigned long)(cases[i].want >> 32), (unsigned long)cases[i].want);
    }
    printf("RESULT softfp pass=%d fail=%d\n", 15 - fail, fail);
    return fail != 0;
}
