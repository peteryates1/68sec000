/*
 * Floats as printf writes them, from the bits: hcc's floats are Motorola's FFP format -- a
 * 24-bit mantissa in the top three bytes, then the sign bit, then a 7-bit exponent biased by 64,
 * the value being 0.mantissa * 2^(exponent - 64). That is mantissa * 2^k for an integer k from
 * -88 to 39, a number with at most 64 bits before the binary point and 112 after, so the exact
 * decimal digits come from integer arithmetic on those bits, and the rounding is to nearest,
 * ties to even, on the exact value -- as glibc's printf does.
 */

#define NI	4		/* 16-bit limbs of the integer part, most significant first */
#define NF	7		/* of the fraction, most significant first */
#define MAXDIG	48

static unsigned _iv[NI], _fv[NF];
static char _id[24];		/* digits waiting to be handed out */
static int _ni, _ix;

/* Put mantissa * 2^k into _iv and _fv. */
static
_place(m, k)
long m;
int k;
{
	register int bit, pos;

	for (pos = 0; pos < NI; pos++)
		_iv[pos] = 0;
	for (pos = 0; pos < NF; pos++)
		_fv[pos] = 0;
	for (bit = 0; bit < 24; bit++) {
		if (!(m & (1L << bit)))
			continue;
		pos = bit + k;
		if (pos >= 0)
			_iv[NI - 1 - (pos >> 4)] |= 1 << (pos & 15);
		else {
			pos = -pos - 1;
			_fv[pos >> 4] |= (unsigned)0x8000 >> (pos & 15);
		}
	}
}

/* _iv /= 10; returns the remainder. */
static
_idiv10()
{
	register int i;
	unsigned long r;

	r = 0;
	for (i = 0; i < NI; i++) {
		r = (r << 16) | _iv[i];
		_iv[i] = r / 10;
		r %= 10;
	}
	return (int)r;
}

/* _fv *= 10; returns the digit that moves up out of the fraction. */
static
_fmul10()
{
	register int i;
	unsigned long c, x;

	c = 0;
	for (i = NF - 1; i >= 0; i--) {
		x = _fv[i];
		c += (x << 3) + (x << 1);
		_fv[i] = c;
		c >>= 16;
	}
	return (int)c;
}

static
_inonzero()
{
	register int i;

	for (i = 0; i < NI; i++)
		if (_iv[i])
			return 1;
	return 0;
}

/* The next digit of the value, and whether any after it is not zero. */
static
_next()
{
	return _ix < _ni ? _id[_ix++] : _fmul10();
}

static
_rest()
{
	register int i;

	for (i = _ix; i < _ni; i++)
		if (_id[i])
			return 1;
	for (i = 0; i < NF; i++)
		if (_fv[i])
			return 1;
	return 0;
}

/*
 * The decimal digits of the float with these bits, as ecvt (nd significant digits) or, if isf,
 * as fcvt (nd digits after the point), in buf; *decpt is the number of them before the point,
 * which may be zero or negative. fcvt gives no digits at all for a value that rounds to zero.
 */
char *
_fdigits(bits, nd, isf, decpt, buf)
long bits;
int nd, isf, *decpt;
char *buf;
{
	register int i, d, count;
	long m;

	m = (bits >> 8) & 0xffffffL;
	if (m == 0) {
		*decpt = 1;
		count = isf ? nd + 1 : nd;
		for (i = 0; i < count && i < MAXDIG; i++)
			buf[i] = '0';
		buf[i] = 0;
		return buf;
	}
	_place(m, (int)(bits & 0x7f) - 88);
	for (_ni = 0; _inonzero(); )
		_id[_ni++] = _idiv10();
	for (i = 0; i < _ni / 2; i++) {		/* most significant first */
		d = _id[i];
		_id[i] = _id[_ni - 1 - i];
		_id[_ni - 1 - i] = d;
	}
	_ix = 0;
	if (_ni)
		*decpt = _ni;
	else {
		*decpt = 0;
		while ((d = _fmul10()) == 0)
			--*decpt;
		_id[0] = d;
		_ni = 1;
	}
	count = isf ? *decpt + nd : nd;
	if (count > MAXDIG)
		count = MAXDIG;
	if (count < 0) {
		buf[0] = 0;
		return buf;
	}
	for (i = 0; i < count; i++)
		buf[i] = '0' + _next();
	buf[count] = 0;
	d = _next();
	if (d > 5 || d == 5 && (_rest() || count > 0 && (buf[count - 1] & 1))) {
		for (i = count - 1; i >= 0; i--) {
			if (buf[i] != '9') {
				buf[i]++;
				break;
			}
			buf[i] = '0';
		}
		if (i < 0) {		/* 9.99 became 10.0: one more digit before the point */
			if (isf) {
				buf[count] = '0';
				buf[count + 1] = 0;
			}
			buf[0] = '1';
			++*decpt;
		}
	}
	return buf;
}

/* Digits d, with the point after decpt of them, as %f writes them with prec places. */
static char *
_ffmt(p, d, decpt, prec, alt)
register char *p, *d;
int decpt, prec, alt;
{
	register int i, n;

	n = strlen(d);
	if (decpt <= 0)
		*p++ = '0';
	else
		for (i = 0; i < decpt; i++)
			*p++ = i < n ? d[i] : '0';
	if (prec > 0 || alt)
		*p++ = '.';
	for (i = 0; i < prec; i++)
		*p++ = (decpt + i >= 0 && decpt + i < n) ? d[decpt + i] : '0';
	return p;
}

/* As %e: d is the significant digits, decpt as above. */
static char *
_efmt(p, d, decpt, prec, alt, e)
register char *p, *d;
int decpt, prec, alt, e;
{
	register int i, x;

	*p++ = d[0];
	if (prec > 0 || alt)
		*p++ = '.';
	for (i = 1; i <= prec; i++)
		*p++ = d[i] ? d[i] : '0';
	*p++ = e;
	x = d[0] == '0' ? 0 : decpt - 1;
	if (x < 0) {
		*p++ = '-';
		x = -x;
	} else
		*p++ = '+';
	*p++ = '0' + x / 10;
	*p++ = '0' + x % 10;
	return p;
}

/*
 * Write the float with these bits as conversion c (e E f g G) with the precision prec into buf,
 * without its sign, which goes in *neg. Returns the length.
 */
_fltfmt(buf, bits, c, prec, alt, neg)
char *buf;
long bits;
int c, prec, alt, *neg;
{
	char d[MAXDIG + 2];
	register char *p, *q;
	int decpt, x, P;

	*neg = (bits & 0x80) && (bits & 0xffffff00L);
	if (prec > MAXDIG - 22)
		prec = MAXDIG - 22;
	switch (c) {
	case 'f':
		_fdigits(bits, prec, 1, &decpt, d);
		p = _ffmt(buf, d, decpt, prec, alt);
		break;
	case 'e':
	case 'E':
		_fdigits(bits, prec + 1, 0, &decpt, d);
		p = _efmt(buf, d, decpt, prec, alt, c);
		break;
	default:			/* g and G: f or e, whichever C's rule picks */
		P = prec == 0 ? 1 : prec;
		_fdigits(bits, P, 0, &decpt, d);
		x = d[0] == '0' ? 0 : decpt - 1;
		if (x < -4 || x >= P)
			p = _efmt(buf, d, decpt, P - 1, alt, c == 'g' ? 'e' : 'E');
		else
			p = _ffmt(buf, d, decpt, P - 1 - x, alt);
		if (!alt) {		/* without #, no trailing zeros, nor a point with nothing after */
			for (q = buf; q < p && *q != '.'; q++)
				;
			if (q < p) {
				char *e, *t;

				for (e = q; e < p && *e != 'e' && *e != 'E'; e++)
					;
				for (t = e; t > q + 1 && t[-1] == '0'; t--)
					;
				if (t == q + 1)
					t = q;
				while (e < p)
					*t++ = *e++;
				p = t;
			}
		}
		break;
	}
	*p = 0;
	return p - buf;
}
