/* The handful of <string.h> functions FatFs needs, and nothing else.
 *
 * -nostdlib means there is no libc, which is the right default for a board with no operating
 * system under it -- but GCC also emits calls to memcpy and memset of its own accord for
 * structure assignment and large initialisers, so these would be needed even if FatFs did not
 * ask for them.
 *
 * Byte-at-a-time on purpose. A word-at-a-time memcpy is faster, but the 68000 faults on a word
 * access to an odd address, so it would need alignment checks on both pointers -- and the sector
 * buffers FatFs copies around are not guaranteed to share alignment. Correctness first; this is
 * not where the time goes on a 3.125MHz SPI bus.
 */
#include <stddef.h>

void *memcpy(void *dst, const void *src, size_t n)
{
    unsigned char *d = dst;
    const unsigned char *s = src;
    while (n--)
        *d++ = *s++;
    return dst;
}

void *memmove(void *dst, const void *src, size_t n)
{
    unsigned char *d = dst;
    const unsigned char *s = src;
    if (d < s) {
        while (n--)
            *d++ = *s++;
    } else if (d > s) {
        d += n;
        s += n;
        while (n--)
            *--d = *--s;
    }
    return dst;
}

void *memset(void *dst, int c, size_t n)
{
    unsigned char *d = dst;
    while (n--)
        *d++ = (unsigned char)c;
    return dst;
}

int memcmp(const void *a, const void *b, size_t n)
{
    const unsigned char *p = a, *q = b;
    while (n--) {
        if (*p != *q)
            return (int)*p - (int)*q;
        p++;
        q++;
    }
    return 0;
}

size_t strlen(const char *s)
{
    const char *p = s;
    while (*p)
        p++;
    return (size_t)(p - s);
}

char *strchr(const char *s, int c)
{
    for (;; s++) {
        if (*s == (char)c)
            return (char *)s;
        if (!*s)
            return 0;
    }
}
