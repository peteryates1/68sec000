#ifndef _STDLIB_H
#define _STDLIB_H
typedef unsigned long size_t;
#ifndef NULL
#define NULL ((void *)0)
#endif
void *malloc(size_t n);
void *calloc(size_t n, size_t size);
void *realloc(void *p, size_t n);
void  free(void *p);
void  exit(int code) __attribute__((noreturn));
char *getenv(const char *name);
int   atoi(const char *s);
long  atol(const char *s);
int   abs(int v);
#endif
