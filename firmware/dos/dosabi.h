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
#define DOS_OPEN    4   /* a0   = path, d1 = mode (DOS_O_*) -> d0 = handle               */
#define DOS_READ    5   /* d1   = handle, a0 = buffer, d2 = count -> d0 = bytes read      */
#define DOS_CLOSE   6   /* d1   = handle                  -> d0 = 0                       */
#define DOS_SIZE    7   /* d1   = handle                  -> d0 = size in bytes           */
#define DOS_ARGS    8   /*      -> d0 = a0 = the argument string, so C can use the return  */
#define DOS_WRITE   9   /* d1   = handle, a0 = buffer, d2 = count -> d0 = bytes written   */
#define DOS_SEEK    10  /* d1   = handle, d2 = offset from the start -> d0 = new position */
#define DOS_DELETE  11  /* a0   = path: a file, or an empty directory -> d0 = 0           */
#define DOS_RENAME  12  /* a0   = old path, d1 = new path (a pointer) -> d0 = 0           */
#define DOS_MKDIR   13  /* a0   = path                    -> d0 = 0                       */
#define DOS_NCALLS  14

/* Every call returns a negative DOS_E* on failure. */

/* DOS_OPEN modes, ORed together. 0 is read-only, which is what every program written before the
 * DOS could write already passes. Any mode but 0 makes the handle writable as well as readable.
 *   DOS_O_WRITE   the file must exist; the position starts at 0 and nothing is cut
 *   DOS_O_CREATE  create the file if it is missing
 *   DOS_O_TRUNC   empty the file on open
 *   DOS_O_APPEND  start at the end
 * A file open for writing cannot be opened again, or deleted or renamed, until it is closed
 * (DOS_EACCES). Seeking past the end of a writable file extends it; of a read-only one, stops at
 * the end. Writes reach the card when the handle is closed -- and the DOS closes whatever a
 * program leaves open when it returns. */
#define DOS_O_READ    0
#define DOS_O_WRITE   1
#define DOS_O_CREATE  2
#define DOS_O_TRUNC   4
#define DOS_O_APPEND  8

#define DOS_NFILES  4   /* files a program may have open at once; one more gives DOS_EMFILE */

#define DOS_EBADCALL   (-1L)  /* no such function, or a bad argument (a negative count)   */
#define DOS_EBADHANDLE (-2L)  /* not an open handle                                       */
#define DOS_EIO        (-3L)  /* the card or the filesystem failed                        */
#define DOS_ENOENT     (-4L)  /* no such file or directory, or not a valid name           */
#define DOS_EEXIST     (-5L)  /* it already exists                                        */
#define DOS_EACCES     (-6L)  /* not allowed: a read-only handle, a file in use, a        */
                              /* directory that is not empty -- or no room to create it   */
#define DOS_ENOSPC     (-7L)  /* the card is full: nothing could be written               */
#define DOS_EMFILE     (-8L)  /* all DOS_NFILES handles are in use                        */

/* Where the shell loads a program to run it, and where programs must therefore link. A fixed address rather
 * than a relocation table: see the README. */
#define DOS_PROG_BASE 0x120000UL
#define DOS_PROG_MAX  0x040000UL   /* 256KB, and $160000 is still well below the DOS's stack */

#endif
