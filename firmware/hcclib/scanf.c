/*
 * scanf and its family. Every argument is a pointer. %d, %i, %u, %o and %x store an int (2
 * bytes), or a long with l; h is accepted and changes nothing. %e, %f and %g store a float,
 * with or without l, since a double is a float. Also %c, %s, %[...], %n and %%, a width, and *
 * to read without storing. Returns the number stored, or EOF if the input ended first.
 */
#include <stdio.h>
#include <ctype.h>

double	strtod();

static FILE *_sf;		/* the stream being read, or 0 for a string */
static char *_ss;
static int _snread;

static
_sget()
{
	register int c;

	if (_sf)
		c = getc(_sf);
	else
		c = *_ss ? *_ss++ & 0377 : EOF;
	if (c != EOF)
		_snread++;
	return c;
}

static
_sunget(c)
int c;
{
	if (c == EOF)
		return;
	_snread--;
	if (_sf)
		ungetc(c, _sf);
	else
		_ss--;
}

static
_doscan(fmt, ap)
register char *fmt;
register char *ap;
{
	char buf[64], set[256];
	register int c, n;
	int width, skip, islong, stored, base, neg, any, inv;
	char *p;
	long v;

	stored = 0;
	_snread = 0;
	while (*fmt) {
		if (isspace(*fmt)) {
			while (isspace(*fmt))
				fmt++;
			while (isspace(c = _sget()))
				;
			_sunget(c);
			continue;
		}
		if (*fmt != '%' || fmt[1] == '%') {
			if (*fmt == '%')
				fmt++;
			if ((c = _sget()) != (*fmt & 0377)) {
				_sunget(c);
				return c == EOF && stored == 0 ? EOF : stored;
			}
			fmt++;
			continue;
		}
		fmt++;
		skip = 0;
		if (*fmt == '*') {
			skip = 1;
			fmt++;
		}
		width = 0;
		while (*fmt >= '0' && *fmt <= '9')
			width = width * 10 + *fmt++ - '0';
		islong = 0;
		if (*fmt == 'l' || *fmt == 'L') {
			islong = 1;
			fmt++;
		} else if (*fmt == 'h')
			fmt++;
		c = *fmt++;
		if (c == 0)
			break;
		if (c == 'n') {
			if (!skip) {
				if (islong)
					**(long **)ap = _snread;
				else
					**(int **)ap = _snread;
				ap += 4;
			}
			continue;
		}
		if (c != 'c' && c != '[') {
			while (isspace(n = _sget()))
				;
			_sunget(n);
		}
		switch (c) {
		case 'c':
			if (width == 0)
				width = 1;
			p = skip ? 0 : *(char **)ap;
			for (n = 0; n < width; n++) {
				if ((c = _sget()) == EOF)
					return stored ? stored : EOF;
				if (p)
					*p++ = c;
			}
			break;
		case 's':
		case '[':
			if (c == '[') {
				inv = 0;
				if (*fmt == '^') {
					inv = 1;
					fmt++;
				}
				for (n = 0; n < 256; n++)
					set[n] = inv;
				if (*fmt == ']')
					set[*fmt++ & 0377] = !inv;
				while (*fmt && *fmt != ']')
					set[*fmt++ & 0377] = !inv;
				if (*fmt)
					fmt++;
			} else
				for (n = 0; n < 256; n++)
					set[n] = !isspace(n);
			p = skip ? 0 : *(char **)ap;
			for (n = 0; width == 0 || n < width; n++) {
				if ((c = _sget()) == EOF || !set[c]) {
					_sunget(c);
					break;
				}
				if (p)
					*p++ = c;
			}
			if (n == 0)
				return c == EOF && stored == 0 ? EOF : stored;
			if (p)
				*p = 0;
			break;
		case 'd':
		case 'i':
		case 'u':
		case 'o':
		case 'x':
		case 'X':
			base = c == 'o' ? 8 : c == 'x' || c == 'X' ? 16 : c == 'i' ? 0 : 10;
			if (width == 0 || width > sizeof(buf) - 1)
				width = sizeof(buf) - 1;
			neg = any = 0;
			v = 0;
			c = _sget();
			if ((c == '-' || c == '+') && width > 1) {
				neg = c == '-';
				c = _sget();
				width--;
			}
			if (base == 0 || base == 16) {
				if (c == '0' && width > 1) {
					any = 1;
					c = _sget();
					width--;
					if ((c == 'x' || c == 'X') && width > 1) {
						base = 16;
						c = _sget();
						width--;
					} else if (base == 0)
						base = 8;
				} else if (base == 0)
					base = 10;
			}
			for (; width > 0; width--) {
				if (c >= '0' && c <= '9')
					n = c - '0';
				else if (c >= 'a' && c <= 'f')
					n = c - 'a' + 10;
				else if (c >= 'A' && c <= 'F')
					n = c - 'A' + 10;
				else
					break;
				if (n >= base)
					break;
				v = v * base + n;
				any = 1;
				c = _sget();
			}
			_sunget(c);
			if (!any)
				return c == EOF && stored == 0 ? EOF : stored;
			if (neg)
				v = -v;
			if (!skip) {
				if (islong)
					**(long **)ap = v;
				else
					**(int **)ap = v;
			}
			break;
		case 'e':
		case 'E':
		case 'f':
		case 'g':
		case 'G':
			if (width == 0 || width > sizeof(buf) - 1)
				width = sizeof(buf) - 1;
			for (n = 0; n < width; n++) {	/* what a number could be; strtod decides */
				c = _sget();
				if (!(c >= '0' && c <= '9' || c == '.' || c == 'e' || c == 'E' ||
				      (c == '-' || c == '+') && (n == 0 || buf[n - 1] == 'e' ||
								 buf[n - 1] == 'E'))) {
					_sunget(c);
					break;
				}
				buf[n] = c;
			}
			buf[n] = 0;
			{
				double f;
				char *end;

				f = strtod(buf, &end);
				if (end == buf)
					return c == EOF && stored == 0 ? EOF : stored;
				while (n > end - buf)		/* give back what strtod left */
					_sunget(buf[--n]);
				if (!skip)
					**(float **)ap = f;
			}
			break;
		default:
			return stored;
		}
		if (!skip) {
			ap += 4;
			stored++;
		}
	}
	return stored;
}

scanf(fmt, args)
char *fmt;
int args;
{
	_sf = stdin;
	return _doscan(fmt, (char *)&args);
}

fscanf(f, fmt, args)
FILE *f;
char *fmt;
int args;
{
	_sf = f;
	return _doscan(fmt, (char *)&args);
}

sscanf(s, fmt, args)
char *s, *fmt;
int args;
{
	_sf = 0;
	_ss = s;
	return _doscan(fmt, (char *)&args);
}
