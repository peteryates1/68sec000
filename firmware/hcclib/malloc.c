/*
 * malloc and its family, on the memory between the bss and the stack: crt0.s leaves its bounds
 * in _brk and _brklim. A block is a header -- the next free block, and the block's size in
 * 8-byte units -- then the space. Free blocks are kept in address order and merged with their
 * neighbours, as in K&R. malloc takes an unsigned, as K&R code passes it, so 64KB at most;
 * lmalloc, lcalloc and lrealloc take longs.
 */
#include <stdio.h>
#include <errno.h>

extern char *_brk, *_brklim;

typedef struct hdr {
	struct hdr *next;
	long	size;
} HDR;

static HDR _fhead;
static HDR *_frp;

char *
lsbrk(n)
long n;
{
	char *p;

	n = (n + 1) & ~1L;
	if (n < 0 || n > _brklim - _brk) {
		errno = ENOMEM;
		return (char *)-1L;
	}
	p = _brk;
	_brk += n;
	return p;
}

char *
sbrk(n)
int n;
{
	return lsbrk((long)n);
}

static HDR *
_more(nu)
long nu;
{
	register char *cp;
	register HDR *up;
	long want;

	want = nu < 1024 ? 1024 : nu;		/* 8KB at a time, if there is that much */
	if ((cp = lsbrk(want * sizeof(HDR))) == (char *)-1L) {
		want = nu;
		if ((cp = lsbrk(want * sizeof(HDR))) == (char *)-1L)
			return NULL;
	}
	up = (HDR *)cp;
	up->size = want;
	free((char *)(up + 1));
	return _frp;
}

char *
lmalloc(n)
long n;
{
	register HDR *p, *prev;
	long nu;

	if (n < 0) {
		errno = ENOMEM;
		return NULL;
	}
	nu = ((n + sizeof(HDR) - 1) >> 3) + 1;
	if ((prev = _frp) == NULL) {
		_fhead.next = _frp = prev = &_fhead;
		_fhead.size = 0;
	}
	for (p = prev->next; ; prev = p, p = p->next) {
		if (p->size >= nu) {
			if (p->size == nu)
				prev->next = p->next;
			else {
				p->size -= nu;
				p += p->size;
				p->size = nu;
			}
			_frp = prev;
			return (char *)(p + 1);
		}
		if (p == _frp && (p = _more(nu)) == NULL) {
			errno = ENOMEM;
			return NULL;
		}
	}
}

char *
malloc(n)
unsigned n;
{
	return lmalloc((long)n);
}

free(ap)
char *ap;
{
	register HDR *bp, *p;

	if (ap == NULL)
		return;
	bp = (HDR *)ap - 1;
	for (p = _frp; !(bp > p && bp < p->next); p = p->next)
		if (p >= p->next && (bp > p || bp < p->next))
			break;			/* at one end of the arena or the other */
	if (bp + bp->size == p->next) {
		bp->size += p->next->size;
		bp->next = p->next->next;
	} else
		bp->next = p->next;
	if (p + p->size == bp) {
		p->size += bp->size;
		p->next = bp->next;
	} else
		p->next = bp;
	_frp = p;
}

char *
lcalloc(n, size)
long n, size;
{
	register char *p;

	if ((p = lmalloc(n * size)) != NULL)
		lmemset(p, 0, n * size);
	return p;
}

char *
calloc(n, size)
unsigned n, size;
{
	return lcalloc((long)n, (long)size);
}

char *
lrealloc(ap, n)
char *ap;
long n;
{
	register char *p;
	long have;

	if (ap == NULL)
		return lmalloc(n);
	have = (((HDR *)ap - 1)->size - 1) * sizeof(HDR);
	if (n <= have)
		return ap;
	if ((p = lmalloc(n)) == NULL)
		return NULL;
	lmemcpy(p, ap, have);
	free(ap);
	return p;
}

char *
realloc(ap, n)
char *ap;
unsigned n;
{
	return lrealloc(ap, (long)n);
}

char *
strdup(s)
char *s;
{
	register char *p;

	if ((p = malloc(strlen(s) + 1)) != NULL)
		strcpy(p, s);
	return p;
}
