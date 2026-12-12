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
