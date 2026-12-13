/* ctype.h, for the programs hcc compiles. The table runs from -128 to 255, so a plain char --
 * signed here -- may be passed as it is, and so may EOF. */
#ifndef _CTYPE_H
#define _CTYPE_H

extern unsigned char _ctype[];
#define _U	01	/* upper case */
#define _L	02	/* lower case */
#define _D	04	/* digit */
#define _S	010	/* white space */
#define _P	020	/* punctuation */
#define _C	040	/* control */
#define _X	0100	/* hexadecimal digit */
#define _B	0200	/* the space character */

#define isalpha(c)	((_ctype + 128)[c] & (_U | _L))
#define isupper(c)	((_ctype + 128)[c] & _U)
#define islower(c)	((_ctype + 128)[c] & _L)
#define isdigit(c)	((_ctype + 128)[c] & _D)
#define isxdigit(c)	((_ctype + 128)[c] & _X)
#define isalnum(c)	((_ctype + 128)[c] & (_U | _L | _D))
#define isspace(c)	((_ctype + 128)[c] & _S)
#define ispunct(c)	((_ctype + 128)[c] & _P)
#define iscntrl(c)	((_ctype + 128)[c] & _C)
#define isprint(c)	((_ctype + 128)[c] & (_P | _U | _L | _D | _B))
#define isgraph(c)	((_ctype + 128)[c] & (_P | _U | _L | _D))
#define isascii(c)	(((c) & ~0177) == 0)
#define toascii(c)	((c) & 0177)
#define _toupper(c)	((c) - 'a' + 'A')
#define _tolower(c)	((c) - 'A' + 'a')
#endif
