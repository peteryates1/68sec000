# The C library for hcc's programs

`firmware/hcclib` is the library for programs that Sozobon's `hcc` compiles, on the board or off
it. (`firmware/libc` is a different library, for programs GCC cross-compiles.) It is K&R C and
68000 assembly, built by `hcc`, `top`, `jas` and `ar` themselves: on the board by
`tools/hcclib.py`, and by the `hcclib` suite of `tools/runtests.py`, which then runs its tests.

## What a program can assume

- **`int` is 16 bits; `long` and pointers are 32.** That is how Sozobon was made, after Atari's
  Alcyon compiler. A 32-bit `int` is a compile-time switch in `hcc`, but that branch was never
  finished: its calls push some arguments in 2 bytes, its `switch` compares 16 bits, and it has no
  2-byte `unsigned short`.
- **There are no prototypes,** so every argument goes as its own type: `char`, `short` and `int`
  as 2 bytes, `long`, pointers and floats as 4. A function that takes a `long` must be given one
  (`fseek(f, 0L, 0)`), and one returning a pointer must be declared, or its result is taken as an
  `int` and cut to 16 bits. `NULL` is `0L` so that it can be passed where a pointer is expected.
  The headers declare only what returns something other than an `int`, because `hcc` rejects a
  second declaration that disagrees with the first, and K&R code declares freely.
- **`float` and `double` are the same thing:** 4 bytes in Motorola's FFP format, a 24-bit mantissa,
  sign and 7-bit exponent, from about 5.4e-20 to 9.2e18 with 7 digits. Every operation is rounded
  to nearest, ties to even, and so are `printf`'s conversions and `strtod`; past the top of the
  range a result is the largest float, and below the bottom it is zero.
- **Counts are `int` or `unsigned`, as K&R code passes them,** so `malloc`, `read`, `memcpy` and the
  like handle at most 64KB at once. `lmalloc`, `lcalloc`, `lrealloc`, `lread`, `lwrite`, `lmemcpy`,
  `lmemset` and `lsbrk` take a `long`.
- **Files go through the DOS:** four open at once, paths from the root (there is no current
  directory), and `./` and doubled slashes are tidied away. Descriptors 0-2 are the console. A
  stream opened for update goes one way at a time, with `fseek` or `fflush` between.
- **The console is the serial line,** unbuffered on output; input comes a line at a time, with
  echo and backspace. ^D or ^Z at the start of a line is the end of input, and ^C ends the program.
- **`argv[0]` is `"prog"`,** as there is no program name to be had, and `getenv` finds nothing.
  The arguments are split as the shell splits them: words, or a "quoted phrase".

## What is in it

| | |
|---|---|
| `crt0.s` | startup: the heap and stack from the basepage, then `_main` |
| `main.c` | `_main` (arguments, then `main`, then `exit`), `exit`, `_exit`, `atexit`, `errno` |
| `io.c` | `open` `creat` `read` `write` `lseek` `close` `unlink` `remove` `rename` `mkdir` `isatty`, the console |
| `stdio.c` | streams: `fopen` `fdopen` `freopen` `fclose` `fflush` `getc` `putc` `ungetc` `fgets` `gets` `fputs` `puts` `fread` `fwrite` `fseek` `ftell` `rewind` |
| `printf.c` | `printf` `fprintf` `sprintf` and the `v` forms |
| `fcvt.c` | floats to decimal, exactly, for `printf` |
| `scanf.c` | `scanf` `fscanf` `sscanf` |
| `atof.c` | `strtod` and `atof`, exactly rounded |
| `string.c` | the `str` and `mem` functions, `index`, `rindex`, `bcopy`, `bzero` |
| `ctype.c` | the character table, `toupper`, `tolower` |
| `malloc.c` | `malloc` `free` `calloc` `realloc` `strdup` `sbrk` and the `l` forms |
| `stdlib.c` | `atoi` `atol` `strtol` `strtoul` `abs` `labs` `qsort` `bsearch` `rand` `srand` `getenv` |
| `lmath.s` | long `*`, `/` and `%`, which `hcc` calls by name: `lmul` `ldiv` `lrem` and the unsigned forms |
| `fpmath.s` | floating point, likewise: `fpadd` `fpsub` `fpmul` `fpdiv` `fpneg` `fpcmp` `fpltof` `fpftol` |
| `setjmp.s` | `setjmp` and `longjmp` |
| `dos.s` | `dos()`, the system call |

## Building a program on the board

```
A> hcc prog.c
A> top prog.s prog2.s
A> jas -o prog.o prog2.s
A> ld -o prog /usr/lib/crt0.o prog.o /usr/lib/libc.a
```

`hcc` looks in `/usr/include` for `<...>`; for `"..."` give the directory with `-I`, since there is
no current directory to look in. `crt0.o` must come first, so that the program starts at it. The
shell takes a line of up to 255 characters; `ar` adds to an archive that exists, so a long list
of objects can go in over several `ar rc` lines.

## Tests

`tests/libtest.c` and `tests/ffptest.c` check the library from the inside: long arithmetic, every
`printf` conversion, `strtod`, `scanf`, strings, `ctype`, `malloc`, `setjmp`, `qsort`, files, and
the floating point, the last against results computed exactly by `tests/mkcases.py`, which makes
the tables in `cases.h` and `fpcases.h`.
