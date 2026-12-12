/* A small C library for programs ported to the 68sec000 DOS: stdio over its system calls, a heap,
 * strings, ctype, and an exit() that returns to the DOS from any depth (see crt0.S).
 *
 * Files are buffered 512 bytes at a time, the DOS's own staging size. The console is unbuffered and
 * gets CR LF for '\n'; files keep bare LF. The heap is a K&R free-list allocator over
 * __heap_start..__heap_end, which crt0.S takes from the basepage, and its break only ever rises,
 * so its final height is the peak. If a program sets libc_report_memory, exit() reports that and
 * the private stack's high-water mark.
 */
#include <stdarg.h>
#include "stdio.h"
#include "ctype.h"
#include "dosabi.h"
#include "errno.h"
#include "fcntl.h"
#include "unistd.h"

extern long dos_call(long fn, long d1, const void *a0, long d2);
extern char *__heap_start, *__heap_end, *__stack_limit, *__stack_top;   /* crt0.S */
int libc_report_memory;
int main(int argc, char **argv);
void exit(int code) __attribute__((noreturn));
size_t strlen(const char *s);
char *strchr(const char *s, int c);
void *memset(void *d, int c, size_t n);
void *memcpy(void *d, const void *s, size_t n);
void free(void *p);

/* ------------------------------------------------------------------------------------------ */
/* strings and memory                                                                           */

size_t strlen(const char *s) { const char *p = s; while (*p) p++; return (size_t)(p - s); }
char *strcpy(char *d, const char *s) { char *r = d; while ((*d++ = *s++) != 0) ; return r; }
char *strncpy(char *d, const char *s, size_t n)
{
    char *r = d;
    while (n && (*d = *s) != 0) { d++; s++; n--; }
    while (n--) *d++ = 0;
    return r;
}
char *strcat(char *d, const char *s) { strcpy(d + strlen(d), s); return d; }
char *strncat(char *d, const char *s, size_t n)
{
    char *e = d + strlen(d);
    while (n-- && *s) *e++ = *s++;
    *e = 0;
    return d;
}
int strcmp(const char *a, const char *b)
{
    while (*a && *a == *b) { a++; b++; }
    return (unsigned char)*a - (unsigned char)*b;
}
int strncmp(const char *a, const char *b, size_t n)
{
    for (; n; n--, a++, b++)
        if (*a != *b || !*a)
            return (unsigned char)*a - (unsigned char)*b;
    return 0;
}
char *strchr(const char *s, int c)
{
    for (;; s++) {
        if (*s == (char)c) return (char *)s;
        if (!*s) return 0;
    }
}
char *strrchr(const char *s, int c)
{
    const char *r = 0;
    for (;; s++) {
        if (*s == (char)c) r = s;
        if (!*s) return (char *)r;
    }
}
void *memcpy(void *d, const void *s, size_t n)
{
    char *dp = d; const char *sp = s;
    while (n--) *dp++ = *sp++;
    return d;
}
void *memmove(void *d, const void *s, size_t n)
{
    char *dp = d; const char *sp = s;
    if (dp < sp) while (n--) *dp++ = *sp++;
    else { dp += n; sp += n; while (n--) *--dp = *--sp; }
    return d;
}
void *memset(void *d, int c, size_t n) { char *p = d; while (n--) *p++ = (char)c; return d; }
int memcmp(const void *a, const void *b, size_t n)
{
    const unsigned char *x = a, *y = b;
    for (; n; n--, x++, y++)
        if (*x != *y) return *x - *y;
    return 0;
}

/* ------------------------------------------------------------------------------------------ */
/* ctype, ASCII only. Weak, because old programs often bring their own -- hcc's tok.c defines   */
/* isalpha, isalnum and tolower -- and a program's own must win.                                */
#define WEAK __attribute__((weak))

WEAK int isupper(int c)  { return c >= 'A' && c <= 'Z'; }
WEAK int islower(int c)  { return c >= 'a' && c <= 'z'; }
WEAK int isalpha(int c)  { return isupper(c) || islower(c); }
WEAK int isdigit(int c)  { return c >= '0' && c <= '9'; }
WEAK int isalnum(int c)  { return isalpha(c) || isdigit(c); }
WEAK int isxdigit(int c) { return isdigit(c) || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F'); }
WEAK int isspace(int c)  { return c == ' ' || (c >= '\t' && c <= '\r'); }
WEAK int isprint(int c)  { return c >= ' ' && c < 0x7F; }
WEAK int iscntrl(int c)  { return (c >= 0 && c < ' ') || c == 0x7F; }
WEAK int ispunct(int c)  { return isprint(c) && c != ' ' && !isalnum(c); }
WEAK int toupper(int c)  { return islower(c) ? c - 'a' + 'A' : c; }
WEAK int tolower(int c)  { return isupper(c) ? c - 'A' + 'a' : c; }

int atoi(const char *s)
{
    int n = 0, neg = 0;
    while (isspace((unsigned char)*s)) s++;
    if (*s == '-' || *s == '+') neg = *s++ == '-';
    while (isdigit((unsigned char)*s)) n = n * 10 + (*s++ - '0');
    return neg ? -n : n;
}
long atol(const char *s) { return atoi(s); }
int abs(int v) { return v < 0 ? -v : v; }

/* ------------------------------------------------------------------------------------------ */
/* heap                                                                                         */

typedef union header {
    struct { union header *next; unsigned long units; } s;
    long align[2];
} Header;

static Header heap_base, *freep;
static char *brk_;

static Header *morecore(unsigned long units)
{
    Header *h;
    if (!brk_)
        brk_ = __heap_start;
    if (units * sizeof(Header) > (unsigned long)(__heap_end - brk_))
        return 0;
    h = (Header *)brk_;
    brk_ += units * sizeof(Header);
    h->s.units = units;
    free(h + 1);
    return freep;
}

void *malloc(size_t n)
{
    Header *p, *prev;
    unsigned long units = (n + sizeof(Header) - 1) / sizeof(Header) + 1;

    if ((prev = freep) == 0) {
        heap_base.s.next = freep = prev = &heap_base;
        heap_base.s.units = 0;
    }
    for (p = prev->s.next;; prev = p, p = p->s.next) {
        if (p->s.units >= units) {
            if (p->s.units == units)
                prev->s.next = p->s.next;
            else {
                p->s.units -= units;
                p += p->s.units;
                p->s.units = units;
            }
            freep = prev;
            return p + 1;
        }
        if (p == freep && (p = morecore(units)) == 0)
            return 0;
    }
}

void free(void *ap)
{
    Header *b, *p;
    if (!ap)
        return;
    b = (Header *)ap - 1;
    for (p = freep; !(b > p && b < p->s.next); p = p->s.next)
        if (p >= p->s.next && (b > p || b < p->s.next))
            break;
    if (b + b->s.units == p->s.next) {
        b->s.units += p->s.next->s.units;
        b->s.next = p->s.next->s.next;
    } else
        b->s.next = p->s.next;
    if (p + p->s.units == b) {
        p->s.units += b->s.units;
        p->s.next = b->s.next;
    } else
        p->s.next = b;
    freep = p;
}

void *calloc(size_t n, size_t size)
{
    void *p = malloc(n * size);
    if (p)
        memset(p, 0, n * size);
    return p;
}

void *realloc(void *ap, size_t n)
{
    void *q;
    size_t have;
    if (!ap)
        return malloc(n);
    have = (((Header *)ap - 1)->s.units - 1) * sizeof(Header);
    if (n <= have)
        return ap;
    if ((q = malloc(n)) != 0) {
        memcpy(q, ap, have);
        free(ap);
    }
    return q;
}

/* ------------------------------------------------------------------------------------------ */
/* stdio                                                                                        */

#define F_READ  1
#define F_WRITE 2
#define F_EOF   4
#define F_ERR   8
#define F_CON   16

struct _file {
    int flags;
    long fd;                    /* the DOS handle; unused for the console */
    int pos, len;               /* reading: next byte and bytes held; writing: bytes held */
    int ungot;                  /* one character pushed back by ungetc, or EOF */
    unsigned char buf[BUFSIZ];
};

static FILE files[FOPEN_MAX];
static FILE con_in  = { F_READ | F_CON, 0, 0, 0, EOF };
static FILE con_out = { F_WRITE | F_CON, 0, 0, 0, EOF };
static FILE con_err = { F_WRITE | F_CON, 0, 0, 0, EOF };
FILE *stdin = &con_in, *stdout = &con_out, *stderr = &con_err;

/* The DOS has no current directory and FatFs is built without relative paths, so "./" and doubled
 * slashes -- which Unix-minded code produces freely -- are taken out before a name reaches it. */
static void normalise(const char *in, char *out, int size)
{
    char *o = out, *end = out + size - 1;
    while (*in && o < end) {
        if (in[0] == '.' && in[1] == '/' && (o == out || o[-1] == '/')) { in += 2; continue; }
        if (in[0] == '/' && o > out && o[-1] == '/') { in++; continue; }
        *o++ = *in++;
    }
    *o = 0;
}

int errno;

/* The DOS's errors as Linux numbers them. */
static long fail(long dos_error)
{
    static const signed char map[] = { 0, EINVAL, EBADF, EIO, ENOENT, EEXIST, EACCES, ENOSPC, EMFILE };
    errno = -dos_error > 0 && -dos_error < (long)sizeof map ? map[-dos_error] : EIO;
    return -1;
}

/* Open into a given FILE: fopen picks a free one, freopen reuses its own. A 'b' anywhere in the
 * mode is ignored -- "rb", and "bw" as the Atari wrote it -- since files are never translated. */
static FILE *fopen_into(FILE *f, const char *path, const char *mode)
{
    long m, h;
    int fl;
    char p[160];

    while (*mode == 'b')
        mode++;
    if (strchr(mode, '+'))
        return NULL;
    switch (mode[0]) {
    case 'r': m = DOS_O_READ;                 fl = F_READ;  break;
    case 'w': m = DOS_O_CREATE | DOS_O_TRUNC;  fl = F_WRITE; break;
    case 'a': m = DOS_O_CREATE | DOS_O_APPEND; fl = F_WRITE; break;
    default:  return NULL;
    }
    normalise(path, p, sizeof p);
    h = dos_call(DOS_OPEN, m, p, 0);
    if (h < 0) {
        fail(h);
        return NULL;
    }
    f->flags = fl;
    f->fd = h;
    f->pos = f->len = 0;
    f->ungot = EOF;
    return f;
}

FILE *fopen(const char *path, const char *mode)
{
    FILE *f;
    for (f = files; f < files + FOPEN_MAX && f->flags; f++)
        ;
    if (f == files + FOPEN_MAX) {
        errno = EMFILE;
        return NULL;
    }
    return fopen_into(f, path, mode);
}

static int flushbuf(FILE *f)
{
    long n;
    if (!(f->flags & F_WRITE) || (f->flags & F_CON) || !f->len)
        return 0;
    n = dos_call(DOS_WRITE, f->fd, f->buf, f->len);
    if (n != f->len) {
        f->flags |= F_ERR;
        f->len = 0;
        return EOF;
    }
    f->len = 0;
    return 0;
}

int fflush(FILE *f)
{
    int r = 0;
    if (f)
        return flushbuf(f);
    for (f = files; f < files + FOPEN_MAX; f++)
        if (f->flags && flushbuf(f) == EOF)
            r = EOF;
    return r;
}

int fclose(FILE *f)
{
    int r;
    if (!f || !f->flags)
        return EOF;
    if (f->flags & F_CON)
        return 0;
    r = flushbuf(f);
    if (dos_call(DOS_CLOSE, f->fd, 0, 0) < 0)
        r = EOF;
    f->flags = 0;
    return r;
}

/* Reopen a stream on a file: how an old program sends stdout to its output file. The console
 * FILEs become ordinary ones, and exit() closes them as it closes the rest. */
FILE *freopen(const char *path, const char *mode, FILE *f)
{
    if (!f)
        return NULL;
    if (f->flags && !(f->flags & F_CON))
        fclose(f);
    f->flags = 0;
    return fopen_into(f, path, mode);
}

void setbuf(FILE *f, char *buf) { (void)f; (void)buf; }

static int con_getc(void)
{
    int c = (int)(dos_call(DOS_GETC, 0, 0, 0) & 0xFF);
    if (c == 4 || c == 26)                      /* ^D or ^Z */
        return EOF;
    if (c == '\r')
        c = '\n';
    if (c == '\n')
        dos_call(DOS_PUTC, '\r', 0, 0);
    dos_call(DOS_PUTC, c, 0, 0);
    return c;
}

int fgetc(FILE *f)
{
    int c;
    if (!(f->flags & F_READ))
        return EOF;
    if (f->ungot != EOF) {
        c = f->ungot;
        f->ungot = EOF;
        return c;
    }
    if (f->flags & F_CON)
        return con_getc();
    if (f->pos >= f->len) {
        long n;
        if (f->flags & (F_EOF | F_ERR))
            return EOF;
        n = dos_call(DOS_READ, f->fd, f->buf, BUFSIZ);
        if (n <= 0) {
            f->flags |= n < 0 ? F_ERR : F_EOF;
            return EOF;
        }
        f->pos = 0;
        f->len = (int)n;
    }
    return f->buf[f->pos++];
}
int getc(FILE *f) { return fgetc(f); }
int getchar(void) { return fgetc(stdin); }
int ungetc(int c, FILE *f)
{
    if (c == EOF || f->ungot != EOF)
        return EOF;
    f->ungot = c & 0xFF;
    f->flags &= ~F_EOF;
    return c & 0xFF;
}

char *fgets(char *s, int n, FILE *f)
{
    char *p = s;
    int c = 0;
    while (n > 1 && (c = fgetc(f)) != EOF) {
        *p++ = (char)c;
        n--;
        if (c == '\n')
            break;
    }
    if (p == s)
        return NULL;
    *p = 0;
    return s;
}

int fputc(int c, FILE *f)
{
    if (!(f->flags & F_WRITE))
        return EOF;
    c &= 0xFF;
    if (f->flags & F_CON) {
        if (c == '\n')
            dos_call(DOS_PUTC, '\r', 0, 0);
        dos_call(DOS_PUTC, c, 0, 0);
        return c;
    }
    if (f->len >= BUFSIZ && flushbuf(f) == EOF)
        return EOF;
    f->buf[f->len++] = (unsigned char)c;
    return c;
}
int putc(int c, FILE *f) { return fputc(c, f); }
int putchar(int c) { return fputc(c, stdout); }
int fputs(const char *s, FILE *f)
{
    while (*s)
        if (fputc(*s++, f) == EOF)
            return EOF;
    return 0;
}
int puts(const char *s) { return fputs(s, stdout) == EOF ? EOF : fputc('\n', stdout); }

size_t fread(void *p, size_t size, size_t n, FILE *f)
{
    unsigned char *d = p;
    size_t i, total = size * n;
    for (i = 0; i < total; i++) {
        int c = fgetc(f);
        if (c == EOF)
            break;
        d[i] = (unsigned char)c;
    }
    return size ? i / size : 0;
}
size_t fwrite(const void *p, size_t size, size_t n, FILE *f)
{
    const unsigned char *s = p;
    size_t i, total = size * n;
    for (i = 0; i < total; i++)
        if (fputc(s[i], f) == EOF)
            break;
    return size ? i / size : 0;
}
int feof(FILE *f)   { return (f->flags & F_EOF) != 0; }
int ferror(FILE *f) { return (f->flags & F_ERR) != 0; }

int remove(const char *path)
{
    char p[160];
    normalise(path, p, sizeof p);
    return dos_call(DOS_DELETE, 0, p, 0) < 0 ? -1 : 0;
}
int rename(const char *from, const char *to)
{
    char a[160], b[160];
    normalise(from, a, sizeof a);
    normalise(to, b, sizeof b);
    return dos_call(DOS_RENAME, (long)b, a, 0) < 0 ? -1 : 0;
}

int isatty(int fd) { return fd >= 0 && fd <= 2; }

/* Unix file descriptors, for code that uses them instead of stdio: 0, 1 and 2 are the console, and
 * FD0 up are the DOS's handles. DOS_SEEK measures only from the start and the DOS will not say
 * where a handle is, so each descriptor's position is kept here. */
#define FD0 3
static long fdpos[DOS_NFILES];

static int handle(int fd)
{
    if (fd < FD0 || fd >= FD0 + DOS_NFILES) {
        errno = EBADF;
        return -1;
    }
    return fd - FD0;
}

int open(const char *path, int flags, ...)
{
    long m = 0, h;
    char p[160];

    if ((flags & 3) != O_RDONLY) m |= DOS_O_WRITE;
    if (flags & O_CREAT)         m |= DOS_O_CREATE;
    if (flags & O_TRUNC)         m |= DOS_O_TRUNC;
    if (flags & O_APPEND)        m |= DOS_O_APPEND;
    normalise(path, p, sizeof p);
    h = dos_call(DOS_OPEN, m, p, 0);
    if (h < 0)
        return (int)fail(h);
    fdpos[h] = flags & O_APPEND ? dos_call(DOS_SIZE, h, 0, 0) : 0;
    return (int)h + FD0;
}

int creat(const char *path, int mode)
{
    (void)mode;
    return open(path, O_WRONLY | O_CREAT | O_TRUNC);
}

long read(int fd, void *buf, unsigned long n)
{
    char *p = buf;
    long r;
    int h, c;

    if (fd == 0) {                       /* a line at most, as a terminal gives it */
        for (r = 0; r < (long)n; ) {
            if ((c = fgetc(stdin)) == EOF)
                break;
            p[r++] = (char)c;
            if (c == '\n')
                break;
        }
        return r;
    }
    if ((h = handle(fd)) < 0)
        return -1;
    r = dos_call(DOS_READ, h, buf, (long)n);
    if (r < 0)
        return fail(r);
    fdpos[h] += r;
    return r;
}

long write(int fd, const void *buf, unsigned long n)
{
    const char *p = buf;
    unsigned long i;
    long r;
    int h;

    if (fd == 1 || fd == 2) {
        for (i = 0; i < n; i++)
            fputc(p[i], fd == 1 ? stdout : stderr);
        return (long)n;
    }
    if ((h = handle(fd)) < 0)
        return -1;
    r = dos_call(DOS_WRITE, h, buf, (long)n);
    if (r < 0)
        return fail(r);
    fdpos[h] += r;
    return r;
}

long lseek(int fd, long off, int whence)
{
    long r;
    int h;

    if ((h = handle(fd)) < 0)
        return -1;
    if (whence == SEEK_CUR)
        off += fdpos[h];
    else if (whence == SEEK_END) {
        if ((r = dos_call(DOS_SIZE, h, 0, 0)) < 0)
            return fail(r);
        off += r;
    }
    if (off < 0) {
        errno = EINVAL;
        return -1;
    }
    if ((r = dos_call(DOS_SEEK, h, 0, off)) < 0)
        return fail(r);
    return fdpos[h] = r;
}

int close(int fd)
{
    long r;
    int h;

    if (fd >= 0 && fd < FD0)
        return 0;
    if ((h = handle(fd)) < 0)
        return -1;
    r = dos_call(DOS_CLOSE, h, 0, 0);
    return r < 0 ? (int)fail(r) : 0;
}

int unlink(const char *path) { return remove(path); }
/* dLibs, the Atari C library Sozobon used, had these for counts that might not fit an int. */
long lread(int fd, void *buf, long n)        { return read(fd, buf, (unsigned long)n); }
long lwrite(int fd, const void *buf, long n) { return write(fd, buf, (unsigned long)n); }
int getpid(void) { return 1; }
void bcopy(const void *from, void *to, size_t n) { memmove(to, from, n); }
char *getenv(const char *name) { (void)name; return NULL; }

/* ------------------------------------------------------------------------------------------ */
/* printf: %d %i %u %o %x %X %c %s %p %%, with - 0 + space # flags, width, precision and *.     */
/* int and long are both 32 bits here, so l and h are accepted and ignored.                     */

typedef struct { FILE *f; char *s; int n; } Sink;

static void out(Sink *k, int c)
{
    if (k->s) *k->s++ = (char)c;
    else      fputc(c, k->f);
    k->n++;
}

static void pad(Sink *k, int c, int n) { while (n-- > 0) out(k, c); }

static int vformat(Sink *k, const char *fmt, va_list ap)
{
    for (; *fmt; fmt++) {
        int left = 0, zero = 0, plus = 0, space = 0, alt = 0, width = 0, prec = -1;
        unsigned long u;
        unsigned base;
        int neg = 0, ndig, len, zeros, total;
        char tmp[12], *d;
        const char *s, *prefix = "";

        if (*fmt != '%') { out(k, *fmt); continue; }
        for (fmt++;; fmt++) {
            if      (*fmt == '-') left = 1;
            else if (*fmt == '0') zero = 1;
            else if (*fmt == '+') plus = 1;
            else if (*fmt == ' ') space = 1;
            else if (*fmt == '#') alt = 1;
            else break;
        }
        if (*fmt == '*') {
            width = va_arg(ap, int);
            if (width < 0) { left = 1; width = -width; }
            fmt++;
        } else
            while (*fmt >= '0' && *fmt <= '9') width = width * 10 + (*fmt++ - '0');
        if (*fmt == '.') {
            fmt++;
            prec = 0;
            if (*fmt == '*') { prec = va_arg(ap, int); fmt++; }
            else while (*fmt >= '0' && *fmt <= '9') prec = prec * 10 + (*fmt++ - '0');
        }
        while (*fmt == 'l' || *fmt == 'h')
            fmt++;
        switch (*fmt) {
        case 0:
            return k->n;
        case 'c':
            tmp[0] = (char)va_arg(ap, int);
            s = tmp;
            len = 1;
            goto text;
        case 's':
            s = va_arg(ap, const char *);
            if (!s) s = "(null)";
            for (len = 0; s[len] && (prec < 0 || len < prec); len++)
                ;
        text:
            if (!left) pad(k, ' ', width - len);
            for (ndig = len; ndig > 0; ndig--) out(k, *s++);
            if (left) pad(k, ' ', width - len);
            continue;
        case 'd': case 'i': {
            long v = va_arg(ap, long);
            if (v < 0) { neg = 1; u = 0UL - (unsigned long)v; } else u = (unsigned long)v;
            base = 10;
            break;
        }
        case 'u': u = va_arg(ap, unsigned long); base = 10; break;
        case 'o': u = va_arg(ap, unsigned long); base = 8;  if (alt) prefix = "0"; break;
        case 'p': u = (unsigned long)va_arg(ap, void *); base = 16; prefix = "0x"; break;
        case 'x': case 'X':
            u = va_arg(ap, unsigned long); base = 16;
            if (alt && u) prefix = *fmt == 'x' ? "0x" : "0X";
            break;
        default:
            out(k, *fmt);
            continue;
        }
        d = tmp + sizeof tmp;
        do {
            unsigned dig = (unsigned)(u % base);
            *--d = (char)(dig < 10 ? '0' + dig : (*fmt == 'X' ? 'A' : 'a') + dig - 10);
            u /= base;
        } while (u);
        ndig = (int)(tmp + sizeof tmp - d);
        if (prec == 0 && ndig == 1 && *d == '0')
            ndig = 0;
        zeros = prec > ndig ? prec - ndig : 0;
        total = (neg || plus || space) + (int)strlen(prefix) + zeros + ndig;
        if (zero && !left && prec < 0 && width > total) {
            zeros += width - total;
            total = width;
        }
        if (!left) pad(k, ' ', width - total);
        if (neg)        out(k, '-');
        else if (plus)  out(k, '+');
        else if (space) out(k, ' ');
        while (*prefix) out(k, *prefix++);
        pad(k, '0', zeros);
        while (ndig--) out(k, *d++);
        if (left) pad(k, ' ', width - total);
    }
    return k->n;
}

int vfprintf(FILE *f, const char *fmt, va_list ap) { Sink k = { f, 0, 0 }; return vformat(&k, fmt, ap); }
int vprintf(const char *fmt, va_list ap) { return vfprintf(stdout, fmt, ap); }
int vsprintf(char *s, const char *fmt, va_list ap)
{
    Sink k = { 0, s, 0 };
    int n = vformat(&k, fmt, ap);
    *k.s = 0;
    return n;
}
int printf(const char *fmt, ...)
{ va_list ap; int n; va_start(ap, fmt); n = vfprintf(stdout, fmt, ap); va_end(ap); return n; }
int fprintf(FILE *f, const char *fmt, ...)
{ va_list ap; int n; va_start(ap, fmt); n = vfprintf(f, fmt, ap); va_end(ap); return n; }
int sprintf(char *s, const char *fmt, ...)
{ va_list ap; int n; va_start(ap, fmt); n = vsprintf(s, fmt, ap); va_end(ap); return n; }

/* ------------------------------------------------------------------------------------------ */
/* scanf                                                                                        */

/* Enough of scanf for the old programs here, which read words and numbers: white space, literal
 * characters, and %c, %s, %d, %u, %o and %x with an optional width and l or h. */
struct src { FILE *f; const char *s; };

static int sget(struct src *in)
{
    if (in->f)
        return fgetc(in->f);
    return *in->s ? (unsigned char)*in->s++ : EOF;
}

static void sunget(int c, struct src *in)
{
    if (c == EOF)
        return;
    if (in->f)
        ungetc(c, in->f);
    else
        in->s--;
}

static int vscan(struct src *in, const char *fmt, va_list ap)
{
    int n = 0, c, width, lng, base, neg, digits;
    unsigned long v;
    char *p;

    for (; *fmt; fmt++) {
        if (isspace((unsigned char)*fmt)) {
            do c = sget(in); while (isspace(c));
            sunget(c, in);
            continue;
        }
        if (*fmt != '%' || fmt[1] == '%') {
            if (*fmt == '%')
                fmt++;
            if ((c = sget(in)) != (unsigned char)*fmt) {
                sunget(c, in);
                return c == EOF && !n ? EOF : n;
            }
            continue;
        }
        fmt++;
        for (width = 0; *fmt >= '0' && *fmt <= '9'; fmt++)
            width = width * 10 + (*fmt - '0');
        lng = *fmt == 'l';
        if (*fmt == 'l' || *fmt == 'h')
            fmt++;
        c = sget(in);
        if (*fmt != 'c')
            while (isspace(c))
                c = sget(in);
        if (c == EOF)
            return n ? n : EOF;
        switch (*fmt) {
        case 'c':
            *va_arg(ap, char *) = (char)c;
            n++;
            break;
        case 's':
            p = va_arg(ap, char *);
            if (!width)
                width = 0x7FFF;
            for (;;) {
                *p++ = (char)c;
                if (--width == 0)
                    break;
                c = sget(in);
                if (c == EOF || isspace(c)) {
                    sunget(c, in);
                    break;
                }
            }
            *p = 0;
            n++;
            break;
        case 'd': case 'u': case 'o': case 'x':
            base = *fmt == 'x' ? 16 : *fmt == 'o' ? 8 : 10;
            neg = 0;
            if (!width)
                width = 0x7FFF;
            if ((c == '-' || c == '+') && *fmt == 'd') {
                neg = c == '-';
                c = sget(in);
                width--;
            }
            for (v = 0, digits = 0; width > 0; width--, digits++) {
                int d = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10
                      : c >= 'A' && c <= 'F' ? c - 'A' + 10 : 99;
                if (d >= base)
                    break;
                v = v * base + d;
                c = sget(in);
            }
            sunget(c, in);
            if (!digits)
                return n;
            if (neg)
                v = -v;
            if (lng)
                *va_arg(ap, long *) = (long)v;
            else
                *va_arg(ap, int *) = (int)v;
            n++;
            break;
        default:
            return n;
        }
    }
    return n;
}

int fscanf(FILE *f, const char *fmt, ...)
{
    struct src in = { f, 0 };
    va_list ap;
    int n;
    va_start(ap, fmt);
    n = vscan(&in, fmt, ap);
    va_end(ap);
    return n;
}

int sscanf(const char *s, const char *fmt, ...)
{
    struct src in = { 0, s };
    va_list ap;
    int n;
    va_start(ap, fmt);
    n = vscan(&in, fmt, ap);
    va_end(ap);
    return n;
}

/* ------------------------------------------------------------------------------------------ */
/* start and exit                                                                               */

#define MAXARGS 32
static char argbuf[256];
static char *argv_[MAXARGS + 1];

/* The DOS hands over everything after the program's name as one string. Split it as the shell
 * does, double quotes grouping words. There is no program name to give argv[0]. */
void __libc_start(void)
{
    const char *a = (const char *)dos_call(DOS_ARGS, 0, 0, 0);
    char *p = argbuf, *end = argbuf + sizeof argbuf - 1;
    int argc = 1;

    argv_[0] = "prog";
    while (*a) {
        while (*a == ' ') a++;
        if (!*a || argc >= MAXARGS) break;
        argv_[argc++] = p;
        if (*a == '"') {
            a++;
            while (*a && *a != '"' && p < end) *p++ = *a++;
            if (*a == '"') a++;
        } else
            while (*a && *a != ' ' && p < end) *p++ = *a++;
        if (p < end) *p++ = 0;
    }
    *p = 0;
    argv_[argc] = 0;
    exit(main(argc, argv_));
}

void exit(int code)
{
    FILE *f;
    unsigned long *w = (unsigned long *)__stack_limit;

    for (f = files; f < files + FOPEN_MAX; f++)
        if (f->flags)
            fclose(f);
    if (!(stdout->flags & F_CON)) fclose(stdout);   /* freopen'd onto a file */
    if (!(stderr->flags & F_CON)) fclose(stderr);
    if (!(stdin->flags & F_CON))  fclose(stdin);
    while ((char *)w < __stack_top && *w == 0x5AA55AA5UL)
        w++;
    if (libc_report_memory)
        printf("[exit %d: heap %lu of %lu bytes, stack %lu of %lu]\n", code,
               (unsigned long)((brk_ ? brk_ : __heap_start) - __heap_start),
               (unsigned long)(__heap_end - __heap_start),
               (unsigned long)(__stack_top - (char *)w),
               (unsigned long)(__stack_top - __stack_limit));
    dos_call(DOS_EXIT, code, 0, 0);
    for (;;)
        ;
}
