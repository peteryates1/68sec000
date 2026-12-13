/*
 * Unix file descriptors on the DOS's handles. 0, 1 and 2 are the console; 3 to 6 are the
 * DOS's four handles. DOS_SEEK measures only from the start and the DOS will not say where a
 * handle is, so each descriptor's position is kept here. read and write take an unsigned
 * count, as in Unix V7; lread and lwrite take a long.
 *
 * The console reads a line at a time, with echo and backspace. ^D or ^Z at the start of a line
 * is the end of the input, and ^C ends the program, as Linux's terminal driver has them.
 */
#include <fcntl.h>
#include <errno.h>

long	dos();

#define DOS_PUTC	0
#define DOS_GETC	2
#define DOS_OPEN	4
#define DOS_READ	5
#define DOS_CLOSE	6
#define DOS_SIZE	7
#define DOS_WRITE	9
#define DOS_SEEK	10
#define DOS_DELETE	11
#define DOS_RENAME	12
#define DOS_MKDIR	13

#define DOS_O_WRITE	1L
#define DOS_O_CREATE	2L
#define DOS_O_TRUNC	4L
#define DOS_O_APPEND	8L

#define FD0	3
#define NHANDLE	4
static long _fdpos[NHANDLE];

/* A DOS error as errno; returns -1. */
_doserr(e)
long e;
{
	static char map[] = { 0, EINVAL, EBADF, EIO, ENOENT, EEXIST, EACCES, ENOSPC, EMFILE };

	e = -e;
	errno = (e > 0 && e < sizeof(map)) ? map[(int)e] : EIO;
	return -1;
}

/* The DOS has no current directory, so "./" and doubled slashes -- which Unix-minded code
 * makes freely -- come out before a name reaches it. */
_dosname(in, out, size)
register char *in, *out;
int size;
{
	char *start, *end;

	start = out;
	end = out + size - 1;
	while (*in && out < end) {
		if (in[0] == '.' && in[1] == '/' && (out == start || out[-1] == '/')) {
			in += 2;
			continue;
		}
		if (in[0] == '/' && out > start && out[-1] == '/') {
			in++;
			continue;
		}
		*out++ = *in++;
	}
	*out = 0;
}

static
_handle(fd)
int fd;
{
	if (fd < FD0 || fd >= FD0 + NHANDLE) {
		errno = EBADF;
		return -1;
	}
	return fd - FD0;
}

_cputc(c)
int c;
{
	if (c == '\n')
		dos(DOS_PUTC, (long)'\r', (char *)0, 0L);
	dos(DOS_PUTC, (long)(c & 0377), (char *)0, 0L);
}

static char _cline[256];
static int _clen, _cpos;

/* The next character from the console, reading a line when the last is used up. */
_cgetc()
{
	register int c;

	if (_cpos < _clen)
		return _cline[_cpos++] & 0377;
	_clen = _cpos = 0;
	for (;;) {
		c = (int)dos(DOS_GETC, 0L, (char *)0, 0L) & 0377;
		if (c == '\r' || c == '\n') {
			_cline[_clen++] = '\n';
			_cputc('\n');
			break;
		}
		if (c == 8 || c == 127) {
			if (_clen > 0) {
				_clen--;
				_cputc('\b');
				_cputc(' ');
				_cputc('\b');
			}
			continue;
		}
		if ((c == 4 || c == 26) && _clen == 0)
			return -1;
		if (c == 3) {
			_cputc('^');
			_cputc('C');
			_cputc('\n');
			_exit(130);
		}
		if (c < ' ' || _clen >= sizeof(_cline) - 1)
			continue;
		_cline[_clen++] = c;
		_cputc(c);
	}
	return _cline[_cpos++] & 0377;
}

open(path, flags, mode)
char *path;
int flags, mode;
{
	long m, h;
	char name[160];

	m = 0;
	if ((flags & 3) != O_RDONLY)
		m |= DOS_O_WRITE;
	if (flags & O_CREAT)
		m |= DOS_O_CREATE;
	if (flags & O_TRUNC)
		m |= DOS_O_TRUNC;
	if (flags & O_APPEND)
		m |= DOS_O_APPEND;
	_dosname(path, name, sizeof(name));
	h = dos(DOS_OPEN, m, name, 0L);
	if (h < 0)
		return _doserr(h);
	_fdpos[(int)h] = (flags & O_APPEND) ? dos(DOS_SIZE, h, (char *)0, 0L) : 0L;
	return (int)h + FD0;
}

creat(path, mode)
char *path;
int mode;
{
	return open(path, O_WRONLY | O_CREAT | O_TRUNC, mode);
}

long
lread(fd, buf, n)
int fd;
char *buf;
long n;
{
	register int h, c;
	long r;

	if (fd == 0) {		/* a line at most, as a terminal gives it */
		for (r = 0; r < n; ) {
			if ((c = _cgetc()) < 0)
				break;
			buf[r++] = c;
			if (c == '\n')
				break;
		}
		return r;
	}
	if ((h = _handle(fd)) < 0)
		return -1L;
	r = dos(DOS_READ, (long)h, buf, n);
	if (r < 0)
		return (long)_doserr(r);
	_fdpos[h] += r;
	return r;
}

read(fd, buf, n)
int fd;
char *buf;
unsigned n;
{
	return (int)lread(fd, buf, (long)n);
}

long
lwrite(fd, buf, n)
int fd;
char *buf;
long n;
{
	register int h;
	long r;

	if (fd == 1 || fd == 2) {
		for (r = 0; r < n; r++)
			_cputc(buf[r]);
		return n;
	}
	if ((h = _handle(fd)) < 0)
		return -1L;
	r = dos(DOS_WRITE, (long)h, buf, n);
	if (r < 0)
		return (long)_doserr(r);
	_fdpos[h] += r;
	return r;
}

write(fd, buf, n)
int fd;
char *buf;
unsigned n;
{
	return (int)lwrite(fd, buf, (long)n);
}

long
lseek(fd, off, whence)
int fd;
long off;
int whence;
{
	register int h;
	long r;

	if ((h = _handle(fd)) < 0)
		return -1L;
	if (whence == 1)
		off += _fdpos[h];
	else if (whence == 2) {
		if ((r = dos(DOS_SIZE, (long)h, (char *)0, 0L)) < 0)
			return (long)_doserr(r);
		off += r;
	}
	if (off < 0) {
		errno = EINVAL;
		return -1L;
	}
	if ((r = dos(DOS_SEEK, (long)h, (char *)0, off)) < 0)
		return (long)_doserr(r);
	return _fdpos[h] = r;
}

close(fd)
int fd;
{
	register int h;
	long r;

	if (fd >= 0 && fd < FD0)
		return 0;
	if ((h = _handle(fd)) < 0)
		return -1;
	r = dos(DOS_CLOSE, (long)h, (char *)0, 0L);
	return r < 0 ? _doserr(r) : 0;
}

isatty(fd)
int fd;
{
	return fd >= 0 && fd < FD0;
}

unlink(path)
char *path;
{
	long r;
	char name[160];

	_dosname(path, name, sizeof(name));
	r = dos(DOS_DELETE, 0L, name, 0L);
	return r < 0 ? _doserr(r) : 0;
}

remove(path)
char *path;
{
	return unlink(path);
}

rename(from, to)
char *from, *to;
{
	long r;
	char f[160], t[160];

	_dosname(from, f, sizeof(f));
	_dosname(to, t, sizeof(t));
	r = dos(DOS_RENAME, (long)t, f, 0L);
	return r < 0 ? _doserr(r) : 0;
}

mkdir(path, mode)
char *path;
int mode;
{
	long r;
	char name[160];

	_dosname(path, name, sizeof(name));
	r = dos(DOS_MKDIR, 0L, name, 0L);
	return r < 0 ? _doserr(r) : 0;
}

getpid()
{
	return 1;
}
