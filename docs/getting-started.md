# Getting started

From a bare board to a C program compiled and run on the board itself. The steps are in order,
and each says what you should see before you go on. The README has the design and the status;
`docs/board-notes.md` has why things are the way they are.

## What you need

**Hardware**

- The board, assembled, with its Waveshare CoreEP4CE6 module (schematic `SCH_MC68SEC000-CoreEP4CE6`).
- Power for the CoreEP4CE6 module. The whole board runs from it; the two USB-C connectors power
  only the UART bridges, so a board with its USB plugged in can look alive while it is off.
- A USB-C cable to **J3**, UART1. J2, UART0, does not enumerate (see `docs/board-notes.md`).
- An Altera USB-Blaster on the module's JTAG header. It is needed to load the FPGA the first time
  and to write its configuration flash; after that the board starts with nothing but power.
- A microSD card, FAT32, partitioned as cards come, with the first partition starting well after
  sector 0 (8192 is usual). The boot image lives in the gap before it. A card formatted as a
  "superfloppy", with no partition table, will not work.

**On the host** -- Linux; this is developed on Debian 13:

| what | for |
|---|---|
| a JDK and sbt (developed with OpenJDK 21 and sbt 1.9.9) | the SpinalHDL, and every task below |
| Quartus Prime Lite with Cyclone IV E support | compiling and loading the FPGA. The build looks in `/opt/altera/18.1/quartus/bin`; set `QUARTUS_BIN`, or pass `-DquartusBin=...` to sbt, for anywhere else |
| `binutils-m68k-linux-gnu` and `gcc-m68k-linux-gnu` | the boot ROM, the DOS and the programs that run under it |
| Python 3 | the tools in `tools/`, which need nothing outside its standard library |
| `picocom` | the board's console |
| `gcc-14-multilib` (optional) | `sbt sozobonRef`. Not `gcc-multilib`: on Debian that one conflicts with `gcc-m68k-linux-gnu` and removes it |

Your user needs to open `/dev/ttyUSB0` (the `dialout` group) and the USB-Blaster, which wants a
udev rule such as

```
SUBSYSTEM=="usb", ATTR{idVendor}=="09fb", ATTR{idProduct}=="6001", MODE="0666"
```

The Python tools open `/dev/ttyUSB0` and no other port, so if another USB serial adapter is
plugged in, make sure UART1 is the one that gets that name. And only one program can talk to the
board at a time: **quit `picocom` (Ctrl-A Ctrl-X) before running any sbt task or tool that
uses the board**, or the two will split its output between them.

## 1. Configure the FPGA

```
git clone https://github.com/peteryates1/68sec000
cd 68sec000
sbt fitM68kGlue          # SpinalHDL -> Verilog -> Quartus, with the boot ROM baked in
sbt programM68kGlue      # load it over JTAG
```

`programM68kGlue` configures the FPGA until it loses power. Open the console:

```
picocom -b 115200 /dev/ttyUSB0
```

and the ROM monitor has already started -- press Enter for its `>` prompt. At power-on it tests the
SRAM first:

```
68SEC000 MONITOR
  ROM, decode, /DTACK and UART1 all working; no stack used yet.
stack memory ok
sram test (address-as-data, 512K)... pass
```

With no boot image on the card yet it says `sd boot: no boot header on sector 0` and stays at
the monitor. `?` lists its commands; `C` brings up the card and says what it is:

```
> C
card-detect pin reads 0
card: high capacity (SDHC/SDXC), block addressed
```

If the console is silent, check the module is switched on before anything else: an unpowered
FPGA leaves the UART idle, exactly like a board with nothing to say, and `jtagconfig` then
reports `JTAG chain broken`.

**Make it permanent.** Quit `picocom` and

```
sbt configFlashM68kGlue  # write the bitstream into the module's EPCS16
```

then switch the module off and on (or run `sbt reloadFromFlash`). From now on the FPGA configures
itself at power-on and the USB-Blaster can stay in the drawer.

## 2. Put the DOS on the card

With the card in its socket and `picocom` closed:

```
sbt installDos           # about 10 seconds
```

This sends the DOS over the serial line and has the monitor write it to the card as the boot
image: a header in sector 0, beside the partition table, which it leaves alone, and the image in
the gap after it. The FAT volume is not touched, and the card still mounts on a PC. From now on
power-on goes on into the DOS:

```
booting from sd... ok
68sec000 DOS
TRAP #1 installed; help lists the commands

A>
```

Try `help`, `ls`, `df` and `free`. The commands take Linux's names -- `cat`, `cp`, `mv`, `rm`,
`mkdir`, `rmdir` -- and there is no current directory: every path starts at the root. `exit`
goes back to the monitor. To get to the monitor *instead* of the DOS, type any key while the
monitor is testing the SRAM at power-on: a character waiting in the UART when it reaches the card
skips the boot.

## 3. Install the programs and the C compiler

```
sbt installApps          # about 40 seconds
sbt installHcclib        # about 11 minutes, nearly all of it the board compiling
```

`installApps` puts the programs the build makes into `/bin`, where the shell looks for a bare
name: `cat.bin`, `cmp`, the test programs, and Sozobon C -- `hcc` the compiler, `top` the
optimiser, `jas` the assembler, `ld` the linker and `ar` the archiver. `installHcclib` sends the
C library's sources and has the board build it with those tools, leaving

| where | what |
|---|---|
| `/usr/include` | the headers: `stdio.h`, `stdlib.h`, `string.h`, `ctype.h`, `setjmp.h` and the rest |
| `/usr/lib` | `crt0.o`, the startup code, and `libc.a`, the library |
| `/usr/src/libc` | the sources, so the board can rebuild it |

Both talk to the DOS the way a person would, typing at its prompt, and start it first if the
board is at the monitor. Nothing on the host writes to the card directly.

## 4. Compile and run a C program on the board

Write a program on the host -- K&R C, as in 1991:

```c
#include <stdio.h>

main()
{
	long n;
	float x;
	int i;

	n = 1;
	x = 1.0;
	for (i = 1; i <= 12; i++) {
		n *= i;
		x /= 3.0;
	}
	printf("12! = %ld, and 3 to the -12 is %g\n", n, x);
	return 0;
}
```

Copy it to the card, into a directory of its own:

```
python3 -I -B tools/dosput.py --dir demo fact.c
```

Then, at the board's prompt in `picocom`, the four passes:

```
A> hcc demo/fact.c                                                  4.7s
A> top demo/fact.s demo/fact2.s                                     2.2s
A> jas -o demo/fact.o demo/fact2.s                                  2.5s
A> ld -o demo/fact /usr/lib/crt0.o demo/fact.o /usr/lib/libc.a      7.8s
A> demo/fact
12! = 479001600, and 3 to the -12 is 1.88168e-06
```

`hcc` turns C into assembly, `top` optimises it, `jas` assembles it and `ld` links it with the
startup code, which must come first, and the library, which must come last. A program runs by
its path; one copied into `/bin` (`cp demo/fact bin/fact`) runs by its bare name.

What is different from a C compiler today, in brief -- `firmware/hcclib/README.md` has it all:

- `int` is **16 bits**; `long` and pointers are 32. Use `long` for anything past 32767.
- There are no prototypes, so arguments are passed as their own types: write `0L`, or `NULL`,
  for a null pointer, and declare a function that returns anything but an `int` before you call
  it. The library's headers do that for its own functions.
- `float` is Motorola's FFP format: about seven digits, from 5.4e-20 to 9.2e18. `double` is the
  same type.
- `#include <...>` looks in `/usr/include`. `#include "..."` looks at the root, since there is
  no current directory, so give the source's own directory with `-I`: `hcc -Idemo demo/prog.c`.
- `argv[0]` is `"prog"`: the DOS does not pass a program its own name.
- A program has the memory from `$120000` to `$17E000`, about 376KB, for code, data, heap and
  stack together.
- The shell takes lines of up to 255 characters.

Files come off the card the ordinary way: switch the module off, take the card out, and read it
on a PC. `cat` shows a text file on the console.

## When something goes wrong

- **A program crashes.** The ROM monitor's handlers catch it and report it -- `EXCEPTION sr=...
  pc=...`, or `BUS/ADDRESS ERROR ...` with the address for a bad access, including any write to
  a null pointer -- and leave you at the monitor's `>`. `sbt runDos` starts the DOS again, as
  does switching the module off and on.
- **The card stops answering.** Switch the module off and on. Reconfiguring the FPGA and
  unplugging the UART both leave the card's power on, and a card that has got into a bad state
  needs it removed.
- **A tool says there is no prompt from the board.** Quit `picocom`, check the module is on,
  and try again.
- **A boot image misbehaves.** Type a key while the board tests its SRAM, to stop at the
  monitor, then install a good one with `sbt installDos`.

## Checking that everything works

```
python3 -I -B tools/runtests.py              # every suite: about half an hour
python3 -I -B tools/runtests.py dos shell    # or just some of them
sbt sozobonRef                               # Sozobon's reference outputs, in seconds, no board
```

`runtests.py` loads each on-board suite in turn and adds up their results: memory, the bus, the
card, the filesystem, the DOS's system calls and shell, the ported programs, and the C library,
11 suites and 483 checks. Each suite's last line is `RESULT <suite> pass=<n> fail=<m>`, and it
exits non-zero if anything fails.

## Where to go next

- `README.md`: the board, its memory map, the DOS and its system calls, relocatable programs,
  and the compiler.
- `firmware/hcclib/README.md`: what a program can assume, and everything in the library.
- `firmware/sozobon/README.md`: Sozobon C, and every change made to it for the board.
- `docs/board-notes.md`: the bring-up, problem by problem.
- `build.sbt`: every task, with a line each at the top.
