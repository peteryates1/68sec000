/*
 * libtest: the C library for hcc's programs (firmware/hcclib), checked on the board by a
 * program hcc compiled. The tables are in cases.h, made by mkcases.py; the rest is here. Run as
 * `libtest one "two words" DIR`, where DIR is a directory it may make files in. Ends with a
 * RESULT line for the gate.
 */
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <ctype.h>
#include <setjmp.h>
#include <errno.h>
#include "cases.h"

#define N(a)	(sizeof(a) / sizeof(a[0]))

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

t_lmath()
{
	register int i, bad;
	long a, b, c;
	unsigned long ua, ub, uc;

	bad = 0;
	for (i = 0; i < N(smath); i += 5) {
		a = smath[i];
		b = smath[i + 1];
		if (a * b != smath[i + 2] || a / b != smath[i + 3] || a % b != smath[i + 4]) {
			if (bad++ < 4)
				printf("  %ld op %ld: %ld %ld %ld, not %ld %ld %ld\n", a, b, a * b,
				       a / b, a % b, smath[i + 2], smath[i + 3], smath[i + 4]);
		}
		c = a;
		c *= b;
		if (c != smath[i + 2])
			bad++;
		c = a;
		c /= b;
		if (c != smath[i + 3])
			bad++;
		c = a;
		c %= b;
		if (c != smath[i + 4])
			bad++;
	}
	check(bad == 0, "signed long *, / and %, and *=, /= and %=");
	bad = 0;
	for (i = 0; i < N(umath); i += 5) {
		ua = umath[i];
		ub = umath[i + 1];
		if (ua * ub != umath[i + 2] || ua / ub != umath[i + 3] || ua % ub != umath[i + 4]) {
			if (bad++ < 4)
				printf("  %lu op %lu: %lu %lu %lu, not %lu %lu %lu\n", ua, ub,
				       ua * ub, ua / ub, ua % ub, umath[i + 2], umath[i + 3],
				       umath[i + 4]);
		}
		uc = ua;
		uc /= ub;
		if (uc != umath[i + 3])
			bad++;
	}
	check(bad == 0, "unsigned long *, / and %");
}

t_printf()
{
	char buf[100], what[160];
	register int i, bad;

	bad = 0;
	for (i = 0; i < N(icases); i++) {
		sprintf(buf, icases[i].fmt, icases[i].v);
		if (strcmp(buf, icases[i].want) != 0) {
			bad++;
			printf("  \"%s\" of %d: \"%s\", not \"%s\"\n", icases[i].fmt, icases[i].v,
			       buf, icases[i].want);
		}
	}
	for (i = 0; i < N(lcases); i++) {
		sprintf(buf, lcases[i].fmt, lcases[i].v);
		if (strcmp(buf, lcases[i].want) != 0) {
			bad++;
			printf("  \"%s\" of %ld: \"%s\", not \"%s\"\n", lcases[i].fmt,
			       lcases[i].v, buf, lcases[i].want);
		}
	}
	for (i = 0; i < N(scases); i++) {
		sprintf(buf, scases[i].fmt, scases[i].v);
		if (strcmp(buf, scases[i].want) != 0) {
			bad++;
			printf("  \"%s\": \"%s\", not \"%s\"\n", scases[i].fmt, buf, scases[i].want);
		}
	}
	sprintf(what, "printf of ints, longs and strings: %d cases",
		N(icases) + N(lcases) + N(scases));
	check(bad == 0, what);

	bad = 0;
	for (i = 0; i < N(fcases); i++) {
		sprintf(buf, fcases[i].fmt, fcases[i].bits);
		if (strcmp(buf, fcases[i].want) != 0) {
			if (bad++ < 8)
				printf("  \"%s\" of $%08lx: \"%s\", not \"%s\"\n", fcases[i].fmt,
				       fcases[i].bits, buf, fcases[i].want);
		}
	}
	sprintf(what, "printf of floats, exactly rounded: %d cases", N(fcases));
	check(bad == 0, what);

	i = sprintf(buf, "%s=%d%%%c", "x", 5, '!');
	check(i == 5 && strcmp(buf, "x=5%!") == 0, "sprintf's count, %% and %c");
	sprintf(buf, "%*d|%-*d|%.*s", 4, 1, 3, 2, 2, "abc");
	check(strcmp(buf, "   1|2  |ab") == 0, "* for a width and a precision");
}

t_atof()
{
	char *end, what[100];
	register int i, bad;
	double f;
	long bits;

	bad = 0;
	for (i = 0; i < N(acases); i++) {
		f = strtod(acases[i].s, &end);
		bits = *(long *)&f;
		if (bits != acases[i].bits || end - acases[i].s != acases[i].used) {
			bad++;
			printf("  strtod(\"%s\"): $%08lx using %d, not $%08lx using %d\n",
			       acases[i].s, bits, (int)(end - acases[i].s), acases[i].bits,
			       acases[i].used);
		}
	}
	sprintf(what, "strtod, exactly rounded: %d cases", N(acases));
	check(bad == 0, what);
	f = atof("2.5");
	bits = *(long *)&f;
	check(bits == 0xa0000042L, "atof");
	errno = 0;
	strtod("1e30", &end);
	check(errno == ERANGE, "strtod past the largest float sets ERANGE");
}

t_strtol()
{
	char *end;

	check(atoi("  -123x") == -123 && atoi("32767") == 32767, "atoi");
	check(atol("2147483647") == 2147483647L && atol("-100000") == -100000L, "atol");
	check(strtol("0x1F", &end, 0) == 31 && *end == 0 && strtol("017", (char **)0, 0) == 15 &&
	      strtol("z", &end, 36) == 35, "strtol's bases");
	errno = 0;
	check(strtol("99999999999", &end, 10) == 0x7fffffffL && errno == ERANGE && *end == 0,
	      "strtol clamps with ERANGE");
	check(strtoul("4294967295", (char **)0, 10) == 0xffffffffL, "strtoul to the top");
	check(strtol("  +", &end, 10) == 0 && end[-1] != '+', "strtol of no number");
}

t_string()
{
	char buf[64], *p;

	strcpy(buf, "hello");
	strcat(buf, ", world");
	check(strlen(buf) == 12 && strcmp(buf, "hello, world") == 0, "strcpy, strcat, strlen");
	check(strcmp("abc", "abd") < 0 && strcmp("b", "a") > 0 && strcmp("\377", "a") > 0 &&
	      strncmp("abcx", "abcy", 3) == 0, "strcmp and strncmp, unsigned");
	strncpy(buf, "ab", 5);
	check(buf[0] == 'a' && buf[2] == 0 && buf[4] == 0, "strncpy pads with NULs");
	strcpy(buf, "a,b,,c");
	p = strtok(buf, ",");
	check(p && strcmp(p, "a") == 0 && strcmp(strtok((char *)0, ","), "b") == 0 &&
	      strcmp(strtok((char *)0, ","), "c") == 0 && strtok((char *)0, ",") == NULL,
	      "strtok");
	p = "hello";
	check(strchr(p, 'l') == p + 2 && strrchr(p, 'l') == p + 3 && strchr(p, 0) == p + 5 &&
	      strchr(p, 'z') == NULL && strstr(p, "llo") == p + 2 && strpbrk(p, "ol") == p + 2,
	      "strchr, strrchr, strstr, strpbrk");
	strcpy(buf, "abcdefgh");
	memmove(buf + 2, buf, 5);
	check(memcmp(buf, "ababcdeh", 8) == 0, "memmove with overlap");
	memmove(buf, buf + 2, 5);
	check(memcmp(buf, "abcdedeh", 8) == 0, "memmove the other way");
	check(strspn("aabxc", "ab") == 3 && strcspn("aabxc", "x") == 3, "strspn and strcspn");
}

t_ctype()
{
	register int c, bad;

	bad = 0;
	for (c = -128; c < 256; c++) {
		if ((isalpha(c) != 0) != (c >= 'A' && c <= 'Z' || c >= 'a' && c <= 'z'))
			bad++;
		if ((isdigit(c) != 0) != (c >= '0' && c <= '9'))
			bad++;
		if ((isspace(c) != 0) != (c == ' ' || c >= 9 && c <= 13))
			bad++;
		if ((isprint(c) != 0) != (c >= 32 && c < 127))
			bad++;
	}
	check(bad == 0 && isspace(EOF) == 0, "ctype, from -128 to 255 and EOF");
	check(toupper('a') == 'A' && toupper('A') == 'A' && tolower('Z') == 'z' &&
	      toupper('1') == '1', "toupper and tolower");
}

t_malloc()
{
	char *p[40], *q;
	register int i, j, bad;
	unsigned sz;

	bad = 0;
	for (i = 0; i < 40; i++) {
		sz = (i * 37) % 300 + 1;
		if ((p[i] = malloc(sz)) == NULL)
			bad++;
		else
			memset(p[i], i, sz);
	}
	for (i = 0; i < 40; i += 2)
		free(p[i]);
	for (i = 0; i < 40; i += 2)
		p[i] = malloc(100);
	for (i = 0; i < 40; i += 2)
		memset(p[i], i, 100);
	for (i = 1; i < 40; i += 2) {
		sz = (i * 37) % 300 + 1;
		for (j = 0; j < sz; j++)
			if (p[i][j] != i)
				bad++;
	}
	for (i = 0; i < 40; i++)
		free(p[i]);
	check(bad == 0, "malloc and free keep blocks apart");
	q = lmalloc(200000L);
	check(q != NULL, "lmalloc of 200000 bytes");
	if (q) {
		q[0] = 1;
		q[199999L] = 2;
		free(q);
	}
	q = malloc(10);
	strcpy(q, "123456789");
	q = realloc(q, 5000);
	check(q && strcmp(q, "123456789") == 0, "realloc keeps the contents");
	free(q);
	q = calloc(100, 3);
	for (i = 0, bad = 0; i < 300; i++)
		bad += q[i] != 0;
	check(bad == 0, "calloc clears");
	free(q);
	check(lmalloc(10000000L) == NULL && errno == ENOMEM, "too much is NULL, with ENOMEM");
}

static jmp_buf env;

static
deep(n)
int n;
{
	if (n == 0)
		longjmp(env, 7);
	deep(n - 1);
}

t_setjmp()
{
	register int r, k;

	k = 11;
	if ((r = setjmp(env)) == 0) {
		deep(20);
		check(0, "longjmp came back");
	} else
		check(r == 7 && k == 11, "setjmp and longjmp, from 20 calls down");
	if ((r = setjmp(env)) == 0)
		longjmp(env, 0);
	else
		check(r == 1, "longjmp(env, 0) makes setjmp return 1");
}

static
cmpint(a, b)
int *a, *b;
{
	return *a - *b;
}

t_qsort()
{
	int a[100], key, *hit;
	register int i, bad;

	srand(1);
	for (i = 0; i < 100; i++)
		a[i] = rand() % 1000;
	qsort((char *)a, 100, sizeof(int), cmpint);
	for (i = 1, bad = 0; i < 100; i++)
		bad += a[i - 1] > a[i];
	check(bad == 0, "qsort");
	key = a[37];
	hit = (int *)bsearch((char *)&key, (char *)a, 100, sizeof(int), cmpint);
	check(hit && *hit == key, "bsearch");
}

t_scanf()
{
	int i, j;
	long l;
	float f;
	char s[20], c, rest[20];

	check(sscanf("  12 -34 x", "%d %d", &i, &j) == 2 && i == 12 && j == -34, "sscanf %d");
	check(sscanf("100000 0x1f 017", "%ld %i %o", &l, &i, &j) == 3 && l == 100000L &&
	      i == 31 && j == 15, "sscanf %ld %i %o");
	check(sscanf("word, more", "%s %c%s", s, &c, rest) == 3 && strcmp(s, "word,") == 0 &&
	      c == 'm' && strcmp(rest, "ore") == 0, "sscanf %s and %c");
	check(sscanf("2.5e3 abc", "%f %[a-c]", &f, s) == 2 && *(long *)&f == 0x9c40004cL,
	      "sscanf %f");
	check(sscanf("abc:def", "%[^:]:%s", s, rest) == 2 && strcmp(s, "abc") == 0 &&
	      strcmp(rest, "def") == 0, "sscanf %[^:]");
	check(sscanf("", "%d", &i) == EOF && sscanf("x", "%d", &i) == 0, "sscanf: EOF, or 0");
	check(sscanf("12345", "%3d%d", &i, &j) == 2 && i == 123 && j == 45, "sscanf widths");
}

t_files(dir)
char *dir;
{
	char name[64], name2[64], buf[100];
	register FILE *f;
	register int i, c, bad;
	long pos;

	sprintf(name, "%s/t1.txt", dir);
	sprintf(name2, "%s/t2.txt", dir);
	f = fopen(name, "w");
	check(f != NULL, "fopen for writing");
	if (f == NULL)
		return;
	for (i = 0; i < 300; i++)
		fprintf(f, "line %d\n", i);
	check(fclose(f) == 0, "fclose");
	f = fopen(name, "r");
	for (i = 0, bad = 0; i < 300; i++) {
		if (fgets(buf, sizeof(buf), f) == NULL)
			bad++;
		else {
			sprintf(name2, "line %d\n", i);
			bad += strcmp(buf, name2) != 0;
		}
	}
	check(bad == 0 && fgets(buf, sizeof(buf), f) == NULL && feof(f),
	      "fgets reads back 300 lines, then the end");
	fseek(f, 6L, 0);
	check(getc(f) == '\n' && ftell(f) == 7L, "fseek and ftell");
	c = getc(f);
	ungetc(c, f);
	check(getc(f) == 'l' && ftell(f) == 8L, "ungetc");
	fseek(f, -9L, 2);
	fgets(buf, sizeof(buf), f);
	check(strcmp(buf, "line 299\n") == 0, "fseek from the end");
	fclose(f);

	f = fopen(name, "r+");
	fseek(f, 5L, 0);
	fputs("ZZZ", f);
	fseek(f, 0L, 0);
	fgets(buf, sizeof(buf), f);
	check(strcmp(buf, "line ZZZine 1\n") == 0, "update mode: write, seek, read");
	fclose(f);

	sprintf(name2, "%s/t2.txt", dir);
	f = fopen(name2, "w");
	for (i = 0; i < 2000; i++)
		buf[i % 100] = i;
	fwrite(buf, 1, 100, f);
	fclose(f);
	f = fopen(name2, "a");
	fwrite("tail", 1, 4, f);
	fclose(f);
	f = fopen(name2, "r");
	i = fread(buf, 1, 100, f);
	c = fread(name, 1, 10, f);
	name[c] = 0;
	check(i == 100 && c == 4 && strcmp(name, "tail") == 0, "fwrite, append, fread");
	fclose(f);

	sprintf(name, "%s/t1.txt", dir);
	check(remove(name) == 0 && fopen(name, "r") == NULL && errno == ENOENT,
	      "remove, and then fopen fails with ENOENT");
	sprintf(name, "%s/t3.txt", dir);
	check(rename(name2, name) == 0 && remove(name) == 0, "rename");
}

main(argc, argv)
int argc;
char **argv;
{
	check(argc == 4 && strcmp(argv[1], "one") == 0 && strcmp(argv[2], "two words") == 0,
	      "argv: words and a quoted phrase");
	t_lmath();
	t_printf();
	t_atof();
	t_strtol();
	t_string();
	t_ctype();
	t_malloc();
	t_setjmp();
	t_qsort();
	t_scanf();
	t_files(argc > 3 ? argv[3] : "prg.tmp");
	printf("RESULT hcclib pass=%d fail=%d\n", npass, nfail);
	return nfail != 0;
}
