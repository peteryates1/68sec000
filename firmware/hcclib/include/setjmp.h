/* setjmp.h, for the programs hcc compiles: the return address, d3-d7, a3-a6 and the stack
 * pointer. Register variables come back with the values they had at the setjmp. */
#ifndef _SETJMP_H
#define _SETJMP_H
typedef long jmp_buf[11];
#endif
