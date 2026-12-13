# 68sec000

An MC68SEC000 single-board computer whose glue logic, memory controller and boot
ROM live in an FPGA. Sibling to [w65c02-10m02sce144](https://github.com/peteryates1/w65c02-10m02sce144) --
same method and the same SpinalHDL -> Verilog -> Quartus -> board workflow, with
a 68k in place of the 6502.

Schematic: `SCH_MC68SEC000-CoreEP4CE6`.

**New to the board?** [`docs/getting-started.md`](docs/getting-started.md) goes from a bare board
to a C program compiled and run on the board itself, step by step.

## The board

| part | role |
|---|---|
| U1 | MC68SEC000FU20 -- QFP-64, 20MHz grade, run in 16-bit mode |
| U2 | Waveshare CoreEP4CE6 module -- Cyclone IV E EP4CE6E22C8, 50MHz onboard oscillator |
| U5 | IS61WV25616EDBLL-10TLI -- 256K x 16 SRAM (512KB) with on-chip ECC, 10ns, TSOP-II 44, industrial temperature. The schematic's netlist says `-8`; it is wrong, and this is the part soldered |
| U3, U4 | CH340E USB-UART bridges on USB-C (J2 = UART0, J3 = UART1) |
| J6 | microSD socket |
| D3-D66 | 64 bus LEDs, 680R series, for stepping and visual inspection |

The CPU and the SRAM share the address and data buses **directly**. The FPGA
observes the address bus and drives only the strobes (`/CE`, `/OE`, `/WE`,
`/UB`, `/LB`), `/DTACK`, the CPU's control inputs, and the data bus when it is
itself the responder -- boot ROM and UART reads.

## Status

**Standalone.** Power on with nothing attached but power and the board
configures its FPGA from the module's EPCS16, boots the 68000 into the ROM
monitor, tests its SRAM, then loads and runs an application off the microSD
card. No USB-Blaster and no host involved.

The MC68SEC000 boots from the FPGA's M9K boot ROM into a monitor over UART1, and
the full 512KB of SRAM passes an address-as-data test:

```
68SEC000 MONITOR
  ROM, decode, /DTACK and UART1 all working; no stack used yet.
stack memory ok
sram test (address-as-data, 512K)... pass
> M 100000
100000: 00 10 00 00 00 10 00 04 00 10 00 08 00 10 00 0C  ................
```

Getting here needed one board fix: **D7 was open at the CPU's pin**. It was
found with a bus trace -- the CPU read `$46FC` as `$467C`, which is `not.w #imm`
and therefore an illegal addressing mode, so it vectored through `$010` -- and
then localised electrically by driving the SRAM with the CPU tri-stated, where
all sixteen bits passed. That pointed at `U1.53` rather than the module or the
SRAM, and reflowing it fixed it. See `docs/board-notes.md`.

And one fix in the glue for a board property: **the SRAM corrupts its own contents when it turns
on all sixteen outputs at once.** It is a 10ns part driving a heavily loaded bus off light
decoupling, and the damage it did -- to cells *near* the one being read, never written by any
cycle -- was behind the intermittent FatFs, `DOS_READ` and stack failures that moved with every
rebuild. A read-only stress test found it at about 5,600 changed words per million reads;
enabling the upper byte lane 60ns after the lower takes that to zero in 19.3 million reads, on
the same bitstream. See "The SRAM corrupts itself when all 16 outputs switch at once" in
`docs/board-notes.md`.

**The DOS can write to the card.** Files can be created, written, appended, truncated, renamed
and deleted, and directories made and removed, from programs (six more system calls) and from
the shell (`save`, `cp`, `mv`, `rm`, `mkdir`, `rmdir`). A program that arrives over the serial
line can now go onto the card from the board itself: `l` it, `save` it, run it. Each layer has its own
suite -- SD block writes, FatFs writing, the system calls, the shell -- and the full set is
9 suites, 252 checks, 0 failed. See "Writing to the card" in `docs/board-notes.md`.

**The board compiles C.** A program can now be relocatable, in the Atari ST's executable format,
and Sozobon C -- compiler, optimiser, assembler and linker -- runs on the board from `/bin` and
builds programs that run, each tool's output byte for byte what a host build of it makes. A new
suite, `ported`, holds the loader, the C library programs are ported on, and the four tools to
that: 10 suites, 334 checks, 0 failed (631s). See "Relocatable programs" and "A C compiler on the
board" below.

**And a C library for what it compiles.** `firmware/hcclib` -- stdio, `printf` and `scanf` with
floats, `long` arithmetic, floating point in Motorola's FFP format rounded correctly, `malloc` and
the rest -- is built by the board's own tools and installed in `/usr`, and programs that `hcc`
compiles link against it on the board. A new suite, `hcclib`, builds it from the tree on the
board and runs its tests: 11 suites, 483 checks, 0 failed (1695s). See "A library for its programs" below.

Monitor commands:

| command | does |
|---|---|
| `M <addr>` | dump 16 bytes, hex and ASCII |
| `D <addr> <bb> ...` | deposit bytes |
| `G <addr>` | call it; an `rts` comes back to the prompt |
| `L <addr> <len>` | load a raw image over the UART (see `tools/m68kload.py`) |
| `C` | bring up the SD card and report what it is |
| `R <sector> <addr>` | read one 512-byte sector |
| `W <sector> <addr>` | write one 512-byte sector |
| `I <addr> <len> [<entry>]` | install an image on the card as the boot image |
| `T` | rerun the SRAM test |
| `?` | help |

### The serial loader

`L` takes a raw image into SRAM at full line rate, so changing a program and
seeing it run is a five-second round trip (`sbt loadDemo`) against a two-minute
Quartus compile to rebake the M9K.

Both parameters are on the command line and are validated **before** the board
says `READY`. That is the point of putting them there rather than in the stream:
by the time the first raw byte is accepted the destination range is known good
and the stream is bounded, so a mistyped command cannot be read as data and a
wrong length cannot scribble over the monitor's own variables. No magic number
and no framing are needed as a result.

What makes it lossless matters, because the UART has exactly one byte of
buffering and no overrun flag -- a byte arriving before the previous one is read
is lost *silently*. 115200 baud is a byte every 87us, 543 clocks at 6.25MHz; the
receive loop costs about 150 including the `bsr`/`rts`. The margin is the
mechanism, so the loop does not echo.

The checksum rotates before adding (`rol.l #1` / `add.l`) rather than summing.
The ten clocks buy order-dependence, and that earned its place on the first
hardware test: transposing two payload bytes is caught, where a plain additive
sum reports `ok`.

All six paths are verified on hardware:

```
loaded 000000E6 bytes at 100000..1000E5 sum 2D6790BC ok
hello from SRAM, running at 100000
sum 1..100 = 13BA
returned

one bit flipped in the checksum   -> MISMATCH -- host said FBFFFFBE
two payload bytes transposed      -> MISMATCH -- host said FBFFFFBF
load address below the SRAM       -> range: must fit inside 100000..17F000
length reaching the variables     -> range: must fit inside 100000..17F000
truncated transfer                -> timeout, transfer abandoned
```

There is no timer in this design, so the ~7.7s timeout is a counted loop. It
stops a stalled transfer from wedging the board, and gives a person time to
start the host tool after typing `L` by hand.

### SD card and booting from it

The monitor, the serial loader and the SD driver all live in the FPGA's boot
ROM together, deliberately:

- **It is the only way to seed a blank card.** With SD *write* access in ROM the
  path is UART-load into SRAM, `I` to write it to sectors, reset -- the card
  never leaves the slot and no card reader is involved.
- **It cannot be bricked.** The ROM is baked into the bitstream, so whatever is
  on the card the monitor is still there. SD boot is a *checked* step that falls
  back to the monitor, so a bad image costs a reset, not a reflash.
- **Capacity is not a constraint**: 4,704 bytes of 8,192, and the ROM is 24% of
  the device's M9K.

A filesystem is deliberately **not** in ROM. FAT16/32 read is two to three
kilobytes of fiddly assembly, it is the hardest thing here to debug, and raw
sectors plus a header are enough to boot. If dropping a file on the card from a
PC ever matters, that is a job for loaded code.

#### It coexists with a filesystem

Sector 0 sounds like it must clash with FAT, and the clash is narrower than it
looks. On a card formatted to the SD specification, sector 0 is an **MBR**, and
an MBR has exactly two regions anything cares about: the partition table at
offset 446 and the `$55AA` signature at 510. Bytes 0-445 are x86 boot code,
which nothing on this board will ever execute. So the boot header and a
partition table live in the same sector without touching, and `cmd_i`
read-modify-writes sector 0 to keep it that way -- it clears the header area
only and leaves every other byte exactly as it was.

The image needs no special placement either, because of where the first
partition starts. The card this was developed against looks like:

| sectors | contents |
|---|---|
| 0 | MBR -- boot header in the unused code area, partition table intact |
| 1 - 8191 | gap, ~4MB, where the boot image lives |
| 8192 - 61,034,495 | FAT32 volume, 31.25GB |

8191 spare sectors is eight times the entire SRAM, so an image cannot outgrow
the gap. The limit on a boot image is the SRAM, not the gap: the ROM copies it into
memory before running it and accepts only an image that fits between `$101000` and
`$17F000`, so about 504KB (1,008 sectors). The rest of the gap is reachable only by code
that reads the card itself. The `sd` test suite borrows sector 8190, at the top of the
gap, to test block writes: it saves and restores it, and refuses to write at all if this
card's partition or boot image would reach it.

**Confirmed from both sides.** The card mounts on Linux, a file was added to it
there, and afterwards all three regions of sector 0 are untouched and the board
still boots from it:

```
> R 0 101000
> M 101000
101000: 36 38 53 42 00 10 00 00 00 00 00 E6 00 10 00 00  68SB............
> M 1011BE
1011BE: 00 82 03 00 0C FE FF FF 00 20 00 00 00 B0 A3 03  ......... ......
> M 1011F0
1011F0: 00 00 00 00 00 00 00 00 00 00 00 00 00 00 55 AA  ..............U.
```

The board can read what the PC wrote, too -- not with filesystem code, which is
deliberately absent, but by walking the structures by hand with `R` and `M`.
That walk is worth recording because it is the seed of any future FAT support
in *loaded* code:

| quantity | from | value here |
|---|---|---|
| partition start | MBR entry at 446, offset 8 | 8192 |
| reserved sectors | BPB offset 14 | 32 |
| FAT count x size | BPB offsets 16 and 36 | 2 x 14904 |
| cluster 2 | start + reserved + FATs | 38032 |
| sectors per cluster | BPB offset 13 | 32 |
| cluster N | 38032 + (N-2) x 32 | |

The root directory is cluster 2, so sector 38032, where the file added on Linux
appears as a long-name entry followed by its 8.3 entry:

```
103000: 41 74 00 65 00 73 00 74 00 2E 00 0F 00 8F 74 00  At.e.s.t......t.
103020: 54 45 53 54 20 20 20 20 54 58 54 20 00 91 CC 96  TEST    TXT ....
103030: 89 5D 89 5D 00 00 CC 96 89 5D 03 00 0A 00 00 00  .].].....]......
```

First cluster 3 at offset 26, size 10 at offset 28. Cluster 3 is sector 38064:

```
> R 94B0 104000
> M 104000
104000: 54 65 73 74 20 66 69 6C 65 0A 00 00 00 00 00 00  Test file.......
```

Verified by installing an image and re-reading all three regions:

```
> R 0 101000
> M 101000
101000: 36 38 53 42 00 10 00 00 00 00 00 E6 00 10 00 00  68SB............
> M 1011BE
1011BE: 00 82 03 00 0C FE FF FF 00 20 00 00 00 B0 A3 03  ......... ......
> M 1011F0
1011F0: 00 00 00 00 00 00 00 00 00 00 00 00 00 00 55 AA  ..............U.
```

Two caveats worth knowing. A card formatted as a "superfloppy" -- a FAT volume
boot record at sector 0 with no partition table at all, which some cameras
produce -- has its BPB at offsets 11-35 and would be destroyed, and there is no
gap to put an image in either. And anything that *repairs* an MBR's boot code
will take the header with it; reinstalling with `I` is the fix.

Boot header, in sector 0, with the image following from sector 1:

| offset | field |
|---|---|
| 0 | `"68SB"` |
| 4 | load address |
| 8 | length in bytes |
| 12 | entry address |
| 16 | checksum -- the same rotate-then-add the serial loader uses |

One checksum algorithm for both paths is the point: an image that arrived over
the UART and an image that came off the card are checked the same way, so there
is one thing to trust rather than two. Every header field is validated before
it is acted on, because a blank card is full of `$00` or `$FF` and neither
should be able to talk the ROM into jumping somewhere arbitrary.

**Working, verified end to end on hardware.** Starting from a blank card:

```
> C
card-detect pin reads 0
card: high capacity (SDHC/SDXC), block addressed
> W 3E8 100000
ok
> R 3E8 101000
ok
> M 101000
101000: 68 65 6C 6C 6F 20 73 64 00 11 22 33 44 55 66 77  hello sd.."3DUfw
```

That round trip writes a pattern to sector 1000, reads it back to a *different*
address that was pre-filled with `$FF`, and gets the pattern -- so neither side
is reading a stale copy of itself.

Then install an image and reset into it:

```
loaded 000000E6 bytes at 100000..1000E5 sum 2D6790BC ok
> I 100000 E6
writing image... installed

68SEC000 MONITOR
  ROM, decode, /DTACK and UART1 all working; no stack used yet.
stack memory ok
sram test (address-as-data, 512K)... pass
booting from sd... ok
hello from SRAM, running at 100000
sum 1..100 = 13BA
boot image returned
>
```

The SRAM test runs **before** the SD boot and fills `$100000` onwards with
address-as-data, so it destroys anything previously in SRAM. `running at
100000` printing after it is therefore proof the image came off the card and
not out of a leftover copy in memory. `boot image returned` is the `jsr` path:
an image that returns lands in the monitor.

`sbt installDemo` does the whole thing in one command.

Two paths worth knowing because they are the recovery routes, both tested:

- **No valid header** -- `sd boot: no boot header on sector 0`, then the
  monitor. A blank card simply falls through.
- **A character waiting in the UART at boot** suppresses the SD boot entirely
  and goes straight to the prompt. That is the way out of a boot image that
  runs but misbehaves, since a reset comes back through the same check.

See `docs/board-notes.md` for the SPI clock-rate reasoning, which is the part
most likely to be reused, and for why a card that stops answering needs the
*module* power-cycled.

Exceptions are reported rather than silent -- `EXCEPTION sr=2700 pc=00100000`
-- and return to the prompt, with separate handlers for the seven-word bus and
address error frames.

Memory map, decoding on A23-A20. `$000000` changes once at startup:

| range | before the remap | after the remap |
|---|---|---|
| `$000000` | boot ROM -- reset SSP and PC only | **SRAM**: a writable vector table |
| `$100000` | SRAM, 512KB | SRAM, the same cells as `$000000` |
| `$E00000` | boot ROM, 8KB M9K | boot ROM, unchanged |
| `$F00001`, `$F00003` | UART data and status, odd addresses so `move.b` lands on `/LDS` and D7-D0 |
| `$F00005`, `$F00007`, `$F00009` | SPI data, status and control for the microSD card |

### Standalone boot: two non-volatile stages

Everything above configures the Cyclone IV over JTAG, which is SRAM
configuration -- it lasts until power-down. `sbt configFlashM68kGlue` writes the
bitstream into the module's **EPCS16** serial configuration flash, which the
FPGA reads in Active Serial mode at power-on. The device was read back rather
than assumed: the programmer reports `Device 1 silicon ID is 0x14`, which is
EPCS16 (EPCS4 is `0x12`, EPCS64 `0x16`).

That leaves the board with two non-volatile stages and nothing attached but
power:

| stage | lives in | holds |
|---|---|---|
| 1 | module's EPCS16 | the bitstream, with the boot ROM baked into M9K |
| 2 | microSD sector 0 onwards | the application image |

So power-on goes: FPGA self-configures from EPCS, its POR holds the 68000 in
reset for 168ms, the CPU boots the ROM monitor, the monitor tests the SRAM, and
then it loads and runs the image off the card.

No RTL or pin change was needed. The AS pins -- ASDO/DATA1 (6), nCSO (8), DCLK
(12), DATA0 (13) -- are all reserved and unused by this design, as the fitter's
pin report confirms, and MSEL[2:0] (94/96/97) are strapped on the module.

**The two-step is the part worth knowing**, because its failure looks like a
cable fault and is not one. Programming a `.jic` writes the flash *through* the
FPGA, which must first be configured with a Serial Flash Loader. The Programmer
GUI does that implicitly; the command line does not, so `quartus_pgm -o
"p;x.jic"` on its own fails with `Flash Loader IP not loaded on device 1`.
Quartus ships prebuilt SFL images keyed by JTAG IDCODE, so the task loads
`sfl_enhanced_01_020f10dd.sof` first (020F10DD being the EP4CE6's IDCODE, shared
with the Cyclone 10 LP 10CL006 -- which is why `jtagconfig` names both) and then
programs the `.jic`.

The task leaves the FPGA holding the SFL rather than the glue, so a **power
cycle at the CoreEP4CE6** is required to run what was just written. That is also
what makes the result unambiguous: a power cycle clears SRAM configuration, so
anything running afterwards came out of the EPCS.

**Confirmed.** After the power cycle, with no `.sof` programmed since the Serial
Flash Loader, the monitor answers and the application is already in SRAM:

```
> M 100000
100000: 48 E7 FF FE 4D F9 00 F0 00 00 41 FA 00 AF 61 00  H...M.....A...a.
```

That is `hello.bin`'s prologue -- `movem.l %d0-%fp,-(%sp)` then `lea
$F00000,%a6` -- sitting where the SRAM test had left `00 10 00 00`. Since the
test runs *before* the SD boot, the image can only have been read off the card,
by a bitstream that can only have come out of the EPCS. Replaying the boot path
through `_start` shows the whole chain:

```
68SEC000 MONITOR
  ROM, decode, /DTACK and UART1 all working; no stack used yet.
stack memory ok
sram test (address-as-data, 512K)... pass
booting from sd... ok
hello from SRAM, running at 100000
sum 1..100 = 13BA
boot image returned
>
```

Power-on is safe here, which is not obvious. During configuration every user I/O
is tri-stated with a weak pull-up, so `/RESET` and `/HALT` float high and the
68SEC000 is **not** held in reset. It does not matter, because `cpuClk` is an
FPGA output too and therefore static -- a 68000 with no clock edges cannot
execute anything -- and the SRAM's `/CE` floats high, so nothing is driving the
bus either. The instant the FPGA takes over, its POR counter starts from zero.

## RAM at zero, so loaded code owns the vector table

The 68000 has **no VBR**: the exception vector table is permanently at `$000000`, so whatever
lives there owns every exception, every `TRAP` and every interrupt vector. With ROM at zero,
loaded code can only reach them through some indirection the ROM provides -- which freezes a ROM
ABI and still cannot hand over the reset vector. So the board does what real 68000 machines did:
ROM answers at zero just long enough to boot, then RAM takes over.

The CPU needs ROM at zero for exactly eight bytes -- the initial SSP at `$000000` and the initial
PC at `$000004`. **The ROM is linked at `$E00000` and its reset vector points there**, so ROM code
executes from `$E00000` from its first instruction and never from region 0 at all. That is what
makes the handover safe: flipping the map cannot pull the ground out from under the code doing
the flipping.

SRAM stays visible at `$100000` as well, and that alias is load-bearing twice. It lets the ROM
populate the table before the flip, while `$000000` is still read-only ROM; and because it is not
region 0 it is exempt from the write protection below, so installing a vector is an ordinary
write to `$100000 + n`.

A hardware reset clears the remap, so a power cycle always comes up with ROM at zero and the
monitor reachable. Vectors the loaded code has not hooked still point into the ROM, so the
monitor stays the floor you cannot fall through.

```
> M 0
000000: 00 18 00 00 00 E0 01 00 00 E0 04 6C 00 E0 04 72  ...........l...r
> M E00000
E00000: 00 18 00 00 00 E0 01 00 00 E0 04 6C 00 E0 04 72  ...........l...r
```

RAM at zero, matching the ROM's master copy: initial SSP `$180000`, initial PC `$E00100`.

### Null pointers are trapped, not silently fatal

With RAM at zero a null-pointer write would eat the vector table and surface hours later, or at
the next reset. One comparator in the glue turns it into a bus error that names the address:

```
> D 0 FF
BUS/ADDRESS ERROR v=02 sr=2708 pc=00E002E6 addr=00000000 op=FFE8
```

Writes below `$400` in region 0 get `/BERR` and no `/DTACK`, so the CPU takes the bus error and
the SRAM never sees the cycle. The `$100000` alias is unaffected, which is what keeps the
protection usable rather than something to be switched off and forgotten. `$F0000B` bit 1 opens
it for code that would rather write at zero directly.

### Loaded code can now own a vector

`firmware/m68k/trapdemo.S` claims `TRAP #1` -- the vector a DOS would use for system calls,
exactly as CP/M-68K's BDOS did -- and this program simply could not exist before the remap:

```
installed my own TRAP #1 handler at 0010104A
  -> in MY handler, reached through RAM at $000084
rte came back; vector restored
```

### What this costs

Loaded images now link at **`$101000`** rather than `$100000`, because the bottom 256 bytes of
SRAM *are* the vector table. 4KB is reserved rather than 256 bytes, leaving room for system
variables later. The monitor refuses any load, SD boot header or sector destination below it, and
the `T` command starts its test above it so rerunning it cannot wipe the live vectors -- while
the boot pass still covers the whole chip, because it runs before the table is copied in.

## C on this board, and FatFs

`gcc-m68k-linux-gnu` compiles freestanding code for this CPU properly: `-m68000` is a real
target, and the C demo is **215 bytes against 230 for the equivalent hand-written assembly**.
Three flags are load-bearing rather than stylistic -- `-fno-expensive-optimizations`,
`-funsigned-char` and `-fno-pic` -- and `tools/check68000.py` rejects any image containing an
instruction this CPU cannot execute. Each of its checks is there because of a defect this
project actually hit; see `docs/board-notes.md`, which is the part most worth reading before
writing C here. Writing to the card added a fourth load-bearing flag, `-fno-store-merging`.

ChaN's **FatFs R0.16** is vendored in `firmware/dos/lib/fatfs/`, the same version the
atari800-spinalhdl RP2040 supervisor uses. The port is `firmware/dos/diskio.c` -- five functions
over the SPI driver. `sbt fatTest` builds it, loads it over the UART and runs it:

```
FatFs on the 68SEC000
mounted: FAT type 3, cluster 16384 bytes, card 29818 MB
root directory:
        TEST.TXT  10 bytes
reading /test.txt:
Test file
returned
```

It now reads and writes, with long file names. Writing was blocked for a while by the compiler:
GCC's store-merging pass turns FatFs's careful byte-at-a-time stores into word stores, some at
odd addresses, which a 68000 cannot do -- `-fno-store-merging` keeps them as bytes. Long file names
had been disabled over what turned out to be a missing `ffunicode.c`, not a bug in the board.
Both are in `docs/board-notes.md`.

## A hardware debugger in the FPGA

The FPGA generates the CPU's clock and terminates every one of its bus cycles, which makes it
the right place for a debugger: it can stop the CPU between cycles, watch every address it
touches and keep a history -- none of which the CPU can be asked to do about itself, and all of
which keep working when the CPU is wedged. That last point is what motivated it, after a string
of bugs where every software probe added moved the symptom.

**There are two ways to freeze the CPU, and both are implemented.**

*Withholding `/DTACK`* stalls it inside a bus cycle -- the 68000 inserts wait states for as long
as `/DTACK` is absent -- so it stops with the address, data, `FC` and strobes still on the bus.
That is the default, because it stops exactly on the cycle a watchpoint matched.

*Stopping the clock* stalls it anywhere, including between bus cycles and during internal
execution, which `/DTACK` cannot reach. This is specific to this part and the datasheet is
explicit:

> • Power Management — "**Static design allows for stopping the processor clock**"
>
> LOW-POWER MODE — "power consumption is reduced to its quiescent value **while maintaining the
> internal state of the processor**"

Verified on the board: stopped for five seconds, bus state byte-identical across samples, and
the monitor carried on correctly afterwards.

The addendum `M68000UMAD/AD` makes it an AC specification rather than a claim:

```
Frequency of Operation    f     0   10.0  |  0   16.7  |  0   20.0   MHz
```

**Minimum zero**, for every speed grade -- which also confirms the 6.25 MHz this board runs the
CPU at is well in spec. Its §2.4 stops and restarts the clock on **falling** edges, so the clock
is parked **low** here, by letting a high phase finish before holding. It also warns against
"runt clocks and spurious glitches"; this design cannot make one, because `cpuClk` is a register
that only changes at the divider's terminal count, so every pulse is full width by construction.

**Do not generalise any of that to the family.** The M68000 Family User's Manual says in §3.9
that "the clock input should not be gated off at any time" and gives a 4 MHz minimum -- that
wording describes the older NMOS parts and was never revised per variant. See
`docs/board-notes.md` for the two ways this debugger deviates from the documented low-power
procedure, both deliberate.

**Entry is a serial BREAK**, not an escape byte. The serial loader sends arbitrary binary, so any
in-band sequence would eventually turn up in a payload; a break holds the line low for longer
than a character frame, which no data byte can do, and `tcsendbreak()` sends one. While the
debugger is attached the FPGA owns the UART -- safe, because the CPU is frozen -- and `detach`
hands it back.

```
tools/busdbg.py state | halt | run | step [n] | trace | detach
tools/busdbg.py clkstop | clkstep [n]
tools/busdbg.py watch 110002 --write
tools/busdbg.py watch --off                   # disarm; `run --off` recovers a frozen board
tools/busdbg.py catch 110002 --write --elf firmware/dos/dos.elf
```

**Qualifying on the function code is what makes a wild jump catchable.** An address range alone
cannot tell the CPU *fetching* from high SRAM, which is a bug, from the stack living up there,
which is normal -- and the stack generates far more traffic, so an unqualified watchpoint fires
on the wrong thing at once. `FC` separates them: supervisor program is `110`, supervisor data is
`101`.

```
tools/busdbg.py watch 170000 --mask FF0000 --read --fc 6
```

freezes on the first instruction fetch anywhere in `$17xxxx`, with 1024 bus cycles of history
behind it.

Debug mode ends by itself if the host goes quiet for ~335 ms, and that is not a nicety. A serial
port open or close can hold the line low past the break threshold, so without the watchdog
ordinary tool churn could put the FPGA in debug mode with nobody driving it -- after which it ate
every byte meant for the CPU and the board looked dead. The watchdog releases the **UART only**:
a freeze, a stopped clock and an armed watchpoint all survive, because `catch` detaches on
purpose and halt/step are driven by separate invocations of the host tool.

### What it looks like

Armed on a write to `$110002`, then the monitor was asked to `D 110002 A5`:

```
  FROZEN  cycle=active  WRITE  /UDS=0  /LDS=1
  A=$110002  D=$A5A5  FC=101 (sv data)  settle=7

   seq     addr   data  sz  dir  space        instruction
    98 $E00700 $4E75   w rd  sv prog      rts
    99 $E00702 $0C02   w rd  sv prog      cmpib #48,%d2
   100 $17FFFC $00E0   w rd  sv data
   101 $17FFFE $02DC   w rd  sv data
   102 $E002DC $4A41   w rd  sv prog      tstw %d1
   103 $E002DE $6700   w rd  sv prog      beqw e0022a <cmd_err>
   105 $E002E2 $14C0   w rd  sv prog      moveb %d0,%a2@+
   107 $110002 $A5A5  hi WR  sv data       <<<
```

The CPU is frozen on the offending cycle and the trace **names the instruction that did it** --
`moveb %d0,%a2@+` is `cmd_d`'s deposit -- with the `rts` and the stack pops above it, so the
call path is legible too. That works because `FC2-0` is captured: supervisor program fetches are
looked up in a disassembly of whichever ELF you point `--elf` at, and data accesses are left
alone.

### Cost and limits

898 logic elements (14% of the device), 44% of M9K for a 1024-cycle ring, and 5.7 ns of setup
slack at 50 MHz. Watchpoint granularity is **bus cycles**, so register-only operations are invisible to them --
though `clkstep` does step the clock itself, which reaches internal execution. It also does not read
memory: that would mean driving the address bus, so `cpuA` would have to become bidirectional --
real contention risk on this board -- and the monitor reads memory perfectly well while the CPU
runs.

## The DOS

A single-tasking shell that runs programs off the card, built as a **loaded image rather than ROM
code**. The ROM is 8KB and every change to it costs a Quartus compile; this is a five-second
round trip. The ROM keeps only the jobs that have to be there: bootstrap, the vector table
handover, and a monitor to fall back to.

`sbt installDos` writes it to the card as the boot image, so the board comes up in the DOS at
power-on with nothing attached; `exit` drops to the monitor. A character waiting in the UART at
boot skips the card, as it does for any image. The host tools leave a running DOS for the monitor on their
own before they load anything -- `tools/m68kload.py` would otherwise be loading over the DOS while
it ran -- so `sbt installDos` works from either prompt.

`sbt installApps` puts the programs that run under the DOS on the card, in `/bin`, so they can be
run straight from the prompt after a power-on, by name:

```
A> ls bin
       809  cat.bin
     10140  t_dos.bin
     12847  libctest
     14049  fptest
      9240  cmp
     74902  hcc
     29724  top
     31285  jas
     19921  ld
     14723  ar
A> cat.bin test.txt
A> t_dos.bin test.txt              (the dos suite: ends RESULT dos pass=94 fail=0, in 28s)
A> hcc hello.c                     (Sozobon C -- see "A C compiler on the board")
```

The ones without an extension are relocatable programs (below); the `.bin` ones are raw images.

The board writes them itself: `tools/dosput.py` sends each file with `l` and writes it with
`save`, then checks the sizes `ls` reports, so the card never needs a PC. Any file can go on the
same way -- `tools/dosput.py --dir games rogue.bin`. The other test suites cannot be run like
this: they load at `$101000`, over the DOS, and bring their own SD driver and FatFs.

```
68sec000 DOS
TRAP #1 installed; help lists the commands

A> ls
        10  test.txt
A> cat test.txt
Test file
A> df
Filesystem  Type    1M-blocks   Used  Available  Use%  Mounted on
sd0         FAT32       29799      0      29799    0%  /
A> free
  $000000  vector table, 256 bytes, write-protected
  $101000  this DOS
  $120000  programs: 256KB raw, or 376KB relocatable
  $17F000  monitor variables; stack grows down from $180000
```

The commands take Linux's names and, as far as a single-user FAT card allows, Linux's behaviour:

| command | does |
|---|---|
| `ls [path]` | list a directory: size, then name; a directory ends in `/`, as `ls -F` shows it |
| `cat <file>...` | print files |
| `cp <from> <to>` | copy a file; into `<to>` if it is a directory |
| `mv <from> <to>` | rename, or move into `<to>` if it is a directory |
| `rm <file>...` | delete files -- a directory takes `rmdir` |
| `mkdir <dir>...` | make directories |
| `rmdir <dir>...` | remove empty directories |
| `df` | the card's size and free space |
| `free` | the memory map |
| `<program> [args]` | anything else is a program on the card, loaded and called -- relocatable or a raw image at `$120000`, told apart by its first word: a bare name is looked for in `/bin` and only there, as if `PATH` were `/bin`; a name with a `/` is a path, so a program at the root runs as `./name` |
| `l <addr> <len>` | take a raw image over the serial line |
| `go [addr] [args]` | call a program already in memory |
| `save <file> [<addr> <len>]` | write memory to a file; with no address, the last image `l` took |
| `exit` | back to the ROM monitor |
| `help` | the list |

`l`, `go` and `save` have no Linux counterpart and keep the monitor's names. There is no current
directory, so every path starts at the root, and there are no wildcards. Where FAT forces a
difference, it is the safe one: `mv` will not replace an existing file (FAT has no rename that
replaces, and a long name and its 8.3 alias are the same file, so removing the target first could
remove the source); it says so, as `mv -n` would. A name with spaces goes in double quotes:
`cp test.txt "My notes.txt"`. Errors are worded as Linux words them -- `cat: nosuch.txt: No such
file or directory`, `rmdir: notes: Directory not empty` -- and anything FatFs reports that has no
such wording is an I/O error with FatFs's own code after it.

`df` can be slow once. FAT32 keeps a free-cluster count in its FSInfo sector; when a card's
count is missing or invalid, the first `df` counts every cluster itself (about two and a half
minutes on this 32GB card), and FatFs keeps the count from then on.

`l` speaks exactly the ROM monitor's protocol, and because the prompt also ends in `"> "`,
`tools/m68kload.py` drives the DOS without knowing the difference. With `save` it is how a
program gets onto the card without a PC:

```
A> l 120000 324          (tools/m68kload.py sends cat.bin)
A> save cat.bin
saved 804 bytes from 00120000
A> ./cat.bin test.txt
```

-- or `save bin/cat.bin`, and then plain `cat.bin test.txt`.

### The system call interface

`TRAP #1`, function in `%d0.w`, arguments in `%d1`/`%d2`/`%a0`, result in `%d0`. The vector CP/M-68K's
BDOS used -- and it only became possible when RAM moved to zero, because before that the vector
table was ROM. `firmware/dos/dosabi.h` is shared verbatim between the DOS and its programs.

`syscall.S` saves the whole register set into a frame and hands C a *pointer* to it, so the
dispatcher reads its arguments out of the frame and writes the result back into the caller's
saved `%d0`. That makes the entire register set usable as an ABI with nothing special-cased in
assembly.

| # | call | arguments | returns in `%d0` |
|---|---|---|---|
| 0 | `DOS_PUTC` | `d1.b` = character | 0 |
| 1 | `DOS_PUTS` | `a0` = string | 0 |
| 2 | `DOS_GETC` | | the character |
| 3 | `DOS_GETS` | `a0` = buffer, `d1` = size | length |
| 4 | `DOS_OPEN` | `a0` = path, `d1` = mode | handle |
| 5 | `DOS_READ` | `d1` = handle, `a0` = buffer, `d2` = count | bytes read, 0 at the end |
| 6 | `DOS_CLOSE` | `d1` = handle | 0 |
| 7 | `DOS_SIZE` | `d1` = handle | size |
| 8 | `DOS_ARGS` | | the argument string, also in `a0` |
| 9 | `DOS_WRITE` | `d1` = handle, `a0` = buffer, `d2` = count | bytes written |
| 10 | `DOS_SEEK` | `d1` = handle, `d2` = offset from the start | the new position |
| 11 | `DOS_DELETE` | `a0` = path, a file or an empty directory | 0 |
| 12 | `DOS_RENAME` | `a0` = old path, `d1` = new path | 0 |
| 13 | `DOS_MKDIR` | `a0` = path | 0 |
| 14 | `DOS_EXIT` | `d1` = exit status | does not return: back to the shell, from any depth |

Modes for `DOS_OPEN` are ORed: 0 is read-only, which is what every program written before writing
existed passes; `DOS_O_WRITE` (the file must exist), `DOS_O_CREATE`, `DOS_O_TRUNC` and
`DOS_O_APPEND` each make the handle writable too. Failures are negative: `DOS_EBADCALL`,
`DOS_EBADHANDLE`, `DOS_EIO`, `DOS_ENOENT`, `DOS_EEXIST`, `DOS_EACCES` (a read-only handle, a file
in use, a directory that is not empty), `DOS_ENOSPC` and `DOS_EMFILE`. A file open for writing
cannot be opened again or deleted until it is closed, and the DOS closes -- and so flushes --
whatever a program leaves open when it returns.

`firmware/dosapps/cat.c` is a program for it, and the point is what it does **not** contain: no
UART register, no FatFs, no SPI, no knowledge of where anything lives. 804 bytes.

### Relocatable programs

A program on the card can be **relocatable**, so that it can be loaded anywhere rather than linked
to `$120000`. The format is the Atari ST's: GEMDOS executables, the `.prg`/`.ttp`/`.tos` files.
It is a good match for this board -- same CPU, same byte order, a flat address space and no MMU
-- and it is tiny: a 28-byte header (`$601A`, then the text, data, bss and symbol table sizes),
the text and data, and a fixup list that names every longword holding an address. It is also
exactly what Sozobon's linker writes (below), so the compiler's own output runs unchanged.

The shell tells the two kinds apart by the first word, as Linux tells an ELF file from a script,
and loads a relocatable one as TOS did:

```
$120000  basepage: 256 bytes, GEMDOS's layout -- where everything is, and the command line
$120100  text      the entry point, called with the basepage's address at 4(%sp)
         data
         bss       cleared
   ...   the program's to use, for a heap and a stack of its own
$17E000  p_hitpa
```

Each fixup adds the text's address to a longword; one outside the program, an odd one, a list
with no end, or a program that does not fit is refused with the reason (`Exec format error (an
odd fixup)`, `Cannot allocate memory`) instead of being run. Only the format and the basepage come
from the Atari: the system calls are this DOS's, through `TRAP #1`, not GEMDOS's, so a program
built for TOS cannot run here unchanged.

Either kind is called through `dos_run`, which saves the DOS's registers and stack pointer first.
A program may therefore leave by `rts`, or by `DOS_EXIT` from any depth -- the stack it abandons
does not matter -- and what it leaves in `%d0` is its exit status.

GCC programs become relocatable with `tools/elf2prg.py`: link at 0 with `--emit-relocs`, and every
32-bit absolute relocation against a symbol inside the program becomes a fixup (16- and 8-bit
ones are an error; absolute symbols are left alone). Checked the hard way: each program the build
makes, relocated to `$120100` in Python, is byte for byte the same objects linked at `$120100`.

**`firmware/libc`** is a C library for programs ported to the DOS: stdio over the system calls
(files buffered 512 bytes at a time, the console unbuffered with CR LF), a heap, strings, ctype,
printf and a small scanf, Unix file descriptors (`open`, `read`, `write`, `lseek`, `close`),
`setjmp`/`longjmp`, and software floating point from GCC's own m68k sources, built for a plain
68000 -- Debian's `libgcc` has the same routines built for the 68020. `crt0.S` takes the top 32KB
of the program's memory as its stack (the DOS's, under `$180000`, is less than 4KB) and the rest
as the heap. `libctest` (23 checks, including that the program was relocated) and `fptest` (15
cases, bit for bit against IEEE) run on the board; `cmp` is the first utility built on it.

### Status: working

Verified on hardware, and under test: every shell command above, and all fifteen system calls.
The `dos` suite holds the system calls to their contract from inside a program (94 checks), and
the `shell` suite types at the shell from the host (44 checks): each command, its errors in
Linux's words, a program run by its bare name from `/bin` and by its path (and a bare name *not*
found at the root), `l` then `save` then run, and a file a program leaves open.

```
A> go test.txt
cat: args=[test.txt]
handle 0, size $0000000A
--
Test file
--
done
```

Ten consecutive runs, with `type` interleaved, all correct.

`DOS_READ` stages reads through a 512-byte buffer the DOS owns and copies them out, chunked so a
larger request still works. The filesystem layer never sees a user pointer, so a future version
can validate one instead of letting FatFs write through it.

The staging was first written as a fix for a short count, and it was never that. The short count,
and the crashes with a corrupted PC that followed it, were the SRAM self-corruption described
under Status. The `dos` test suite (`tools/runtests.py dos`) exercises the whole system-call
interface from inside a program. On one bitstream, with only the strobe switch changing, it
fails every run with the SRAM's original strobes and passes every run with the fix. See
"DOS_READ, closed" in `docs/board-notes.md`.

## A C compiler on the board

**Sozobon C 2.0** -- `hcc` the compiler, `top` the optimiser, `jas` the assembler and `ld` the
linker, K&R C written for the Atari ST and released as freeware in 1991 -- runs on the board, from
`/bin`, and builds programs that run:

```
A> hcc rt/hello.c                                 3.7s
A> top rt/hello.s rt/hello2.s                     2.0s
A> jas -o rt/hello.o rt/hello2.s                  2.3s
A> jas -o rt/crt0.o rt/crt0.s                     2.3s
A> jas -o rt/dos.o rt/dos.s                       2.0s
A> ld -o rt/hello rt/crt0.o rt/hello.o rt/dos.o   1.8s
A> rt/hello
hello from hcc, top, jas and ld
```

`firmware/sozobon` holds the sources, imported verbatim and then changed only where the board
needed it, each change marked as the licence asks (see its `README.md`). They are cross-built with
GCC on `firmware/libc`. Each tool's output on the board is byte for byte what a host build of the
same tool makes of the same input: the `ported` suite checks it, with the host's outputs checked
in under `firmware/sozobon/tests/expected`. Compiling `hcc`'s own seventeen sources on the board
took 20 to 35 seconds each, with at most 82KB of heap and 1.7KB of stack.

### A library for its programs

`hcc` makes `int` 16 bits, as Atari's own compiler did, so its programs cannot use
`firmware/libc`. `firmware/hcclib` is a library of their own: K&R C, with assembly for `long`
multiplication and division and for floating point in Motorola's FFP format, which is what `hcc`
emits. It has stdio over the DOS's files and the console, `printf` and `scanf` with floats,
`atof` and `strtol`, strings, `ctype`, `malloc`, `qsort`, `setjmp` and `atexit`; its `README.md`
lists all of it and what a program can assume. Floating point rounds every result to nearest,
ties to even, and `printf` and `atof` convert exactly; the tests' expected values come from exact
arithmetic in Python, not from the library.

The board builds it with its own tools. `sbt installHcclib`, after `sbt installApps`, sends the
sources and runs `hcc`, `top`, `jas` and `ar` on the board, installing the headers in
`/usr/include`, `crt0.o` and `libc.a` in `/usr/lib`, and the sources in `/usr/src/libc` -- 566 seconds
of compiling. A program then builds like this:

```
A> hcc demo/fact.c                                                  4.7s
A> top demo/fact.s demo/fact2.s                                     2.2s
A> jas -o demo/fact.o demo/fact2.s                                  2.5s
A> ld -o demo/fact /usr/lib/crt0.o demo/fact.o /usr/lib/libc.a      7.8s
A> demo/fact
12! = 479001600, and 3 to the -12 is 1.88168e-06
```

The `hcclib` suite builds the library on the board from the tree, checks the archive, and builds
and runs two tests, `libtest` (52 checks: `long` arithmetic, `printf` and `scanf`, strings,
files, `malloc`, `setjmp`, arguments) and `ffptest` (13: every operation and conversion against
exact results): 149 checks.

Building it found four bugs in the 1991 tools, each fixed and marked: `hcc` crashed folding two
float constants and folded `<=` as `>=`; `top` took eight minutes over `scanf.c`, searching every
label in a function for each entry of a switch table; `jas` leaked two blocks a statement and ran
out of memory on `libtest`; and `ar` stored members under their whole path. See "A library for
hcc's programs" in `docs/board-notes.md`.

Not there yet: a `cc` that runs the four passes itself, which needs a system call for one program
to run another. See "Sozobon C on the board" in `docs/board-notes.md`.

## Tasks

| task | does |
|---|---|
| `sbt bootRom` | assemble `firmware/m68k/boot.S` into `boot.bin` |
| `sbt fitM68kGlue` | compile the glue (assembles the boot ROM first) |
| `sbt programM68kGlue` | load it over JTAG (volatile -- gone at power-down) |
| `sbt fitM68kSpy` | compile the diagnostic twin: identical RTL with `spy` set |
| `sbt busSpy` | load it and decode the bus trace it reports |
| `sbt fitM68kDbus` | compile the data-bus integrity tester |
| `sbt dbusTest` | load it and read the verdict (also readable with plain picocom) |
| `sbt fitM68kProbe` | compile the bring-up bitstream (CPU held in reset) |
| `sbt programM68kProbe` | load it over JTAG |
| `sbt installDos` | write the DOS to the card as the boot image |
| `sbt installApps` | put the programs that run under the DOS on the card, in `/bin` |
| `sbt installHcclib` | build `hcc`'s C library on the board, into `/usr` (after `installApps`) |
| `sbt sozobonRef` | check Sozobon's reference outputs against 32-bit host builds of its tools; no board needed |
| `sbt updateSozobonRef` | rewrite those outputs, after a change to a tool that is meant to change them |

Watching the serial port:

```bash
picocom -b 115200 /dev/ttyUSB0      # Ctrl-A Ctrl-X to exit
```

UART1 is a CH340E, so it appears as `ttyUSB`, not the `ttyACM` an MCP2221A
gives. See `docs/board-notes.md` for why UART0 does not enumerate and for the
full FPGA pin map.
