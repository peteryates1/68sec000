#ifndef _SETJMP_H
#define _SETJMP_H
/* The return address, then %d2-%d7 and %a2-%a7: what a C function must find unchanged. setjmp.S. */
typedef long jmp_buf[13];
int  setjmp(jmp_buf env);
void longjmp(jmp_buf env, int val) __attribute__((noreturn));
#endif
