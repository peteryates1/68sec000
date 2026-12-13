/* unistd.h, for the programs hcc compiles: the Unix file calls. read and write take an
 * unsigned count, so 64KB at most; lread and lwrite take a long. */
#ifndef _UNISTD_H
#define _UNISTD_H
#define SEEK_SET 0
#define SEEK_CUR 1
#define SEEK_END 2
long	lseek(), lread(), lwrite();
char	*sbrk(), *lsbrk();
#endif
