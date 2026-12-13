/*
 * atof and strtod: decimal to FFP (see fcvt.c), rounded to nearest, ties to even, on the
 * exact value. Up to 40 significant digits go into a big integer N, the rest only into the
 * exponent and a note that something was dropped, and the value is N * 10^e. For e >= 0 that is
 * N times ten e times; for e < 0 it is (N * 2^s) / 5^-e * 2^(e - s), with s large enough to leave
 * 27 bits or more, and the division done as repeated division by 5^6, which is exact: the floor
 * of a floor is the floor of the whole. FFP's range is about 5.4e-20 to 9.2e18; outside it the
 * result is the largest float, or 0, and errno is ERANGE.
 */
#include <errno.h>

#define NL	16		/* 16-bit limbs, least significant first: 256 bits */
#define MAXSIG	40

static unsigned _n[NL];
static int _drop;		/* a nonzero digit or bit fell off the end */

static
_nmul(m, a)			/* _n = _n * m + a */
unsigned m, a;
{
	register int i;
	unsigned long c;

	c = a;
	for (i = 0; i < NL; i++) {
		c += (unsigned long)_n[i] * m;
		_n[i] = c;
		c >>= 16;
	}
	if (c)
		_drop = 2;	/* overflow: too large for any float */
}

static
_ndiv(d)			/* _n /= d, noting a remainder */
unsigned d;
{
	register int i;
	unsigned long r;

	r = 0;
	for (i = NL - 1; i >= 0; i--) {
		r = (r << 16) | _n[i];
		_n[i] = r / d;
		r %= d;
	}
	if (r)
		_drop |= 1;
}

static
_nshl(s)			/* _n <<= s */
int s;
{
	register int i, w, b;

	w = s >> 4;
	b = s & 15;
	for (i = NL - 1; i >= 0; i--) {
		unsigned long x;

		x = i - w >= 0 ? (unsigned long)_n[i - w] << b : 0;
		if (b && i - w - 1 >= 0)
			x |= _n[i - w - 1] >> (16 - b);
		_n[i] = x;
	}
}

static
_ntop()				/* the highest set bit, or -1 */
{
	register int i, b;

	for (i = NL - 1; i >= 0; i--)
		if (_n[i])
			for (b = 15; b >= 0; b--)
				if (_n[i] & (1 << b))
					return i * 16 + b;
	return -1;
}

static
_nbit(k)
int k;
{
	return k >= 0 && (_n[k >> 4] & (1 << (k & 15))) != 0;
}

static
_nbelow(k)			/* any bit set below bit k */
int k;
{
	register int i;

	for (i = 0; i < k; i++)
		if (_nbit(i))
			return 1;
	return 0;
}

double
strtod(s, endp)
char *s, **endp;
{
	register char *p;
	register int c, nsig, any;
	int neg, e10, x, xneg, k, t, b, sh;
	long m, bits;

	p = s;
	while (*p == ' ' || *p == '\t' || *p == '\n' || *p == '\r' || *p == '\f' || *p == '\v')
		p++;
	neg = 0;
	if (*p == '-' || *p == '+')
		neg = *p++ == '-';
	for (k = 0; k < NL; k++)
		_n[k] = 0;
	_drop = 0;
	nsig = any = e10 = 0;
	for (; (c = *p) >= '0' && c <= '9'; p++) {
		any = 1;
		if (nsig < MAXSIG) {
			if (nsig || c != '0') {
				_nmul(10, c - '0');
				nsig++;
			}
		} else {
			e10++;
			if (c != '0')
				_drop |= 1;
		}
	}
	if (*p == '.')
		for (p++; (c = *p) >= '0' && c <= '9'; p++) {
			any = 1;
			if (nsig < MAXSIG) {
				if (nsig || c != '0') {
					_nmul(10, c - '0');
					nsig++;
				}
				e10--;
			} else if (c != '0')
				_drop |= 1;
		}
	if (!any) {
		if (endp)
			*endp = s;
		return 0.0;
	}
	if ((*p == 'e' || *p == 'E') &&
	    ((c = p[1]) >= '0' && c <= '9' ||
	     (c == '+' || c == '-') && p[2] >= '0' && p[2] <= '9')) {
		p++;
		xneg = 0;
		if (*p == '+' || *p == '-')
			xneg = *p++ == '-';
		for (x = 0; (c = *p) >= '0' && c <= '9'; p++)
			if (x < 10000)
				x = x * 10 + c - '0';
		e10 += xneg ? -x : x;
	}
	if (endp)
		*endp = p;

	bits = 0;
	if (nsig == 0)
		goto done;			/* zero */
	b = 0;					/* the value is _n * 2^b */
	if (e10 > 0) {
		if (e10 > 40)
			goto big;
		while (e10-- > 0)
			_nmul(10, 0);
		if (_drop & 2)
			goto big;
	} else if (e10 < 0) {
		k = -e10;
		if (k > MAXSIG + 25)
			goto small;
		sh = (k * 7 + 2) / 3 + 28 - _ntop();
		if (sh > 0) {
			_nshl(sh);
			b = -sh;
		}
		b -= k;
		for (; k >= 6; k -= 6)
			_ndiv(15625);
		t = 1;
		while (k-- > 0)
			t *= 5;
		if (t > 1)
			_ndiv(t);
	}
	t = _ntop();
	if (t >= 24) {				/* 24 bits, rounded on the rest */
		m = 0;
		for (k = 0; k < 24; k++)
			if (_nbit(t - k))
				m |= 1L << (23 - k);
		if (_nbit(t - 24) && (_drop || _nbelow(t - 24) || (m & 1)))
			if (++m == 0x1000000L) {
				m = 0x800000L;
				t++;
			}
	} else {
		m = 0;
		for (k = 0; k <= t; k++)
			if (_nbit(k))
				m |= 1L << (k + 23 - t);
	}
	x = t + 1 + b + 64;			/* 0.m * 2^(t + 1 + b) */
	if (x > 127)
		goto big;
	if (x < 0)
		goto small;
	bits = (m << 8) | x;
	goto done;
big:
	errno = ERANGE;
	bits = 0xffffff7fL;
	goto done;
small:
	errno = ERANGE;
	bits = 0;
done:
	if (neg && bits)
		bits |= 0x80;
	return *(double *)&bits;
}

double
atof(s)
char *s;
{
	return strtod(s, (char **)0);
}
