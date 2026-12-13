/*
 * ffptest: hcc's floating point, as compiled code does it -- fpadd, fpsub, fpmul, fpdiv,
 * fpneg, fpcmp and the conversions in fpmath.s -- against results computed exactly by
 * mkcases.py, in fpcases.h: every one the exact value rounded to nearest, ties to even. Ends
 * with a RESULT line for the gate.
 */
#include <stdio.h>
#include "fpcases.h"

#define N(a)	(sizeof(a) / sizeof(a[0]))
#define BITS(f)	(*(long *)&(f))

int npass, nfail;

check(ok, what)
int ok;
char *what;
{
	if (ok)
		npass++;
	else {
		nfail++;
		printf("FAIL %s\n", what);
	}
}

static
show(what, a, b, got, want)
char *what;
long a, b, got, want;
{
	printf("  $%08lx %s $%08lx: $%08lx, not $%08lx\n", a, what, b, got, want);
}

main()
{
	float x, y, r;
	register int i, bad;
	long c, l;
	int n;
	char what[80];

	bad = 0;
	for (i = 0; i < N(fpt); i += 7) {
		BITS(x) = fpt[i];
		BITS(y) = fpt[i + 1];
		r = x + y;
		if (BITS(r) != fpt[i + 2] && bad++ < 6)
			show("+", fpt[i], fpt[i + 1], BITS(r), fpt[i + 2]);
		r = x - y;
		if (BITS(r) != fpt[i + 3] && bad++ < 6)
			show("-", fpt[i], fpt[i + 1], BITS(r), fpt[i + 3]);
	}
	sprintf(what, "fpadd and fpsub: %d pairs", N(fpt) / 7);
	check(bad == 0, what);

	bad = 0;
	for (i = 0; i < N(fpt); i += 7) {
		BITS(x) = fpt[i];
		BITS(y) = fpt[i + 1];
		r = x * y;
		if (BITS(r) != fpt[i + 4] && bad++ < 6)
			show("*", fpt[i], fpt[i + 1], BITS(r), fpt[i + 4]);
	}
	check(bad == 0, "fpmul");

	bad = 0;
	for (i = 0; i < N(fpt); i += 7) {
		BITS(x) = fpt[i];
		BITS(y) = fpt[i + 1];
		r = x / y;
		if (BITS(r) != fpt[i + 5] && bad++ < 6)
			show("/", fpt[i], fpt[i + 1], BITS(r), fpt[i + 5]);
	}
	check(bad == 0, "fpdiv, by zero too");

	bad = 0;
	for (i = 0; i < N(fpt); i += 7) {
		BITS(x) = fpt[i];
		BITS(y) = fpt[i + 1];
		c = fpt[i + 6];
		if ((x < y) != (c < 0) || (x > y) != (c > 0) || (x == y) != (c == 0) ||
		    (x <= y) != (c <= 0) || (x >= y) != (c >= 0) || (x != y) != (c != 0))
			if (bad++ < 6)
				show("cmp", fpt[i], fpt[i + 1], 0L, c);
	}
	check(bad == 0, "fpcmp: < > == <= >= !=");

	bad = 0;
	for (i = 0; i < N(fpt); i += 7) {
		BITS(x) = fpt[i];
		r = -x;
		if (BITS(r) != ((fpt[i] & 0xffffff00L) ? fpt[i] ^ 0x80 : 0L))
			bad++;
	}
	check(bad == 0, "fpneg");

	bad = 0;
	for (i = 0; i < N(ltof); i += 2) {
		r = ltof[i];
		if (BITS(r) != ltof[i + 1] && bad++ < 6)
			show("from long", ltof[i], 0L, BITS(r), ltof[i + 1]);
	}
	check(bad == 0, "long to float, rounded");

	bad = 0;
	for (i = 0; i < N(ftol); i += 2) {
		BITS(x) = ftol[i];
		l = x;
		if (l != ftol[i + 1] && bad++ < 6)
			show("to long", ftol[i], 0L, l, ftol[i + 1]);
	}
	check(bad == 0, "float to long, truncated");

	n = -300;
	x = n;
	n = 2.75 * 4;
	check(BITS(x) == 0x960000c9L && n == 11, "int to float and float to int");
	n = (2.0 <= 3.0) + 2 * (3.0 >= 2.0) + 4 * (3.0 <= 2.0) + 8 * (2.0 >= 3.0);
	check(n == 3, "comparisons of constants, folded by hcc");

	x = 1.0;
	for (i = 0; i < 6; i++)
		x = (x + 2.0 / x) * 0.5;
	check(BITS(x) == chains[0], "Newton's square root of 2");
	r = 0.0;
	for (i = 1; i <= 100; i++)
		r += 1.0 / i;
	check(BITS(r) == chains[1], "the sum of 1/i to 100");
	x = 1.0;
	for (i = 1; i < 16; i++)
		x *= i;
	check(BITS(x) == chains[2], "15!");
	sprintf(what, "%.6f %.4e %g", 3.14159265, -0.000123456, 1e18);
	check(strcmp(what, "3.141593 -1.2346e-04 1e+18") == 0, "printf of constants");

	printf("RESULT ffp pass=%d fail=%d\n", npass, nfail);
	return nfail != 0;
}
