/*
 * The rest of stdlib: numbers from strings, qsort, rand, and a getenv for programs that ask --
 * there is no environment, so it finds nothing.
 */
#include <stdio.h>
#include <ctype.h>
#include <errno.h>

#define ULMAX	((unsigned long)0xffffffffL)

/* The common part of strtol and strtoul. *over is set if the value did not fit 32 bits. */
static unsigned long
_strtou(s, endp, base, neg, over)
char *s, **endp;
register int base;
int *neg, *over;
{
	register char *p;
	register int d, any;
	unsigned long v, lim;

	p = s;
	while (isspace(*p))
		p++;
	*neg = *over = 0;
	if (*p == '-' || *p == '+')
		*neg = *p++ == '-';
	if ((base == 0 || base == 16) && p[0] == '0' && (p[1] == 'x' || p[1] == 'X') &&
	    isxdigit(p[2])) {
		p += 2;
		base = 16;
	} else if (base == 0)
		base = *p == '0' ? 8 : 10;
	v = 0;
	any = 0;
	lim = ULMAX / base;
	for (;; p++) {
		if (*p >= '0' && *p <= '9')
			d = *p - '0';
		else if (*p >= 'a' && *p <= 'z')
			d = *p - 'a' + 10;
		else if (*p >= 'A' && *p <= 'Z')
			d = *p - 'A' + 10;
		else
			break;
		if (d >= base)
			break;
		any = 1;
		if (v > lim || v * base > ULMAX - d)
			*over = 1;
		v = v * base + d;
	}
	if (endp)
		*endp = any ? p : s;
	return v;
}

long
strtol(s, endp, base)
char *s, **endp;
int base;
{
	unsigned long v;
	int neg, over;

	v = _strtou(s, endp, base, &neg, &over);
	if (over || v > (neg ? (unsigned long)0x80000000L : 0x7fffffffL)) {
		errno = ERANGE;
		return neg ? 0x80000000L : 0x7fffffffL;
	}
	return neg ? -(long)v : (long)v;
}

unsigned long
strtoul(s, endp, base)
char *s, **endp;
int base;
{
	unsigned long v;
	int neg, over;

	v = _strtou(s, endp, base, &neg, &over);
	if (over) {
		errno = ERANGE;
		return ULMAX;
	}
	return neg ? -v : v;
}

long
atol(s)
char *s;
{
	return strtol(s, (char **)0, 10);
}

atoi(s)
char *s;
{
	return (int)strtol(s, (char **)0, 10);
}

abs(i)
int i;
{
	return i < 0 ? -i : i;
}

long
labs(l)
long l;
{
	return l < 0 ? -l : l;
}

/* Shell's sort: no recursion, and in place, swapping a byte at a time. */
qsort(base, n, size, cmp)
char *base;
unsigned n, size;
int (*cmp)();
{
	long gap, i, j, nel, w;
	register char *a, *b;
	register unsigned k;
	register int t;

	nel = n;
	w = size;
	for (gap = nel / 2; gap > 0; gap /= 2)
		for (i = gap; i < nel; i++)
			for (j = i - gap; j >= 0; j -= gap) {
				a = base + j * w;
				b = a + gap * w;
				if ((*cmp)(a, b) <= 0)
					break;
				for (k = size; k > 0; k--) {
					t = *a;
					*a++ = *b;
					*b++ = t;
				}
			}
}

char *
bsearch(key, base, n, size, cmp)
char *key, *base;
unsigned n, size;
int (*cmp)();
{
	long lo, hi, mid;
	register int r;
	register char *p;

	lo = 0;
	hi = (long)n - 1;
	while (lo <= hi) {
		mid = (lo + hi) / 2;
		p = base + mid * size;
		if ((r = (*cmp)(key, p)) == 0)
			return p;
		if (r < 0)
			hi = mid - 1;
		else
			lo = mid + 1;
	}
	return NULL;
}

static unsigned long _seed = 1;

rand()
{
	_seed = _seed * 1103515245L + 12345;
	return (int)(_seed >> 16) & 0x7fff;
}

srand(seed)
unsigned seed;
{
	_seed = seed;
}

char *
getenv(name)
char *name;
{
	return NULL;
}
