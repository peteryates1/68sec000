/*
 * Buffered streams on the descriptors in io.c. getc and putc are macros in stdio.h, which come
 * here when a buffer is empty or full. The console is unbuffered -- the serial line is the slow
 * part, not the call -- and a file has a 512-byte buffer of its own. A stream opened for update
 * goes one way at a time: fseek or fflush between reading and writing, as C requires.
 */
#include <stdio.h>
#include <fcntl.h>
#include <errno.h>

long	lseek();
extern int (*_clnup)();

FILE _iob[_NFILE] = {
	{ 0, 0L, 0L, _IOREAD | _IOCON, 0 },
	{ 0, 0L, 0L, _IOWRT | _IOCON, 1 },
	{ 0, 0L, 0L, _IOWRT | _IOCON, 2 },
};

static char _bufs[_NFILE][BUFSIZ];
static char _ungot[_NFILE];	/* ungetc's character, where the buffer has no room for it */

/* Close every stream: exit() calls this, through _clnup. */
static
_fclall()
{
	register FILE *f;

	for (f = _iob; f < &_iob[_NFILE]; f++)
		if (f->_flag)
			fclose(f);
}

static FILE *
_fsetup(f, fd, flag)
register FILE *f;
int fd, flag;
{
	f->_file = fd;
	f->_flag = flag;
	f->_base = f->_ptr = _bufs[f - _iob];
	f->_cnt = 0;
	_clnup = _fclall;
	return f;
}

/* The flags for a mode: "r", "w" or "a", each with "+" for update and "b", ignored, anywhere. */
static
_fmode(mode, oflag)
register char *mode;
int *oflag;
{
	register int fl, rw;

	rw = 0;
	switch (*mode) {
	case 'r':
		fl = _IOREAD;
		*oflag = O_RDONLY;
		break;
	case 'w':
		fl = _IOWRT;
		*oflag = O_WRONLY | O_CREAT | O_TRUNC;
		break;
	case 'a':
		fl = _IOWRT;
		*oflag = O_WRONLY | O_CREAT | O_APPEND;
		break;
	default:
		return 0;
	}
	while (*++mode)
		if (*mode == '+')
			rw = 1;
	if (rw) {
		*oflag = (*oflag & ~3) | O_RDWR;
		fl = _IORW;
	}
	return fl;
}

static FILE *
_fopen(f, name, mode)
FILE *f;
char *name, *mode;
{
	int fl, fd, oflag;

	if ((fl = _fmode(mode, &oflag)) == 0) {
		errno = EINVAL;
		return NULL;
	}
	if ((fd = open(name, oflag, 0666)) < 0)
		return NULL;
	return _fsetup(f, fd, fl);
}

static FILE *
_ffree()
{
	register FILE *f;

	for (f = &_iob[3]; f < &_iob[_NFILE]; f++)
		if (f->_flag == 0)
			return f;
	errno = EMFILE;
	return NULL;
}

FILE *
fopen(name, mode)
char *name, *mode;
{
	register FILE *f;

	if ((f = _ffree()) == NULL)
		return NULL;
	return _fopen(f, name, mode);
}

FILE *
fdopen(fd, mode)
int fd;
char *mode;
{
	register FILE *f;
	int fl, oflag;

	if ((fl = _fmode(mode, &oflag)) == 0 || (f = _ffree()) == NULL)
		return NULL;
	return _fsetup(f, fd, fl);
}

/* Reopen a stream on a file: how a program sends stdout to a file of its own. */
FILE *
freopen(name, mode, f)
char *name, *mode;
register FILE *f;
{
	if (f->_flag && !(f->_flag & _IOCON))
		fclose(f);
	f->_flag = 0;
	return _fopen(f, name, mode);
}

fflush(f)
register FILE *f;
{
	register int n, r;

	if (f == NULL) {
		r = 0;
		for (f = _iob; f < &_iob[_NFILE]; f++)
			if (f->_flag && fflush(f) == EOF)
				r = EOF;
		return r;
	}
	r = 0;
	if (f->_flag & (_IOCON | _IOSTRG))
		return 0;
	if (f->_flag & _IOWRT) {
		n = f->_ptr - f->_base;
		if (n > 0 && write(f->_file, f->_base, n) != n) {
			f->_flag |= _IOERR;
			r = EOF;
		}
	} else if ((f->_flag & _IOREAD) && f->_cnt > 0)
		lseek(f->_file, -(long)f->_cnt, 1);	/* back to where the reader is */
	f->_ptr = f->_base;
	f->_cnt = 0;
	if (f->_flag & _IORW)
		f->_flag &= ~(_IOREAD | _IOWRT);
	return r;
}

fclose(f)
register FILE *f;
{
	register int r;

	if (f->_flag == 0)
		return EOF;
	if (f->_flag & _IOCON)
		return 0;
	r = fflush(f);
	if (close(f->_file) < 0)
		r = EOF;
	f->_flag = 0;
	return r;
}

/* getc's buffer is empty: fill it, and return the first character. */
_filbuf(f)
register FILE *f;
{
	register int n;

	f->_cnt = 0;
	if (f->_flag & _IORW) {
		if (f->_flag & _IOWRT)
			fflush(f);
		f->_flag |= _IOREAD;
	}
	if (!(f->_flag & _IOREAD) || (f->_flag & (_IOEOF | _IOERR)))
		return EOF;
	if (f->_flag & _IOCON) {
		if ((n = _cgetc()) < 0)
			f->_flag |= _IOEOF;
		return n;
	}
	n = read(f->_file, f->_base, BUFSIZ);
	if (n <= 0) {
		f->_flag |= n < 0 ? _IOERR : _IOEOF;
		return EOF;
	}
	f->_ptr = f->_base;
	f->_cnt = n - 1;
	return *f->_ptr++ & 0377;
}

/* putc's buffer is full, or this is the first character: write it out and start again. */
_flsbuf(c, f)
int c;
register FILE *f;
{
	register int n;

	f->_cnt = 0;
	if (f->_flag & _IORW) {
		if (f->_flag & _IOREAD)
			fflush(f);
		f->_flag |= _IOWRT;
	}
	if (!(f->_flag & _IOWRT) || (f->_flag & _IOERR))
		return EOF;
	if (f->_flag & _IOCON) {
		_cputc(c);
		return c & 0377;
	}
	if (f->_flag & _IOSTRG)		/* sprintf's string is full: drop the rest */
		return c & 0377;
	n = f->_ptr - f->_base;
	if (n > 0 && write(f->_file, f->_base, n) != n) {
		f->_flag |= _IOERR;
		return EOF;
	}
	f->_ptr = f->_base;
	*f->_ptr++ = c;
	f->_cnt = BUFSIZ - 1;
	return c & 0377;
}

fgetc(f)
FILE *f;
{
	return getc(f);
}

fputc(c, f)
int c;
FILE *f;
{
	return putc(c, f);
}

ungetc(c, f)
int c;
register FILE *f;
{
	register int i;

	if (c == EOF)
		return EOF;
	if (f->_flag & _IORW) {
		if (f->_flag & _IOWRT)
			fflush(f);
		f->_flag |= _IOREAD;
	}
	if (!(f->_flag & _IOREAD))
		return EOF;
	if (f->_base && f->_ptr > f->_base) {
		*--f->_ptr = c;
		f->_cnt++;
	} else {
		if (f->_cnt > 0)
			return EOF;
		i = f - _iob;
		_ungot[i] = c;
		f->_ptr = &_ungot[i];
		f->_cnt = 1;
	}
	f->_flag &= ~_IOEOF;
	return c & 0377;
}

char *
fgets(s, n, f)
char *s;
register int n;
register FILE *f;
{
	register char *p;
	register int c;

	p = s;
	while (n > 1 && (c = getc(f)) != EOF) {
		*p++ = c;
		n--;
		if (c == '\n')
			break;
	}
	if (p == s)
		return NULL;
	*p = 0;
	return s;
}

char *
gets(s)
char *s;
{
	register char *p;
	register int c;

	p = s;
	while ((c = getc(stdin)) != EOF && c != '\n')
		*p++ = c;
	if (c == EOF && p == s)
		return NULL;
	*p = 0;
	return s;
}

fputs(s, f)
register char *s;
register FILE *f;
{
	while (*s)
		if (putc(*s++, f) == EOF)
			return EOF;
	return 0;
}

puts(s)
char *s;
{
	if (fputs(s, stdout) == EOF)
		return EOF;
	return putc('\n', stdout);
}

fread(p, size, n, f)
register char *p;
int size, n;
register FILE *f;
{
	long want, got;
	register int c;

	want = (long)size * n;
	for (got = 0; got < want; got++) {
		if ((c = getc(f)) == EOF)
			break;
		*p++ = c;
	}
	return size ? (int)(got / size) : 0;
}

fwrite(p, size, n, f)
register char *p;
int size, n;
register FILE *f;
{
	long want, put;

	want = (long)size * n;
	for (put = 0; put < want; put++)
		if (putc(*p++, f) == EOF)
			break;
	return size ? (int)(put / size) : 0;
}

fseek(f, off, whence)
register FILE *f;
long off;
int whence;
{
	if (f->_flag & (_IOCON | _IOSTRG))
		return -1;
	if (fflush(f) == EOF)		/* and the descriptor is where the stream was */
		return -1;
	f->_flag &= ~_IOEOF;
	return lseek(f->_file, off, whence) < 0 ? -1 : 0;
}

long
ftell(f)
register FILE *f;
{
	long pos;

	if (f->_flag & (_IOCON | _IOSTRG))
		return -1L;
	if ((pos = lseek(f->_file, 0L, 1)) < 0)
		return -1L;
	if (f->_flag & _IOREAD)
		pos -= f->_cnt;
	else if (f->_flag & _IOWRT)
		pos += f->_ptr - f->_base;
	return pos;
}

rewind(f)
FILE *f;
{
	fseek(f, 0L, 0);
	f->_flag &= ~_IOERR;
}

setbuf(f, buf)
FILE *f;
char *buf;
{
}

setvbuf(f, buf, mode, size)
FILE *f;
char *buf;
int mode, size;
{
	return 0;
}
