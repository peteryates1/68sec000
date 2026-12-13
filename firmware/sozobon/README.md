# Sozobon C 2.0

The Sozobon C compiler: `hcc` (the compiler), `top` (the optimiser), `jas` (the assembler), `ld`
(the linker), and `cc`, `ar`, `nm`, `size` and `make`. A K&R C system written for the Atari ST by
Johann Ruegg, Tony Andrews and Joe Treat, released as freeware by Sozobon, Limited in 1991.

## Where this came from

Every file here except this one was first committed verbatim from Jason Stevens' 2016 git import of
the original archives, <https://git.code.sf.net/p/sozobon/code>:

- the sources are commit `c0735e7`, "Initial import from scsrc20.lzh", from
  <http://umich.edu/~archive/atari/Languages/Sozo2/>;
- `scdoc/` is commit `d7dd52a`, the documentation from `scdoc20.lzh`. `scdoc/sozobon.doc` is the
  user reference.

Stevens' later changes, for building on MinGW, are not included.

## Licence

From the head of every source file:

> Permission is granted to anyone to use this software for any purpose on any computer system,
> and to redistribute it freely, with the following restrictions:
> 1) No charge may be made other than reasonable charges for reproduction.
> 2) Modified versions must be clearly marked as such.
> 3) The authors are not responsible for any harmful consequences of using this software, even if
>    they result from defects in it.

Every file changed for this board carries a note saying so at the top, and the change itself is
commented where it is made. Git history has the exact difference from the original.

## Changed for the board

| file | change | why |
|---|---|---|
| `hcc/nodes.h` | a floating-point constant is kept in a node as a 4-byte `float`, not a `double` | the node's two views overlay each other, laid out for a 4-byte double; with GCC's 8-byte one a constant was corrupted when the view changed |
| `hcc/main.c` | `optnl()` declared static before its first use | GCC rejects a static definition after an implicit declaration |
| `hcc/p2.c` | `newfcon` given the flags argument two callers left out; `<=` and `>=` folded the right way round | folding two float constants, `2.75 * 4.0`, crashed: the stray flags sent the folded leaf to `b_assoc`. And `2.0 <= 3.0` folded to 0 |
| `hcc/pre.c` | the default include directory is `/usr/include` | it was the author's own, `/home/hans/sozobon/include` |
| `top/io.c`, `top/peep1.c`, `top/reg.c` | static functions declared at file scope before use | the same, and a static declaration inside a block, which GCC also rejects |
| `top/sym.c` | `getsym` finds a label through a hash table | it searched the whole list, and the register analysis calls it for every entry of a switch table at every step: 5.7 million `strcmp`s for the library's `_doscan`, eight minutes on the board. The output is the same |
| `jas/scan.c` | `yylex` frees the two copies of a word it scanned when the word is a directive or a mnemonic | they leaked, two blocks a statement: `hcclib`'s 100KB test took 580KB of heap, more than a program has on the board, and now takes 250KB. The output is the same |
| `tools/ar.c` | `/` separates a path's directories | it was the Atari's `\`, so a member went in under its whole path, cut to 14 characters |

## Added for the board

Not part of Sozobon:

- `compat.h`, forced into every file: K&R declarations of the library functions the sources call
  without declaring, which GCC 14 rejects.
- `include/ar.h`: the Atari's `<ar.h>`, which `ld` includes when built natively, rebuilt from
  `ld/crossar.h`.
- `tests/`: what the `ported` suite in `tools/runtests.py` compiles on the board, and in
  `tests/expected/` what 32-bit host builds of the same tools made of it. `sbt sozobonRef` makes
  those host builds and checks the files, without the board; `sbt updateSozobonRef` rewrites them
  after a change to a tool that is meant to change its output.

The build is the `portedApps` task in `build.sbt`, with GCC on `firmware/libc`. Its flags matter:
signed `char`, as on the Atari, and four that stop GCC exploiting undefined behaviour 1991
compilers never did -- without `-fno-aggressive-loop-optimizations`, `jas` hangs on any
eight-character symbol name (see "Sozobon C on the board" in `docs/board-notes.md`).
