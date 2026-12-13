/*
 * printf and its family. With no prototypes the arguments are as hcc pushed them: a char,
 * short or int as 2 bytes, a long, pointer or float (a double is a float) as 4. So %d takes an
 * int and %ld a long, and printing a long with %d is wrong here as it is on any 16-bit-int C.
 *
 * Conversions: d i u o x X c s p e E f g G %, with the flags - + space # 0, a width and a
 * precision (either may be *), and l or h before an integer conversion.
 */
#include <stdio.h>

#define LEFT	1
#define PLUS	2
#define SPACE	4
#define ALT	8
#define ZERO	16

printf(fmt, args)
char *fmt;
int args;
{
	return _doprnt(stdout, fmt, (char *)&args);
}

fprintf(f, fmt, args)
FILE *f;
char *fmt;
int args;
{
	return _doprnt(f, fmt, (char *)&args);
}

sprintf(s, fmt, args)
char *s, *fmt;
int args;
{
	FILE str;
	register int n;

	str._flag = _IOWRT | _IOSTRG;
	str._ptr = str._base = s;
	str._cnt = 32767;
	n = _doprnt(&str, fmt, (char *)&args);
	*str._ptr = 0;
	return n;
}

vprintf(fmt, ap)
char *fmt, *ap;
{
	return _doprnt(stdout, fmt, ap);
}

vfprintf(f, fmt, ap)
FILE *f;
char *fmt, *ap;
{
	return _doprnt(f, fmt, ap);
}

vsprintf(s, fmt, ap)
char *s, *fmt, *ap;
{
	FILE str;
	register int n;

	str._flag = _IOWRT | _IOSTRG;
	str._ptr = str._base = s;
	str._cnt = 32767;
	n = _doprnt(&str, fmt, ap);
	*str._ptr = 0;
	return n;
}

static
_pad(f, c, n)
register FILE *f;
register int c, n;
{
	while (n-- > 0)
		putc(c, f);
}

/* The digits of v in base b, backwards from the end of buf; returns where they start. */
static char *
_digits(v, b, upper, end)
unsigned long v;
int b, upper;
register char *end;
{
	register char *hex;

	hex = upper ? "0123456789ABCDEF" : "0123456789abcdef";
	*end = 0;
	if (b == 10) {
		while (v) {
			*--end = '0' + (int)(v % 10);
			v /= 10;
		}
	} else {
		while (v) {
			*--end = hex[(int)v & (b - 1)];
			v >>= (b == 8) ? 3 : 4;
		}
	}
	return end;
}

_doprnt(f, fmt, ap)
register FILE *f;
register char *fmt;
register char *ap;
{
	char buf[64];
	char *s, *pfx;
	register int c;
	int flags, width, prec, islong, len, zeros, count, neg;
	long v;
	unsigned long u;

	count = 0;
	while ((c = *fmt++) != 0) {
		if (c != '%') {
			putc(c, f);
			count++;
			continue;
		}
		flags = 0;
		for (;;) {
			c = *fmt++;
			if (c == '-')
				flags |= LEFT;
			else if (c == '+')
				flags |= PLUS;
			else if (c == ' ')
				flags |= SPACE;
			else if (c == '#')
				flags |= ALT;
			else if (c == '0')
				flags |= ZERO;
			else
				break;
		}
		width = 0;
		if (c == '*') {
			width = *(int *)ap;
			ap += 2;
			if (width < 0) {
				flags |= LEFT;
				width = -width;
			}
			c = *fmt++;
		} else
			while (c >= '0' && c <= '9') {
				width = width * 10 + c - '0';
				c = *fmt++;
			}
		prec = -1;
		if (c == '.') {
			prec = 0;
			c = *fmt++;
			if (c == '*') {
				prec = *(int *)ap;
				ap += 2;
				c = *fmt++;
			} else
				while (c >= '0' && c <= '9') {
					prec = prec * 10 + c - '0';
					c = *fmt++;
				}
		}
		islong = 0;
		if (c == 'l' || c == 'L') {
			islong = 1;
			c = *fmt++;
		} else if (c == 'h')
			c = *fmt++;

		pfx = "";
		zeros = 0;
		switch (c) {
		case 'd':
		case 'i':
			if (islong) {
				v = *(long *)ap;
				ap += 4;
			} else {
				v = *(int *)ap;
				ap += 2;
			}
			if (v < 0) {
				pfx = "-";
				u = -v;
			} else {
				u = v;
				if (flags & PLUS)
					pfx = "+";
				else if (flags & SPACE)
					pfx = " ";
			}
			s = _digits(u, 10, 0, &buf[sizeof(buf) - 1]);
			goto integer;
		case 'u':
		case 'o':
		case 'x':
		case 'X':
		case 'p':
			if (islong || c == 'p') {
				u = *(unsigned long *)ap;
				ap += 4;
			} else {
				u = *(unsigned *)ap;
				ap += 2;
			}
			if (c == 'p') {
				flags |= ALT;
				c = 'x';
			}
			s = _digits(u, c == 'u' ? 10 : c == 'o' ? 8 : 16, c == 'X',
				&buf[sizeof(buf) - 1]);
			if ((flags & ALT) && u != 0 && c != 'u')
				pfx = c == 'o' ? "0" : c == 'x' ? "0x" : "0X";
		integer:
			if (*s == 0 && prec < 0)
				s = "0";		/* the value 0; with a precision of 0, nothing */
			len = strlen(s);
			if (prec >= 0)
				zeros = prec > len ? prec - len : 0;
			else if (flags & ZERO && !(flags & LEFT))
				zeros = width - len - strlen(pfx);
			if (zeros < 0)
				zeros = 0;
			if (*pfx == '0' && zeros > 0)
				pfx = "";		/* %#o's 0 is one of the zeros already */
			break;
		case 'c':
			buf[0] = *(int *)ap;
			ap += 2;
			s = buf;
			len = 1;
			break;
		case 's':
			s = *(char **)ap;
			ap += 4;
			if (s == NULL)
				s = "(null)";
			for (len = 0; s[len] && (prec < 0 || len < prec); len++)
				;
			break;
		case 'e':
		case 'E':
		case 'f':
		case 'g':
		case 'G':
			len = _fltfmt(buf, *(long *)ap, c, prec < 0 ? 6 : prec, flags & ALT, &neg);
			ap += 4;
			s = buf;
			if (neg)
				pfx = "-";
			else if (flags & PLUS)
				pfx = "+";
			else if (flags & SPACE)
				pfx = " ";
			if (flags & ZERO && !(flags & LEFT))
				zeros = width - len - strlen(pfx);
			if (zeros < 0)
				zeros = 0;
			break;
		case 0:
			fmt--;
			continue;
		default:		/* %% and anything unknown: the character itself */
			buf[0] = c;
			s = buf;
			len = 1;
			break;
		}
		width -= strlen(pfx) + zeros + len;
		if (!(flags & LEFT))
			_pad(f, ' ', width);
		count += strlen(pfx) + zeros + len;
		while (*pfx)
			putc(*pfx++, f);
		_pad(f, '0', zeros);
		for (c = 0; c < len; c++)
			putc(s[c], f);
		if (flags & LEFT)
			_pad(f, ' ', width);
		if (width > 0)
			count += width;
	}
	return count;
}
