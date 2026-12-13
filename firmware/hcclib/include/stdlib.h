/* stdlib.h, for the programs hcc compiles. Only what returns something other than an int is
 * declared: K&R code declares the rest for itself, often differently, and hcc rejects a second
 * declaration that disagrees. malloc takes an unsigned, so 64KB at most; lmalloc takes a long.
 * double is float, 4 bytes, in Motorola's FFP format. */
#ifndef _STDLIB_H
#define _STDLIB_H

#ifndef NULL
#define NULL	0L
#endif
#define RAND_MAX	32767
#define EXIT_SUCCESS	0
#define EXIT_FAILURE	1

char	*malloc(), *calloc(), *realloc(), *lmalloc(), *lcalloc(), *lrealloc(), *getenv();
char	*bsearch();
long	atol(), strtol(), labs();
unsigned long strtoul();
double	atof(), strtod();
#endif
