/* The 68sec000 DOS system call interface, shared verbatim between the DOS and its programs.
 *
 * TRAP #1, function number in %d0.w. Arguments in %d1, %d2 and %a0; result in %d0, negative for
 * an error. Every other register is preserved across the call.
 *
 * TRAP #1 is the vector CP/M-68K's BDOS used, and the reason this can exist at all is that the
 * vector table now lives in RAM -- see the remap note in the README. The DOS installs its
 * handler at $100084 and owns the call from then on.
 */
#ifndef DOSABI_H
#define DOSABI_H

#define DOS_PUTC    0   /* d1.b = character                                              */
#define DOS_PUTS    1   /* a0   = NUL-terminated string                                  */
#define DOS_GETC    2   /*      -> d0.b, blocking                                        */
#define DOS_GETS    3   /* a0   = buffer, d1 = size       -> d0 = length                  */
#define DOS_OPEN    4   /* a0   = path                    -> d0 = handle, or -1           */
#define DOS_READ    5   /* d1   = handle, a0 = buffer, d2 = count -> d0 = bytes, or -1    */
#define DOS_CLOSE   6   /* d1   = handle                  -> d0 = 0                       */
#define DOS_SIZE    7   /* d1   = handle                  -> d0 = size in bytes           */
#define DOS_ARGS    8   /*      -> d0 = a0 = the argument string, so C can use the return  */
#define DOS_READ_RAW 9  /* d1 = handle, a0 = buffer, d2 = count -> d0 = bytes, or -1    */
                        /* Diagnostic twin of DOS_READ that hands FatFs the CALLER's      */
                        /* pointer instead of staging, and narrates what f_read did. Here  */
                        /* so both paths exist in ONE binary: the bug moves with layout,   */
                        /* so comparing two builds compares two layouts as well, which is  */
                        /* how this hunt went wrong before.                                */
#define DOS_NCALLS  10

#define DOS_EBADCALL  (-1L)
#define DOS_EBADHANDLE (-2L)
#define DOS_EIO       (-3L)

/* Where `run` loads a program, and where programs must therefore link. A fixed address rather
 * than a relocation table: see the README. */
#define DOS_PROG_BASE 0x120000UL
#define DOS_PROG_MAX  0x040000UL   /* 256KB, and $160000 is still well below the DOS's stack */

#endif
