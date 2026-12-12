/* stdio for programs ported to the 68sec000 DOS. Deliberately only what C89 stdio.h declares, so
 * that old code which declares malloc() and friends itself does not collide with it. */
#ifndef _STDIO_H
#define _STDIO_H

#include <stdarg.h>

#ifndef NULL
#define NULL ((void *)0)
#endif
#define EOF      (-1)
#define BUFSIZ   512
#define FOPEN_MAX 8

typedef unsigned long size_t;
typedef struct _file FILE;

extern FILE *stdin, *stdout, *stderr;

FILE *fopen(const char *path, const char *mode);
FILE *freopen(const char *path, const char *mode, FILE *f);
int   fclose(FILE *f);
int   fflush(FILE *f);
void  setbuf(FILE *f, char *buf);
int   fgetc(FILE *f);
int   getc(FILE *f);
int   getchar(void);
int   ungetc(int c, FILE *f);
char *fgets(char *s, int n, FILE *f);
int   fputc(int c, FILE *f);
int   putc(int c, FILE *f);
int   putchar(int c);
int   fputs(const char *s, FILE *f);
int   puts(const char *s);
size_t fread(void *p, size_t size, size_t n, FILE *f);
size_t fwrite(const void *p, size_t size, size_t n, FILE *f);
int   remove(const char *path);
int   rename(const char *from, const char *to);
int   feof(FILE *f);
int   ferror(FILE *f);
int   printf(const char *fmt, ...);
int   fprintf(FILE *f, const char *fmt, ...);
int   sprintf(char *s, const char *fmt, ...);
int   vprintf(const char *fmt, va_list ap);
int   vfprintf(FILE *f, const char *fmt, va_list ap);
int   vsprintf(char *s, const char *fmt, va_list ap);
int   fscanf(FILE *f, const char *fmt, ...);
int   sscanf(const char *s, const char *fmt, ...);

#endif
