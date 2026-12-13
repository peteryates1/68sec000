/* stdio.h, for the programs hcc compiles (firmware/hcclib). int is 16 bits there, and there
 * are no prototypes, so a function taking a long or a pointer must be passed one: NULL is 0L
 * for that reason, and a count passed to fseek must be a long. */
#ifndef _STDIO_H
#define _STDIO_H

#define BUFSIZ	512
#define _NFILE	7	/* stdin, stdout, stderr and the DOS's four handles */
#define EOF	(-1)
#ifndef NULL
#define NULL	0L
#endif
#define SEEK_SET 0
#define SEEK_CUR 1
#define SEEK_END 2

typedef struct _iobuf {
	int	_cnt;		/* characters left to read in the buffer, or room left to write */
	char	*_ptr;		/* the next character */
	char	*_base;		/* the buffer; none for the console */
	int	_flag;
	int	_file;		/* the descriptor */
} FILE;

#define _IOREAD	01
#define _IOWRT	02
#define _IOEOF	020
#define _IOERR	040
#define _IOSTRG	0100	/* sprintf's: a string in memory */
#define _IORW	0200	/* opened for update; _IOREAD or _IOWRT says which way it is going */
#define _IOCON	0400	/* the console: unbuffered, through the DOS */

extern FILE _iob[];
#define stdin	(&_iob[0])
#define stdout	(&_iob[1])
#define stderr	(&_iob[2])

#define getc(p)		(--(p)->_cnt >= 0 ? *(p)->_ptr++ & 0377 : _filbuf(p))
#define putc(x, p)	(--(p)->_cnt >= 0 ? (*(p)->_ptr++ = (x)) & 0377 : _flsbuf((x), (p)))
#define getchar()	getc(stdin)
#define putchar(x)	putc((x), stdout)
#define feof(p)		(((p)->_flag & _IOEOF) != 0)
#define ferror(p)	(((p)->_flag & _IOERR) != 0)
#define clearerr(p)	((p)->_flag &= ~(_IOERR | _IOEOF))
#define fileno(p)	((p)->_file)

FILE	*fopen(), *freopen(), *fdopen();
char	*fgets(), *gets();
long	ftell();
#endif
