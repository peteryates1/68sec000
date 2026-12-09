/* 32-bit divide and modulo helpers for the 68000, replacing libgcc's.
 *
 * WHY THIS FILE EXISTS. The 68000 has no 32-bit divide, so GCC emits calls to __udivsi3,
 * __umodsi3, __divsi3 and __modsi3. libgcc provides all four in hand-written assembly, and the
 * arithmetic in them is genuinely 68000-safe -- muluw and divuw with shift-and-subtract for the
 * wide cases. The problem is not the arithmetic, it is the calls:
 *
 *     101e44:  61ff           bsr.l  __udivsi3
 *
 * 61FF is BSR with a 32-bit displacement, which is a 68020 instruction. __udivsi3 and __mulsi3
 * are leaf functions and come out clean, which is why a spot check of those two passed; but
 * __umodsi3 and __modsi3 CALL them, and Debian's single libgcc multilib is built for the 68020
 * baseline, so those calls get the long form. On a 68000 the encoding decodes as BSR with an
 * 8-bit displacement of -1 and branches to an odd address, taking an address error a long way
 * from anything that looks like the cause.
 *
 * Linking this file ahead of -lgcc makes these definitions win, and nothing from libgcc's
 * division family is pulled in. __mulsi3 is deliberately left to libgcc: it is a verified-clean
 * leaf, and reimplementing a correct 16x16 -> 32 multiply would add risk rather than remove it.
 *
 * Shift-and-subtract, 32 iterations, no fast path. libgcc uses divu.w when the divisor fits in
 * 16 bits, which is most real cases; that would need inline assembly, and at 6.25MHz a division
 * here costs tens of microseconds against hundreds for the SPI transfer it usually accompanies.
 * Correctness first, and the comment is here so the optimisation is a known option rather than a
 * rediscovery.
 */

static void udivmod(unsigned long num, unsigned long den,
                    unsigned long *quot, unsigned long *rem)
{
    unsigned long q = 0, r = 0;
    int i;

    if (den == 0) {
        /* Undefined behaviour in C, and there is no trap handler worth invoking here. Return
         * the all-ones quotient the hardware divide-by-zero convention suggests rather than
         * looping forever, which would look like a hung board. */
        *quot = 0xFFFFFFFFUL;
        *rem = 0;
        return;
    }

    for (i = 31; i >= 0; i--) {
        r = (r << 1) | ((num >> i) & 1UL);
        q <<= 1;
        if (r >= den) {
            r -= den;
            q |= 1UL;
        }
    }
    *quot = q;
    *rem = r;
}

unsigned long __udivsi3(unsigned long num, unsigned long den)
{
    unsigned long q, r;
    udivmod(num, den, &q, &r);
    return q;
}

unsigned long __umodsi3(unsigned long num, unsigned long den)
{
    unsigned long q, r;
    udivmod(num, den, &q, &r);
    return r;
}

/* Note on LONG_MIN: negating it overflows, as it does in libgcc's own versions. Division of
 * LONG_MIN by -1 is undefined in C anyway, and nothing on this board divides signed values of
 * that magnitude. */
long __divsi3(long num, long den)
{
    int neg = 0;
    unsigned long q, r;

    if (num < 0) { num = -num; neg ^= 1; }
    if (den < 0) { den = -den; neg ^= 1; }
    udivmod((unsigned long)num, (unsigned long)den, &q, &r);
    return neg ? -(long)q : (long)q;
}

long __modsi3(long num, long den)
{
    int neg = (num < 0);          /* C99: the remainder takes the dividend's sign */
    unsigned long q, r;

    if (num < 0) num = -num;
    if (den < 0) den = -den;
    udivmod((unsigned long)num, (unsigned long)den, &q, &r);
    return neg ? -(long)r : (long)r;
}
