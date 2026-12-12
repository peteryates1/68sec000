# Software floating point, from GCC

`lb1sf68.S` and `fpgnulib.c` are GCC's own m68k software floating point, unchanged, from
`libgcc/config/m68k/` in GCC's sources (the gcc-mirror repository on GitHub, December 2026).
`libcRuntime` in `build.sbt` builds them for a plain 68000, one `L_` section of `lb1sf68.S` at a
time, into `libsoftfp.a`. Debian's `libgcc` for m68k has the same routines, but built for the
68020: `bsr.l`, and FPU instructions in the conversions, which `tools/check68000.py` rejects.

Licences, from the files themselves: `lb1sf68.S` is GPL version 3 or later with the GCC Runtime
Library Exception 3.1, which allows it to be linked into any program; `fpgnulib.c` (Pipeline
Associates, 1991) may be used for anything, provided its notice stays intact.
