/*
 * The string and memory functions. A length is an int or unsigned, 16 bits, as K&R code passes
 * it; lmemcpy and lmemset take a long. strcmp and its kin compare as unsigned char, as C says.
 */
#include <stdio.h>

strlen(s)
register char *s;
{
	register char *p;

	for (p = s; *p; p++)
		;
	return p - s;
}

char *
strcpy(d, s)
register char *d, *s;
{
	char *r;

	r = d;
	while (*d++ = *s++)
		;
	return r;
}

char *
strncpy(d, s, n)
register char *d, *s;
register int n;
{
	char *r;

	r = d;
	while (n > 0 && *s) {
		*d++ = *s++;
		n--;
	}
	while (n-- > 0)
		*d++ = 0;
	return r;
}

char *
strcat(d, s)
register char *d, *s;
{
	char *r;

	r = d;
	while (*d)
		d++;
	while (*d++ = *s++)
		;
	return r;
}

char *
strncat(d, s, n)
register char *d, *s;
register int n;
{
	char *r;

	r = d;
	while (*d)
		d++;
	while (n-- > 0 && *s)
		*d++ = *s++;
	*d = 0;
	return r;
}

strcmp(a, b)
register char *a, *b;
{
	while (*a == *b) {
		if (*a == 0)
			return 0;
		a++;
		b++;
	}
	return (*a & 0377) - (*b & 0377);
}

strncmp(a, b, n)
register char *a, *b;
register int n;
{
	for (; n > 0; n--, a++, b++)
		if (*a != *b)
			return (*a & 0377) - (*b & 0377);
		else if (*a == 0)
			return 0;
	return 0;
}

char *
strchr(s, c)
register char *s;
register int c;
{
	c &= 0377;
	for (;; s++) {
		if ((*s & 0377) == c)
			return s;
		if (*s == 0)
			return NULL;
	}
}

char *
index(s, c)
char *s;
int c;
{
	return strchr(s, c);
}

char *
strrchr(s, c)
register char *s;
register int c;
{
	register char *r;

	c &= 0377;
	r = NULL;
	for (;; s++) {
		if ((*s & 0377) == c)
			r = s;
		if (*s == 0)
			return r;
	}
}

char *
rindex(s, c)
char *s;
int c;
{
	return strrchr(s, c);
}

strspn(s, set)
char *s, *set;
{
	register char *p;

	for (p = s; *p && strchr(set, *p); p++)
		;
	return p - s;
}

strcspn(s, set)
char *s, *set;
{
	register char *p;

	for (p = s; *p && !strchr(set, *p); p++)
		;
	return p - s;
}

char *
strpbrk(s, set)
register char *s;
char *set;
{
	for (; *s; s++)
		if (strchr(set, *s))
			return s;
	return NULL;
}

char *
strstr(s, t)
register char *s;
char *t;
{
	register int n;

	n = strlen(t);
	for (; *s; s++)
		if (*s == *t && strncmp(s, t, n) == 0)
			return s;
	return *t ? NULL : s;
}

char *
strtok(s, delim)
char *s, *delim;
{
	static char *next;
	register char *p;

	if (s == NULL)
		s = next;
	if (s == NULL)
		return NULL;
	s += strspn(s, delim);
	if (*s == 0) {
		next = NULL;
		return NULL;
	}
	p = s + strcspn(s, delim);
	if (*p) {
		*p++ = 0;
		next = p;
	} else
		next = NULL;
	return s;
}

char *
lmemcpy(d, s, n)
char *d, *s;
long n;
{
	register char *dp, *sp;

	dp = d;
	sp = s;
	while (n-- > 0)
		*dp++ = *sp++;
	return d;
}

char *
memcpy(d, s, n)
char *d, *s;
unsigned n;
{
	register char *dp, *sp;
	register unsigned k;

	dp = d;
	sp = s;
	for (k = n; k > 0; k--)
		*dp++ = *sp++;
	return d;
}

char *
memmove(d, s, n)
char *d, *s;
unsigned n;
{
	register char *dp, *sp;
	register unsigned k;

	if (d <= s || d >= s + n)
		return memcpy(d, s, n);
	dp = d + n;
	sp = s + n;
	for (k = n; k > 0; k--)
		*--dp = *--sp;
	return d;
}

bcopy(s, d, n)
char *s, *d;
unsigned n;
{
	memmove(d, s, n);
}

char *
lmemset(d, c, n)
char *d;
int c;
long n;
{
	register char *p;

	p = d;
	while (n-- > 0)
		*p++ = c;
	return d;
}

char *
memset(d, c, n)
char *d;
int c;
unsigned n;
{
	register char *p;
	register unsigned k;

	p = d;
	for (k = n; k > 0; k--)
		*p++ = c;
	return d;
}

bzero(d, n)
char *d;
unsigned n;
{
	memset(d, 0, n);
}

memcmp(a, b, n)
register char *a, *b;
unsigned n;
{
	register unsigned k;

	for (k = n; k > 0; k--, a++, b++)
		if (*a != *b)
			return (*a & 0377) - (*b & 0377);
	return 0;
}

char *
memchr(s, c, n)
register char *s;
register int c;
unsigned n;
{
	register unsigned k;

	c &= 0377;
	for (k = n; k > 0; k--, s++)
		if ((*s & 0377) == c)
			return s;
	return NULL;
}
