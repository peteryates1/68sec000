/* string.h, for the programs hcc compiles. A length is an int, 16 bits: lmemcpy and lmemset
 * take a long, for blocks of more than 64KB. */
#ifndef _STRING_H
#define _STRING_H

char	*strcpy(), *strncpy(), *strcat(), *strncat(), *strchr(), *strrchr(), *index(), *rindex();
char	*strpbrk(), *strstr(), *strtok(), *strdup();
char	*memcpy(), *memmove(), *memset(), *memchr(), *lmemcpy(), *lmemset();
#endif
