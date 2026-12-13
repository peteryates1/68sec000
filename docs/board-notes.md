# Board notes: MC68SEC000 + CoreEP4CE6 carrier

Findings from parsing the schematic's own netlist (158 parts, 173 nets, 643
pins) rather than reading the drawing, plus what hardware has confirmed.

## FPGA pin map

Taken from the netlist, not typed from the drawing: the CoreEP4CE6 module symbol
carries the FPGA pin number as its pin **name**, so every net gives
signal -> module pin -> FPGA pin directly. 80 signals.

The FPGA's own 50MHz clock is **PIN_23** (dedicated CLK0). It does not appear
below because the oscillator is on the module, not the carrier.

| signal | FPGA pin |
|---|---|
| `115` | PIN_115 |
| `A0` | PIN_110 |
| `A1` | PIN_111 |
| `A2` | PIN_112 |
| `A3` | PIN_113 |
| `A4` | PIN_114 |
| `A5` | PIN_132 |
| `A6` | PIN_133 |
| `A7` | PIN_135 |
| `A8` | PIN_136 |
| `A9` | PIN_137 |
| `A10` | PIN_138 |
| `A11` | PIN_141 |
| `A12` | PIN_142 |
| `A13` | PIN_143 |
| `A14` | PIN_144 |
| `A15` | PIN_1 |
| `A16` | PIN_2 |
| `A17` | PIN_3 |
| `A18` | PIN_7 |
| `A19` | PIN_10 |
| `A20` | PIN_11 |
| `A21` | PIN_30 |
| `A22` | PIN_28 |
| `A23` | PIN_32 |
| `CD` | PIN_60 |
| `CLK` | PIN_54 |
| `CMD` | PIN_53 |
| `CPU_CLK` | PIN_85 |
| `CPU_nRESET` | PIN_87 |
| `D0` | PIN_73 |
| `D1` | PIN_70 |
| `D2` | PIN_71 |
| `D3` | PIN_68 |
| `D4` | PIN_69 |
| `D5` | PIN_49 |
| `D6` | PIN_50 |
| `D7` | PIN_44 |
| `D8` | PIN_46 |
| `D9` | PIN_42 |
| `D10` | PIN_43 |
| `D11` | PIN_38 |
| `D12` | PIN_39 |
| `D13` | PIN_33 |
| `D14` | PIN_34 |
| `D15` | PIN_31 |
| `DAT0` | PIN_51 |
| `DAT1` | PIN_52 |
| `DAT2` | PIN_55 |
| `DAT3` | PIN_58 |
| `FC0` | PIN_106 |
| `FC1` | PIN_105 |
| `FC2` | PIN_104 |
| `MODE` | PIN_84 |
| `R/nW` | PIN_77 |
| `UART0_CTSb` | PIN_120 |
| `UART0_RTSb` | PIN_124 |
| `UART0_RxD` | PIN_119 |
| `UART0_TxD` | PIN_121 |
| `UART1_CTSb` | PIN_129 |
| `UART1_RTSb` | PIN_127 |
| `UART1_RxD` | PIN_128 |
| `UART1_TxD` | PIN_126 |
| `nAS` | PIN_72 |
| `nAVEC` | PIN_98 |
| `nBERR` | PIN_99 |
| `nBG` | PIN_83 |
| `nBR` | PIN_80 |
| `nDTACK` | PIN_76 |
| `nHALT` | PIN_86 |
| `nIPL0` | PIN_103 |
| `nIPL1` | PIN_101 |
| `nIPL2` | PIN_100 |
| `nLB` | PIN_64 |
| `nLDS` | PIN_74 |
| `nOE` | PIN_66 |
| `nRAME` | PIN_65 |
| `nUB` | PIN_67 |
| `nUDS` | PIN_75 |
| `nWE` | PIN_59 |

## Three traps in this pin map

1. **The UART nets are named from the CH340E's point of view.** `UART1_TxD` is
   the *bridge's* transmit pin and therefore an FPGA **input**; `UART1_RxD` is
   the bridge's receive pin and an FPGA **output**. Wire them literally and you
   get silence with nothing obviously wrong.
2. **`txd` is PIN_128, not PIN_127.** On the w65c02 project's CoreEP4CE6 carrier
   txd is PIN_127; here PIN_127 is `UART1_RTSb`. Copying that `.qsf` drives the
   bridge's RTS#.
3. **PIN_101 is the device's `nCEO`** and carries `/IPL1` here. Quartus reserves
   nCEO after configuration for chaining across devices, so it needs
   `CYCLONEII_RESERVE_NCEO_AFTER_CONFIGURATION "USE AS REGULAR IO"` -- the same
   release the w65c02 CoreEP4CE6 projects need, on a different signal.

Unrelated but also costly: a `.qsf` will not take Tcl-style inline comments
(`;#`). It fails as `Error reading Quartus Prime Settings File`, naming the line
but not what is wrong with it.

## UART0 does not enumerate

Both bridges are wired **identically** -- confirmed pin by pin, U3/J2 against
U4/J3, every net structurally the same. So the fault is physical, not a
schematic error. Both VBUS indicator LEDs (D68 for UART0, D67 for UART1) are
lit, which puts VBUS and the CC path in the clear and moves the fault downstream
to U3 itself or its D+/D- pair. Both are hand-solderable-but-awkward: a 16-pin
0.8mm USB-C and an MSOP-10 at 0.5mm pitch.

Parked. UART1 is enough.

## Two real issues to fix

### CC1/CC2 have no pull-downs on either connector

`J2.A5`, `J2.B5`, `J3.A5`, `J3.B5` are all **single-pin nets**. There are no
5.1k Rd resistors anywhere in the BOM -- the only resistor value on the board is
680R.

Neither port is a compliant USB-C sink. They work with a legacy A-to-C cable,
because the cable's plug carries its own CC pull-up to VBUS and an A host
supplies VBUS unconditionally. A C-to-C cable to a USB-C host should get
nothing: the host never detects a sink and never turns VBUS on. Both LEDs being
lit says the cables in use are the forgiving kind.

Same defect as the EPM1270 board's J6 in the sibling project, so it is worth
treating as a pattern to check for rather than a one-off.

### The CH340Es run at 5V into a 3.3V FPGA

`U3.7`/`U4.7` (VCC) are on `USB0_VBUS`/`USB1_VBUS`, so both bridges are powered
from VBUS at 5V and their I/O swings 0-5V. Four signals cross to the FPGA with
no level shifting and no series resistors:

| direction | signals | problem |
|---|---|---|
| bridge -> FPGA | `TXD`, `RTS#` | 5V into a Cyclone IV E 3.3V input. Recommended max is 3.6V, absolute max 4.1V. The input clamp conducts and injects current into the 3.3V rail. |
| FPGA -> bridge | `RXD`, `CTS#` | 3.3V into a CH340E input whose VIH at VCC=5V may be 0.7 x VCC = 3.5V. Marginal. |

**One fix covers all four:** power the CH340Es from the board's 3.3V rail and tie
`V3` to `VCC`, which is the CH340E datasheet's documented 3.3V arrangement. The
bridges then only run when the board is powered, which is a fair trade.

Minimal alternative for bring-up: 1k series resistors in `TXD` and `RTS#`.

What is already correct: `V3` has its own 0.1uF to ground on both (C1, C3),
which is the right 5V-mode wiring, and both bridges have a `TNOW` activity LED.

## D7 was open at the CPU's pin (fixed)

Found by the bus spy (`sbt fitM68kSpy busSpy`), not by probing. The CPU runs --
reset, clock, `/DTACK`, address decode and ROM reads are all correct -- but it
takes an illegal-instruction exception two instructions in and never recovers.
The trace says why:

```
  #  address   op    size      data   note
   0  $000000   r   word      0018   ROM      <- SSP high
   1  $000002   r   word      0000   ROM      <- SSP low  => SSP = $00180000
   2  $000004   r   word      0000   ROM      <- PC high
   3  $000006   r   word      0008   ROM      <- PC low   => PC  = $00000008
   4  $000008   r   word      46FC   ROM      <- move.w #imm,%sr
   5  $00000A   r   word      2700   ROM      <- the immediate
   6  $17FFFE   w   none        --   SRAM     <- exception stack frame, 3 words
   7  $17FFFA   w   none        --   SRAM
   8  $17FFFC   w   none        --   SRAM
   9  $000010   r   word      0000   <- vector fetch: illegal instruction
  10  $000012   r   word      41FA   ROM
  11  $00417A   r   word      FFFF   ROM      <- jumped to $417A, not $41FA
```

Three independent reads where the bus carried a byte with bit 7 set, and in
every one the CPU behaved as though bit 7 were clear:

| bus carried | CPU acted on | what that means |
|---|---|---|
| `$46FC` | `$467C` | `$467C` is `not.w #imm` -- an immediate is not alterable, so the effective address is invalid. Illegal instruction, vector 4 at `$010`. Exactly the vector fetched. |
| `$41FA` | `$417A` | handler address from vector 4; the CPU fetched `$00417A` |
| `$FFEA` | `$6A` | handler address from vector 11, and it then fetched `$6A6000` |

Nothing in the trace contradicts it, and D15-D12 demonstrably arrive (`$FFFF`
is decoded as a line-F opcode, vector 11, which is correct). So the fault is
**D7 alone, stuck low as the CPU sees it**.

It is not the FPGA side:

- The fitter places `cpuD[7]` on PIN_44 as `bidir`, matching the netlist, with
  no duplicate assignment.
- The generated Verilog has one output enable for all sixteen bits --
  `assign cpuD = _zz_cpuD ? core_readData[15:0] : 16'bz...` -- so bit 7 cannot
  be left undriven while its neighbours are.
- The spy reads bit 7 back as 1 through the pin's own input path, so the FPGA's
  pad really is high.

FPGA pad high, CPU input low, one net: an open between them.

### Where to probe

The D7 net has exactly five members:

| member | what |
|---|---|
| `U2.2.55` | CoreEP4CE6 module pin 55 = FPGA PIN_44 |
| `U1.53` | MC68SEC000 D7 |
| `U5.16` | IS61WV25616 I/O7 |
| `J5.6` | breakout header -- **a 2.54mm pin on this net** |
| `R34` -> `D34` | the bus LED for this bit |

`J5.6` is the useful one: D7 is reachable at a header pin, so continuity can be
checked from there to the CPU's pin 53 without putting probes on two sets of
fine-pitch pads. `U1.53` on a hand-soldered QFP-64 at 0.8mm pitch is the prime
suspect; `U5.16` on a TSOP-II at 0.8mm is the second.

`D34` is also a free indicator: the CPU sits in a tight exception loop reading
ROM constantly, so whichever side of the break `D34` is on will show whether the
driven segment includes the LED.

### Localised electrically: the break is at the CPU

`sbt fitM68kDbus dbusTest` settles it. `M68kDbusTestTop` holds the CPU in reset
so its address and data buses go high-Z, makes the FPGA the bus master, and
writes then reads back patterns through the SRAM -- a path that never touches the
CPU's pins:

```
  wrote   read    result
  0000    0000    ok
  FFFF    FFFF    ok
  AAAA    AAAA    ok
  5555    5555    ok
  0001 .. 8000    ok      (walking one, all 16 bits)

  20 patterns, BADBITS 0000
```

`FFFF` -> `FFFF` and `0080` -> `0080` both pass, so **D7 is sound between the
FPGA and the SRAM**. The FPGA drives it, the SRAM stores it, and it reads back.

So the segment that works is FPGA/module <-> SRAM, and the device that reads D7
as 0 is the CPU. The break is between that junction and **U1.53** -- the
MC68SEC000's D7 on a hand-soldered QFP-64 at 0.8mm pitch. Reflow that pin.

`J5.6` is a 2.54mm pin on the same net, so continuity from `J5.6` to `U1.53`
confirms it without probing two sets of fine-pitch pads.

**Resolved**: `U1.53` was reflowed and the CPU now boots into the monitor with
the full 512KB of SRAM passing an address-as-data test. The whole diagnosis was
done without a meter -- a bus trace to find the symptom, then an FPGA-driven
SRAM test to decide which side of the net it was on.

Two notes on the tester, both of which cost a build to learn:

- **The address bus is driven, not pulled up.** Every address line carries a
  680R-plus-LED load to ground, and a ~25k internal pull-up against that divider
  settles near the LED's forward voltage -- a level the SRAM reads as neither
  high nor low, which would make the address unstable and the result worthless.
  Driving it is safe precisely because the CPU is tri-stated.
- **The report is plain ASCII and repeats forever.** The serial bridge reaches
  the build machine by per-device USB passthrough and is not always attached, so
  a one-shot binary record streamed microseconds after configuration is simply
  lost. Repeating text can be read with picocom alone, needing neither the
  passthrough nor `tools/dbustest.py`.

## The bus LEDs

Every LED is in series with its own 680R, so **they can simply be left
unpopulated** -- no cuts, no rework.

Worth doing. An address line sourcing ~1.9mA into an LED is roughly 5x the
MC68SEC000's guaranteed `IOH` (400uA at 2.4V). It works, but it is out of the
datasheet's drive budget, adds capacitance that caps the clock ceiling, and costs
~50-100mA off the module's regulator with roughly half the bus lit.

The topology is thoughtful and worth keeping for a handful: active-high signals
go signal -> R -> LED -> 0V, and the 18 active-low ones go 3V3 -> R -> LED ->
signal, so *asserted* means *lit* either way. `nAS`, `R/nW`, `CPU_CLK` and
`CPU_nRESET` are the ones to keep.

## /RESET and /HALT have no pull-ups

Both are **bidirectional open-drain** on the MC68SEC000: the CPU drives `/RESET`
low for a `RESET` instruction and `/HALT` low on a double bus fault. This board
has no pull-up on either, and the control-line LEDs are not one (the LED blocks
below its forward voltage).

The probe is safe because it holds both low for its whole life. Once reset is
released, an FPGA driving them push-pull will fight the CPU.

**Rework: 10k to 3V3 on both**, after which the FPGA can drive them properly
open-drain. Without it, push-pull works provided the monitor never executes
`RESET` and never takes a double bus fault.

## Things verified correct

- **SRAM address mapping.** CPU A1-A18 drive SRAM A0-A17, which is right for a
  16-bit bus: the 68k has no A0 cycle, byte lanes come from `/UDS` and `/LDS`.
  512KB at `$x00000-$x7FFFF`.
- **All 64 CPU pins connected**, no floating control inputs: `/BERR`, `/AVEC`,
  `/IPL0-2`, `/DTACK`, `/HALT`, `/BR`, `/BG`, `FC0-2` all reach the FPGA. The
  64-pin QFP has no `/BGACK`, and A0-A23 are genuinely separate pins alongside
  `/UDS` and `/LDS`.
- **SRAM pin 28 is NC** on the IS61WV25616 and is left unconnected.
- **microSD**: DAT0-3, CMD, CLK, CD all to the FPGA; VDD on its own 3.3V net
  with a 0.1uF. No pull-ups on CMD/DAT0-3, which SD wants -- enable the FPGA's
  internal weak pull-ups in the `.qsf` rather than reworking.

## A schematic-readability wart

`J4`/`J5` (the 2x22 breakout headers) carry pin names from a different symbol
library than the module symbol `U2`, so the schematic shows `J4.23` *named* `5V`
sitting on the `3V3` net, and `J5.25` *named* `GND` on the SD card's `CLK` net.
Connectivity is by pin number and the board demonstrably works, so this is
cosmetic -- but it makes the schematic actively misleading to read. Worth
renaming before any respin.

## M9K inference

Measured on this device, because it decides how the boot ROM is built:

| read style | result |
|---|---|
| `mem.readSync(addr)` | inferred as M9K (the w65c02 glue uses 8,192 memory bits) |
| `mem.readAsync(addr)` | LUTs -- the w65c02 bootstrap burns 1,166 LEs on 4KB |

So the boot ROM gets a registered read and the extra cycle is absorbed in
`/DTACK`. EP4CE6 has 276,480 memory bits, so an 8KB 16-bit-wide ROM is 24%.

## The SPI clock ceiling is set by the MISO synchroniser, not by the card

The SD card's own limit is 25MHz, and picking a rate near it would be wrong on
this design for a reason worth writing down because it generalises to any
synchronised SPI input.

MISO comes out of the card and is genuinely asynchronous to `clk50`, so it goes
through `BufferCC` -- two flip-flops, 40ns. Sampling happens on the rising edge
of SCLK, as mode 0 requires, and the value visible *there* is the pin's level
40ns earlier. So the card's output has to be settled 40ns before each rising
edge: it gets `half-period - 40ns` after the previous falling edge to drive the
next bit.

At 12.5MHz the half-period **is** 40ns, so that budget is exactly zero. This is
not a theoretical worry. Initialisation at 391kHz worked perfectly and every
single 12.5MHz transfer failed. 50MHz/16 = 3.125MHz gives a 160ns half-period
and so 120ns of budget, comfortably past anything a card needs.

The throughput cost is close to nothing, which is the part that makes this an
easy call: the bottleneck is not the SPI clock but the CPU's polled byte loop,
about 3.2us per byte against 2.56us for the transfer itself at 3.125MHz. The
card is already waiting for the 68000.

**What did not work:** sampling on the falling edge instead. It looks like it
should fix the budget problem -- the value seen at the falling edge is the pin
as it was at the rising edge, where the card holds it stable -- and on hardware
it made things worse, stopping initialisation from working at all. Recorded as a
dead end rather than explained, because the rate fix makes the edge question
moot.

## A card that stops answering

`R1 = FF` from every command means the card is not driving MISO, which is what
a **deselected** card looks like. It is worth separating from the other failure
it resembles: a card interrupted part-way through sending a data block goes on
driving MISO and ignores commands until that block has been clocked out of it,
and *that* one shows up as `R1 = 00`, survives CS being deasserted, and survives
reconfiguring the FPGA -- because the card's own power never went away.

`sdinit` therefore clocks 520 bytes with CS high before CMD0, enough to flush a
512-byte block plus its token and CRC, at a cost of 13ms once at startup. Error
paths in `sdread`/`sdwrite` also clock two bytes after releasing CS so a card
mid-transfer lets go instead of poisoning the next command.

Neither helps against `FF`. The card that produced it had to have its own
**power** removed, and the thing to know is where that power comes from:

> Power for the whole board comes from the **CoreEP4CE6 module**, not from
> either USB-C connector. The UART bridges are powered from their own VBUS, so
> `/dev/ttyUSB0` stays up and the board looks alive while the card's 3.3V has
> never been interrupted.

Reconfiguring the FPGA over JTAG therefore does **not** reset the card, and
neither does unplugging the UART. Switching the module off and on did, and the
card has initialised reliably every time since. So `R1 = FF` on this board means
"the card needs a power cycle at the module", and it is worth trying that before
suspecting the wiring -- the JTAG and serial paths both stay up across it, which
is exactly what makes it an easy thing to overlook.

## "JTAG chain broken" plus a silent UART means the module is off

Worth writing down because it sent us looking at the configuration flash when
nothing was wrong with it. With the CoreEP4CE6 switched off:

- `jtagconfig` still lists the USB-Blaster -- the cable is bus-powered from the
  host -- but reports `Unable to read device chain - JTAG chain broken`, and
  `quartus_pgm` fails with `Can't scan JTAG chain. Error code 87`.
- The serial side is silent. An unconfigured or unpowered FPGA leaves `txd`
  floating, which the weak pull-up holds at the idle level, so it looks exactly
  like a board that is running and has nothing to say.

So the two symptoms together are diagnostic, and neither is on its own. The
tell-tale that distinguishes "module off" from "design broken" is the cable
being visible while the chain is not.

One useful side effect: `/dev/ttyUSB0`'s timestamp changes on every module power
cycle, because the bridge re-enumerates. A fresh timestamp is therefore reliable
evidence that the board really did lose power, which is otherwise hard to
confirm remotely.

## Rebuilding the card's partition table from the board

Early versions of `cmd_i` zeroed the whole of sector 0, which destroyed the
MBR -- the FAT32 volume itself was untouched, but with no partition table
nothing would mount it. Worth recording how it was put back, because it needed
no host tooling at all and the same recipe applies to any card whose table is
lost.

Everything needed is in the volume's own BPB, which was still readable at LBA
8192:

```
> R 2000 102000
> M 102000
102000: EB 58 90 4D 53 44 4F 53 35 2E 30 00 02 20 20 00  .X.MSDOS5.0..  .
> M 102010
102010: 02 00 00 00 00 F8 00 00 3F 00 FF 00 00 00 00 00  ........?.......
> M 102020
102020: 00 B0 A3 03 38 3A 00 00 00 00 00 00 02 00 00 00  ....8:..........
```

That gives 512 bytes/sector, 63 sectors/track and 255 heads (offsets 24 and 26),
and `totSec32` = `0x03A3B000` = 61,026,304 sectors at offset 32. Finding the VBR
at 8192 gives the partition's start. So the entry is:

```
00           not the active partition
82 03 00     CHS start for LBA 8192 at 255 heads / 63 sectors:
             head 130, sector 3, cylinder 0
0C           type: FAT32 with LBA addressing
FE FF FF     CHS end, maxed out -- the volume is far beyond CHS range
00 20 00 00  LBA start 8192
00 B0 A3 03  61,026,304 sectors, straight out of totSec32
```

and it goes in with three monitor commands, read-modify-write so the boot
header in the same sector survives:

```
R 0 100000
D 1001BE 00 82 03 00 0C FE FF FF 00 20 00 00 00 B0 A3 03
D 1001FE 55 AA
W 0 100000
```

The CHS fields are vestigial for a type-`0C` partition -- Linux and Windows both
address it by LBA -- but some tools still complain if they are absurd, so they
are computed properly rather than zeroed.

## The microSD card-detect switch is active low

The socket is unmarked and no datasheet for it was to hand, so the SPI status
register simply exposes the raw pin level and the polarity was established by
looking at it both ways:

| slot | `C` reports |
|---|---|
| card inserted | `card-detect pin reads 0` |
| empty | `card-detect pin reads 1` |

So the switch pulls the pin **down** on insertion, and the FPGA's internal weak
pull-up supplies the high when the slot is empty -- the board has no pull-up of
its own, which is why the `.qsf` sets `WEAK_PULL_UP_RESISTOR` on `sdCd`.

`sdinit` now short-circuits on it. That is not just tidiness: with an empty slot
the old code spent 13ms flushing and then ten CMD0 retries that could only
fail, and reported `init failed, R1 = FF` -- which is indistinguishable from a
card that is present but broken. It now says `no card in the slot` immediately.

This was found by accident, when the card had been left sticking out of the
socket far enough not to make contact. Worth knowing as a symptom in its own
right: a card that is *nearly* in reads as an empty slot rather than as a
failure.

## C is usable on this board, with one trap worth knowing

`gcc-m68k-linux-gnu` (Debian 14.2) compiles freestanding code for this CPU
properly. `-m68000` is a real target (`-mcpu=68000`), not an approximation: it
knows the 68000 has no 32-bit multiply or divide and emits calls to `__mulsi3`
and `__udivsi3` rather than `muls.l` / `divu.l`.

**The trap:** `m68k-linux-gnu-gcc -print-multi-lib` reports a single multilib
(`.;`), because Debian's m68k port baseline is the 68020. So there is exactly
one libgcc, and it is not built for the 68000. In practice that turns out to be
safe, but by luck rather than by design, and it was checked rather than assumed:

- `__mulsi3`, `__udivsi3`, `__divsi3`, `__modsi3`, `__umodsi3` are **hand-written
  assembly** (`lb1sf68.S`) using `muluw` and `divuw` -- 16x16 multiply and 32/16
  divide, both 68000 instructions -- with shift-and-subtract for the wide cases.
  68000-safe regardless of the multilib's default CPU.
- The compiled-C helpers that were spot-checked (`__ashldi3`, `__lshrdi3`, the
  64-bit shifts) also came out free of 68020 instructions.

Since that is luck, `cDemo` scans the linked image for 68020-only opcodes and
fails the build if it finds any. The alternative is an illegal-instruction
exception on hardware a long way from its cause.

One subtlety in writing that scan: **`%a0@(0,%d1:l)` is legal on the 68000.**
The brief-format extension word has always had a word/long bit for the index
register; what the 68020 added was the *full* extension word -- base
displacement, memory indirect, and the scale factor. So the thing to flag is the
scale (`:l:4`), not `:l`. A scan that looks for `:l` rejects correct code.

Measured result: `chello.c` compiled `-Os` is **215 bytes**, against 230 for the
equivalent hand-written `hello.S`. GCC's 68000 code generation is not a
compromise at this scale.

## Three ways C goes wrong on a 68000, and the build-time guard

Each of these was found by a failure on hardware, each is silent at compile time, and each is
now rejected by `tools/check68000.py`, which every C image runs through. They are worth stating
together because they share a cause: **GCC's m68k backend targets the m68k family, and the plain
68000 is the family's awkward member.** Debian's single multilib is built for the 68020 baseline.

### 1. The optimiser undoes alignment-safe loads

FatFs reads multi-byte on-disk fields through byte-assembly helpers -- `ld_16` is literally
`rv = ptr[1]; rv = rv << 8 | ptr[0];` -- precisely so that it never performs an unaligned word
access. GCC recognises that pattern as a byte-swapped load and replaces it with a single
big-endian word load:

```
100a1c:  cmpiw #2,%a2@(55)        <- 55 is odd; the 68000 takes an address error
```

Arithmetically identical, and legal on a 68020, which handles misaligned word access. The gate
is **`-fexpensive-optimizations`**, so `-Os -fno-expensive-optimizations` fixes it and costs
about 310 bytes in a 5KB object. Found at `-Os` and `-O2`; absent at `-O1` and `-O0`.

### 2. libgcc's modulo helpers branch with a 68020 instruction

The 68000 has no 32-bit divide, so GCC emits calls to `__udivsi3`, `__umodsi3`, `__divsi3` and
`__modsi3`. The arithmetic in libgcc's versions is genuinely 68000-safe -- `muluw` and `divuw`
with shift-and-subtract. The calls are not:

```
101e44:  61ff           bsr.l  __udivsi3
```

`61FF` is BSR with a 32-bit displacement, a 68020 encoding. On a 68000 it decodes as BSR with an
8-bit displacement of -1 and branches to an **odd address**, taking an address error inside a
routine that looks blameless. `__udivsi3` and `__mulsi3` are leaf functions and come out clean,
which is exactly why spot-checking those two passed; `__umodsi3` and `__modsi3` call them.
`firmware/dos/m68kdiv.c` provides all four so libgcc's are never linked.

### 3. `char` is signed on m68k and unsigned on ARM

Code that is portable in practice because it has only ever run on ARM can depend on that without
anyone noticing. `-funsigned-char` is in the standard flags for this board. On the FatFs long
filename path it moved the failure rate from 3-in-6 to 1-in-8, so it was part of a real bug
rather than a precaution.

### The guard

`tools/check68000.py` scans the linked image for all four signatures: 68020-only opcodes, the
`61ff`/`60ff` long branches, branches to odd targets, and word or long accesses at an odd
displacement. One subtlety cost a false positive and is worth repeating: **`%a0@(0,%d1:l)` is
legal on the 68000.** The brief-format extension word has always had a word/long bit for the
index register; what the 68020 added was the full extension word, including the scale factor. So
the check looks for the scale (`:l:4`), not for `:l`.

## FatFs on this board, and why long filenames are off

ChaN's FatFs R0.16 is vendored in `firmware/dos/lib/fatfs/`, the same version the
atari800-spinalhdl RP2040 supervisor uses, so both projects stay on one copy. It is a good fit
for a 68000: it is endian-neutral and alignment-safe by construction, every multi-byte field
going through the byte-assembly accessors above, and `objdump` finds no cast of a sector buffer
to a wider type anywhere in its 7,249 lines.

The port is `firmware/dos/diskio.c`, five functions, structurally identical to the RP2040's.
Read-only (`FF_FS_READONLY 1`), one volume, 512-byte sectors, no exFAT.

**Long filenames are disabled, and that is an open bug rather than a preference.** With
`FF_USE_LFN 1`, rebuilt cleanly, the test fails intermittently -- 3 of 6 runs -- and the symptom
*moves when unrelated code is added*, which is the signature of an out-of-bounds access or an
uninitialised value rather than a logic error. Observed symptoms, in the order they appeared as
instrumentation was added: a single byte of `.text` corrupted at a fixed image offset;
`FR_DISK_ERR` from `f_open`; `FR_NO_FILE` from `f_open`; `FR_INVALID_OBJECT` from `f_read`.

What is ruled out:

- **The bus and the memory.** `firmware/dos/sdstress.c` runs 60 memory passes, 200 sector reads
  and 200 interleaved passes, checksumming its own code every time: zero errors.
- **The loader.** The image is verified byte-for-byte in SRAM before each run.
- **My driver and libc.** The stress test exercises both heavily with no corruption.
- **The three compiler traps above**, all guarded.

What is suggestive: `Fsid`, the static volume id that `validate()` checks, sits immediately
after `LfnBuf` in `.bss`, which explains why corruption surfaces as `FR_INVALID_OBJECT`. The
bounds arithmetic in `create_name` is correct, though -- `di >= FF_MAX_LFN` is tested before
`lfn[di++]`, so the maximum index is 255 in a 256-entry buffer -- so a simple off-by-one there
is not the answer.

With `FF_USE_LFN 0` the same test passes 8 of 8. Files created with long names are still
reachable by their 8.3 alias, which for a DOS is thematically appropriate anyway.

**Next step when this is picked up:** a bus watchpoint in the FPGA. The bus-spy infrastructure
already exists; a variant that captures a window of cycles ending at a write to a nominated
address would name the writing instruction directly, which is the one thing software
instrumentation cannot do from inside.

## Remapping RAM to zero: the two things that bite

The design is in the README. Two practical notes that are easy to get wrong.

**The vector table lands exactly where loaded images used to go.** The table is at `$000000`,
which is the same 256 cells as `$100000`, which was every image's load address. The first boot
after the remap worked perfectly and then the SD boot loaded `hello.bin` straight over the
vector table -- and because `hello.bin` ran fine and returned, nothing looked wrong until
`M 0` showed `48 E7 FF FE` where the initial SSP should be. The fix is a `USERBASE` of
`$101000` enforced by every range check in the ROM: the loader, the SD boot header, the
sector read/write destination and the install command.

The `T` command needed the same treatment, less obviously. `sramtest` fills the whole chip with
address-as-data, which is correct on the boot pass -- it runs *before* the table is copied in --
but would wipe the live vectors if rerun from the monitor afterwards. It now takes its start
address in `%d0`: `SRAMBASE` at boot, `USERBASE` from the `T` command.

**The decode costs timing.** Worst-case setup slack went from 8.012ns to 5.484ns when region 0
became conditional and the write-protect comparator went in. Still comfortable at 50MHz with
273 of 6,272 logic elements, but it is the largest single step this design has taken and worth
watching if the CPU clock is ever raised.

One pleasant consequence worth knowing: because `$000000` and `$100000` are the same memory, an
image linked for a zero-based map runs correctly when loaded through the `$1xxxxx` window, and
its absolute references resolve to the same cells either way. That makes migrating to a
conventional zero-based memory map a linker-script change rather than a flag day.

## DOS_READ: what is ruled out

> **Closed.** The cause was the SRAM corrupting itself -- see "DOS_READ, closed: it was the SRAM"
> at the end of this file. This section stays as the record of the elimination; the staging it
> describes is kept for the design reason only.

Worth recording in detail, because the next person to look at it should not repeat the
elimination. The symptom is that `DOS_READ` -- the only system call that reaches FatFs -- returns
a short count, or the right answer, or crashes with a wild PC, **depending on the layout of the
calling program**. Adding one `puts` to `cat.c` moved it between all three.

Proven correct, each by direct measurement rather than inspection:

1. **Argument passing.** A probe inside the dispatcher printed `a0=00120370 d2=00000100` --
   precisely the buffer address and count the program passed. The register frame is not skewed.
2. **The register frame's layout.** Had it been off by one slot, `DOS_PUTC` would read `%d0`
   where it wants `%d1` and print NULs. It prints the right characters.
3. **The per-character output path.** Ten characters through ten separate traps emerge as
   `0123456789`, every run. So neither the trap entry, the dispatcher, `con_putc` nor the UART
   loses output under rapid syscall traffic.
4. **The dispatcher itself.** A stubbed `DOS_READ` that `memcpy`s a known string in place of
   calling FatFs returns the right count and the right bytes, indefinitely.
5. **The data actually arriving.** After a short-count run, the ROM monitor shows the *complete*
   `54 65 73 74 20 66 69 6C 65 0A` in the program's buffer. FatFs wrote all ten bytes; the count
   it returned was what went wrong.
6. **The bus and memory.** `firmware/dos/sdstress.c` runs 460 passes of memory writes, sector
   reads and both interleaved, checksumming its own code each time: zero errors.

So what remains is `f_read` executing inside the trap handler. The stack is nowhere near
exhausted -- roughly 400 bytes deep against 500KB -- and the same `f_read` called from the
shell's own `type` command works perfectly on the same file in the same session.

Two things make a shared root cause with the long-filename bug likely: both are inside FatFs,
both are layout-sensitive, and this target has already produced two independent wrong-codegen
surprises (the bswap rewrite and libgcc's `bsr.l`).

### What the optimisation sweep actually showed

`-O1` was tried, and it appeared to fix it: 3 of 3 runs correct where `-Os` crashed outright. So
was a sweep of individual flags, rebuilding **only** `ff.c` each time:

| flags on ff.c | result |
|---|---|
| `-Os` (baseline) | 0/3 |
| `-O1` | 3/3 |
| `-Os -fno-strict-aliasing` | 3/3 |
| `-Os -fno-tree-vrp` | 3/3 |
| `-Os -fno-ipa-sra -fno-ipa-cp -fno-ipa-icf -fno-ipa-vrp` | 3/3 |
| `-Os -fno-store-merging` | 0/3 |
| `-Os -fno-caller-saves` | 0/3 |
| `-Os -fno-tree-pre -fno-code-hoisting` | 0/3 |

That looks like a strict-aliasing violation, and it is **not**. Carrying
`-fno-strict-aliasing` into the real build and retesting properly gave **1 of 8**. Every
apparent fix in that table was a layout coincidence: each flag changes `ff.o`'s size, which
moves everything after it. A three-run sample is far too small for a bug this layout-sensitive,
and the table is kept here as a warning rather than as a result.

The clue that did mean something came from running the same read ten times in a row: **the first
read after loading the program succeeded and every one after it short-counted identically.**
Combined with the shell's own `type` command being correct 100% of the time against the same
file in the same session, the distinguishing factor was the destination -- a pointer into the
program's space rather than into the DOS's own data.

### The fix, and what it is not

`DOS_READ` now reads into a 512-byte buffer the DOS owns and copies out to the caller, chunked
so a request larger than the staging buffer still works. Ten consecutive runs correct, with
`type` interleaved.

This is **containment, not a root-cause fix**, and worth labelling as such so nobody later
mistakes it for an explanation. What it does have going for it beyond making the symptom go away
is that it is the right shape: the filesystem layer should never see a user pointer, and now it
cannot.

The long-filename bug is untouched by this and remains disabled.

**Still untried:** the FPGA bus watchpoint. It is the only instrument that can name a writing
instruction from outside the CPU, and both remaining mysteries -- the LFN failure and whatever
underlies this one -- are writes that software instrumentation has not been able to catch in the
act. The bus-spy infrastructure already exists to build it on.

## Building the debugger: the three things that had to be measured

All three were wrong on the first attempt and all three are the kind of detail no amount of
reading the RTL would have caught.

**1. The command parser executed the previous command.** `dbgCmd` is a register, and assigning it
and testing it in the same cycle reads its OLD value -- registers do not update until the cycle
ends. Every command silently did whatever the one before it did, which presented as the debugger
never answering a break at all. `dbgExec` is now a registered pulse, so execution happens one
cycle later with `dbgCmd` and the argument bytes settled.

**2. `readAsync` on the trace ring would not fit.** 256 records of 64 bits as LUTs is 16,384
registers, and Quartus says so in as many words: "cannot convert all sets of registers into RAM
megafunctions". This is the same `readSync` => M9K / `readAsync` => LUTs lesson the boot ROM
taught, and the one-cycle latency costs nothing because `dbgSent` only advances when a byte is
handed to the transmitter -- once every 87us, which is over 4000 clk50 ticks.

**3. Where in the bus cycle to capture, which took two goes.** At 6.25MHz a clock is 160ns: /AS
falls at S2 and rises at S7, so it is low for about 400ns of the 640ns cycle and `cycleActive`,
two BufferCC stages behind it, is true for about 20 ticks of clk50.

- Tick 6, which the bus spy uses, is **too early for a write**: the 68000 asserts /UDS and /LDS a
  full clock after /AS, so both read as deasserted and a byte write is indistinguishable from a
  word one. The first working trace showed exactly that -- `--` in the size column.
- Tick 20 fixed the strobes and then traced almost nothing, because 20 is the very end of the
  window and most cycles never reach it. The symptom was a trace containing one record: the
  stalled cycle, which is held indefinitely and therefore always reaches any count.
- Tick 12 is the middle, and correct.

`waitCount` cannot be used for this at all -- it is 3 bits and saturates at 7, i.e. 140ns.

**Also worth knowing:** `x` (detach) must not clear `dbgMode` in the same cycle it schedules its
acknowledgement, because the send is gated on `dbgMode` and the host then sees the detach fail.
The exit is deferred until the last byte has drained.

## Stopping the clock IS allowed on this part -- and the family manual will tell you otherwise

This one is a trap, because the two documents disagree and the more general one is the one you
reach for first.

The **M68000 Family User's Manual**, §3.9 CLOCK (CLK), says:

> "The clock input should not be gated off at any time, and the clock signal must conform to
> minimum and maximum pulse-width times listed in Section 10 Electrical Characteristics."

and §10 gives `Frequency of Operation` as 4.0-8.0, 4.0-10.0, 4.0-12.5, 8.0-16.7 and 8.0-20.0 MHz
across the speed grades -- a non-zero minimum. Taken alone, that rules out clock-stepping, and
this project believed it for a while.

The **MC68SEC000 datasheet** says the opposite for this part, under Power Management:

> "Static design allows for stopping the processor clock"

and in LOW-POWER MODE:

> "The MC68SEC000 provides static low-power operation. While in low-power mode, power consumption
> is reduced to its quiescent value while maintaining the internal state of the processor."

The family manual's wording describes the older NMOS parts and was not revised per-variant. The
lesson is to check the **part** datasheet before concluding something is out of spec from the
family manual -- the reverse of the usual instinct, which is to trust the thicker document.

**Measured on this board**, which is better than either: the clock was stopped for five seconds,
the bus state read back byte-identical across two samples several seconds apart, single clock
half-cycles were then stepped, and after restarting, the monitor read the vector table correctly
from both `$000000` and `$E00000`. State survives a stopped clock on this chip.

### The addendum settles it: f(min) = 0 MHz

`M68000UMAD/AD` turned up, and its Electrical Characteristics table gives the specification the
product brief omitted:

```
Frequency of Operation    f     0   10.0  |  0   16.7  |  0   20.0   MHz
```

**Minimum zero, for every speed grade.** That is fully static operation stated as an AC
specification rather than as marketing copy, and it also settles a question this project had
left open: the 6.25MHz the board runs the CPU at is comfortably in spec, where the family
manual's 4MHz minimum had made it look marginal.

### Parking the clock low was right, and for the documented reason

§2.4 gives the recommended low-power procedure, and both transitions happen on the same clock
phase:

> "...will stop the processor clock **on the first falling edge** of the system clock after the
> bus cycle that reads the immediate data of the STOP instruction."

> "Assert the RESTART signal. This will cause the processor's clock to start **on the next
> falling edge** of the system clock."

So the clock is meant to rest low, which is what the debugger does -- it lets a high phase finish
before holding. That had been a judgement call made in the absence of the document; it happens to
match.

The addendum also warns about *how* the clock is gated:

> "be careful that runt clocks and spurious glitches are not presented to the MC68SEC000"

and, for the restart:

> "The system clock must be stable before the RESTART signal is asserted to prevent glitches in
> the clock. An unstable clock can cause unpredictable results in the MC68SEC000."

This design cannot produce a runt pulse, and that is structural rather than lucky: `cpuClk` is a
register that only ever changes when the `clk50` divider reaches its terminal count, so every
pulse is a full width by construction. Gating a clock with a combinational AND -- the obvious
implementation -- is exactly what produces the runts being warned about.

### The /DTACK timing, now with a number against it

The glue asserts /DTACK once a settling counter reaches 3, i.e. 60ns into the cycle, chosen by
reasoning about the M9K's one-tick registered read rather than from a specification. The
addendum's AC table puts a figure on how much margin that leaves:

```
47   Asynchronous Input Setup Time    5  --  |  5  --  |  5  --   ns
```

Five nanoseconds, for every speed grade, and the notes to the table confirm /DTACK is one of the
signals it governs: "If the asynchronous input setup time (#47) requirement is satisfied for
DTACK, the DTACK asserted to data setup time (#31)..." So /DTACK at 60ns against a 5ns
requirement, with the CPU sampling it at the end of S4 around 240ns in, is not close to anything.

That also means the debugger's freeze is sound for the same reason: a watchpoint sets `freeze`
at the settling point, which is hundreds of nanoseconds before the CPU looks at /DTACK, so the
CPU genuinely stalls on the offending cycle rather than one later.

### Two ways this debugger deviates from the documented method

Both are deliberate and neither has caused trouble, but they should be known.

**It stops the clock at an arbitrary point.** The documented procedure is software-cooperative:
TRAP into supervisor mode, write to a chosen "low-power address" which external circuitry detects
from A23-A0, R/W and FC2-FC0 = 101, then execute `STOP`, with the external circuitry counting bus
cycles and halting the clock after the STOP's immediate-data fetch. The CPU is therefore
quiescent when the clock stops, and Motorola says that path "will be routinely tested as part of
the MC68SEC000 test vectors". Stopping wherever the host happens to ask is outside that tested
path. It has worked every time here -- five seconds stopped, bus state byte-identical across
samples, correct execution afterwards -- but "works" and "specified" are not the same claim.

**The data bus can float while stopped.** The addendum notes:

> "While the MC68SEC000 is in the low-power mode, all inputs must be driven to VDD or VSS, or
> have a pull-up or pull-down resistor."

Stopped mid-cycle, something is driving D15-D0 -- the SRAM, the FPGA or the CPU itself. Stopped
*between* cycles, nothing is. The purpose of that note is current consumption rather than
correctness: a floating CMOS input sits in its linear region and draws current, which is what
ruins a 2uA quiescent figure. For a debugger holding the CPU for seconds it does not matter, and
it is not what the 0.5uA sleep-mode number is being measured against. It would matter if this
board ever used low-power mode for real, which would want the documented TRAP/STOP path anyway.

Both freeze mechanisms are implemented, because they catch different things. Withholding /DTACK
stops the CPU inside a bus cycle, which is what a watchpoint wants: it stops exactly on the
offending cycle with the address, data, FC and strobes held. Stopping the clock stops it
anywhere, including between cycles and during internal execution, which /DTACK cannot reach.

## Documentation: what we have, what is missing, and the order numbers

The MC68SEC000 is long obsolete and the data is genuinely hard to find -- NXP's datasheet URL
404s and the mirrors block automated fetches -- so the document identities are recorded here
rather than the search being repeated. The numbers come from the DOCUMENTATION table in the
datasheet itself.

**Have, and quoted from in these notes:**

| document | number | what it settled |
|---|---|---|
| MC68SEC000 Product Brief, 1996 | `MC68SEC000/D` | "Static design allows for stopping the processor clock"; low-power mode "maintaining the internal state of the processor"; 10/16/20MHz grades |
| M68000 Family User's Manual Rev 8 | `M68000UM/AD` | FC2-0 encodings; the asynchronous bus handshake; §3.9's clock warning and §10's 4MHz minimum, both of which turned out to describe the NMOS parts rather than this one |

| Addendum to the M68000 User's Manual Rev 8 | `M68000UMAD/AD` | `Frequency of Operation f = 0` to 10/16.7/20MHz, i.e. fully static as an AC spec; §2.4's low-power procedure, which stops and restarts the clock on **falling** edges; the runt-clock and clock-stability warnings |

| M68000 Family Programmer's Reference Manual | `M68000PM/AD` | BSR's Long size is "(MC68020, MC68030, MC68040 only)"; MOVEQ's bit 8 must be zero; Figures B-1 and B-2, the exception stack frames |

**Nothing outstanding.** All four documents the datasheet lists are now to hand.

### Three claims this project made from reasoning, now confirmed from the PRM

Each of these was load-bearing -- a fix or a build-time check was built on it -- and each had been
derived rather than looked up.

**`61FF` is BSR with a 32-bit displacement, and it is 68020-only.** The BSR entry gives

```
Attributes:   Size = (Byte, Word, Long*)
              *(MC68020, MC68030, MC68040 only)

  15 14 13 12 11 10  9  8   7 6 5 4 3 2 1 0
   0  1  1  0  0  0  0  1     8-BIT DISPLACEMENT
          32-BIT DISPLACEMENT IF 8-BIT DISPLACEMENT = $FF
```

So on a 68000 the Long form does not exist and `61FF` is read as an 8-bit displacement of $FF,
i.e. -1, branching to PC+2-1 -- an odd address, hence an address error. That is exactly the
failure libgcc's `__umodsi3` produced and the reason `firmware/dos/m68kdiv.c` exists.

**MOVEQ requires bit 8 clear**, so `$7F02` is not a MOVEQ:

```
  15 14 13 12 | 11 10 9 | 8 |  7..0
   0  1  1  1 | REGISTER| 0 |  DATA
```

`$7F02` has bit 8 set, so it is a genuinely illegal instruction -- which is what the
`v=04 ... op=7F02` report during the DOS_READ hunt actually meant.

**The exception stack frames are what the ROM assumes.** Figure B-1, Group 1 and 2: status
register at `0(sp)`, program counter at `2(sp)`. Figure B-2, Bus or Address Error: special status
word at `0(sp)`, access address at `2(sp)`, instruction register at `6(sp)`, status register at
`8(sp)`, program counter at `10(sp)`. Both match `exc_handler` and `exc_group0` exactly.

### And one capability the PRM handed over

Figure B-2's special status word was being printed nowhere, and it carries R/W in bit 4 -- "WRITE
= 0, READ = 1" -- plus the function code in bits 2-0. So a bus or address error can say whether
the faulting access was a read or a write and which address space it was in, which is most of the
way from "something went wrong near this address" to knowing what did it. `exc_group0` now
decodes it:

```
> D 0 FF
BUS/ADDRESS ERROR v=02 sr=2708 pc=00E002E6 addr=00000000 on a WRITE fc=5 op=FFE8

> G 101
BUS/ADDRESS ERROR v=03 sr=2700 pc=00E00306 addr=00000101 on a read fc=6 op=4DF9
```

The first is the vector-table write protection firing: a write, function code 5, supervisor data.
The second is a jump to an odd address: a read, function code 6, supervisor program -- an
instruction fetch.

The datasheet PDF itself is deliberately **not** committed: the repository is public and it is a
Motorola/Freescale copyright document. The facts drawn from it are quoted above with their source
named, which is what the project actually needs.

## Reconfiguring from flash without a power cycle

`sbt reloadFromFlash`. Altera's JTAG instruction set includes PULSE_NCONFIG, which pulses nCONFIG
internally and so restarts configuration from whatever MSEL selects -- on this module active
serial, i.e. the EPCS16. Cyclone IV's instruction register is 10 bits and PULSE_NCONFIG is
0000000001, so the whole operation is `device_ir_shift -ir_value 1` through the Quartus JTAG Tcl
API. The device leaves the chain while it reconfigures, so the calls after the shift are each
tolerated rather than checked.

This is worth more than the convenience, because of a gap it closes. A JTAG `.sof` download proves
nothing about what is in flash. Worse, writing the flash *leaves the Serial Flash Loader in the
FPGA* -- after `configFlashM68kGlue` the device is not running your design at all, so testing it
at that point tells you nothing either. Only a reconfiguration from flash demonstrates that the
bitstream in flash is the one you intended, and until now that needed physical access to the
power switch.

Verified end to end: `configFlashM68kGlue` wrote and verified the EPCS, which left the SFL in the
FPGA; `reloadFromFlash` then brought up the design from flash, with the whole standalone boot
visible on the UART

```
pass
vector table in ram; rom at E00000
booting from sd... ok
hello from SRAM, running at 101000
sum 1..100 = 13BA
boot image returned
>
```

and the debugger answering a break afterwards. Since the design could only have reached the FPGA
from the EPCS, that is proof the flashed bitstream is the current one.

## Hunting DOS_READ with the debugger: what it disproved

> **Closed.** Everything below was right about what the fault was not. What it was -- the SRAM
> damaging its own contents -- is in "DOS_READ, closed: it was the SRAM" at the end of this file.

The short answer is that the containment committed in 431e7cb was built on a diagnosis that does
not hold, the underlying fault is intermittent, and it has not reproduced since. No fix is
claimed. What follows is the evidence, because the next attempt should not start from the wrong
premise again.

**The stated trigger is not the trigger.** `DOS_READ_RAW` was added as a diagnostic twin of
`DOS_READ` that hands FatFs the *caller's* pointer instead of staging through DOS memory, with
both paths in ONE binary so that comparing them does not also compare two code layouts -- which
is how this hunt went wrong the first time. Against the same ten-byte file it measured 10/10 and
8/8 correct, byte count and `fptr` and `objsize` all right, reported from inside the DOS so the
program under test is never perturbed. A destination in the program's address space does not
cause a short count.

**The real fault corrupts the PC, not the code, and it is intermittent.** Restoring the exact
pre-staging source (`git checkout 431e7cb^`) with `cat.bin` byte-identical gave three different
failures in a row:

| | |
|---|---|
| `EXCEPTION v=04 pc=00102162 op=00CE` | illegal instruction -- but `$102162` is the *displacement word* of the `bcs.w` at `$102160`, so control landed partway through a valid instruction |
| `BUS/ADDRESS ERROR v=03 pc=00101682 addr=0010177D on a read fc=6` | instruction fetch at an odd address, one byte below a legitimate target, popped by the `rts` at `$101680` |
| wild execution at `$17EFF2`-`$17F006` | the CPU fetching the boot ROM's address-as-data SRAM test pattern as code, looping until it made an odd access and took an address error |

Two things were then established that rule out whole families of explanation. The code was **not**
corrupted: `M 102158` showed `FF FF DE 83 DE 80 B4 87 65 00 00 CE`, matching the ELF exactly,
identical before and after the crash. And the build is **not** a 68020-contamination case:
`check68000.py` reports clean, and there is no `61ff` anywhere in the image, so this is not
another instance of the libgcc long-branch problem that `m68kdiv.c` fixed.

Then it ran 15/15 clean across restarts with a wild-fetch trap armed, and has not failed since.
The only change between the failures and the successes was the FPGA bitstream, which does not
touch the CPU bus interface -- so the honest conclusion is that this is an intermittent fault
whose trigger is not yet identified, and that chasing it while it will not reproduce is how the
first hunt produced three false fixes off three-run samples.

**The trap that will catch it** is left documented rather than guessed at next time. A wild jump
cannot be caught by an address range alone, because the stack lives in the same high SRAM and
generates far more traffic; it needs the function code, since a wild fetch is supervisor program
(110) while stack traffic is supervisor data (101):

```
tools/busdbg.py watch 170000 --mask FF0000 --read --fc 6
```

That freezes the CPU on the first instruction fetch anywhere in `$17xxxx`, with 1024 bus cycles
of history behind it.

## Four defects the debugger had, found by using it

Each of these would have quietly invalidated results rather than announcing itself, which is the
argument for shaking an instrument down on a known-good target before trusting it on a real bug.

**It could steal the console from the CPU indefinitely.** Entering debug mode on a serial BREAK
is robust against payload data, but a port open or close can hold the line low for longer than
the 120us the detector needs. Ordinary tool churn therefore put the FPGA in debug mode with
nobody driving it, after which it ate every byte meant for the CPU and the board looked dead.
That cost two experiments. There is now a watchdog: no command for ~335ms and debug mode ends.
It clears `dbgMode` only -- `freeze`, `clkStop` and the watchpoint survive on purpose, because
`catch` arms a watchpoint and detaches deliberately, and halt/step are driven by separate
invocations of the host tool.

**Trace dumps were incoherent whenever the CPU was not frozen.** The readout indexes the ring
from `trWr`, so while capture continued every byte came from a different window and records
interleaved -- visible as sequence numbers running 54, 28, 2, 232, 206, descending by 26 with
wraps, instead of incrementing by one. Capture now stops while the host is attached, which makes
a dump coherent by construction. Two consecutive dumps being byte-identical is the check.

This one mattered: before it was fixed, a trace appeared to show `$DEE0` at `$10215C` and `$6544`
at `$102160` where the ELF had `$DE80` and `$6500`, which read exactly like code corruption and
sent the hunt after a non-existent stray write. `M` from the monitor is what disproved it.

**A full trace dump sent two bytes.** Raising the ring to 1024 entries made the response
2 + 1024*8 = 8194 bytes, which does not fit the 12-bit send counter; it wrapped to 2, so the dump
emitted its header and stopped. Widened to 14 bits.

**`ack` compared a whole chunk against `+`.** After `run` or `detach` the CPU starts talking
immediately, so the acknowledgement legitimately arrives with the CPU's own output trailing it,
and a correct detach was reported as a failure. It now checks the first byte.

Also added while hunting: `--fc` to qualify a watchpoint by address space, `--off` to disarm one
(without which a board left frozen by a watchpoint has no clean recovery), and a 4x deeper ring.

## Long filenames: fixed, and the comparison that made it findable

LFN now works and is enabled. The root cause was mundane and had nothing to do with FatFs:
**`ffunicode.c` was never in the build's source list.**

`ff.c` calls `ff_uni2oem`, `ff_oem2uni` and `ff_wtoupper` from `get_fileinfo` and `follow_path`,
and all three live in `ffunicode.c` -- but only when `FF_USE_LFN` is non-zero. With LFN off
nothing references them, so the omission was completely invisible; turn LFN on and the link
fails. Whatever was done to get past that during the first attempt is the likeliest source of
the "3/6 failures with shifting symptoms" that got LFN disabled.

Measured after adding it: 16/16 cold starts clean, and 8/8 runs of the full shell (`dir`, `type`,
`free`, `?`, `cat` twice) with no failures.

**What made this findable was comparing against atari800-spinalhdl**, where the same FatFs runs on
an RP2040 supervisor. Two facts settled it immediately:

```
416c7302ec4939a8f7a97680d049b576  our ff.c
416c7302ec4939a8f7a97680d049b576  atari800 ff.c
```

Byte-identical. And the two `ffconf.h` differed in exactly two defines -- `FF_FS_READONLY`
(1 here, 0 there) and `FF_USE_LFN` (0 here, 1 there). Same library, same configuration, working
there. So the fault had to be on our side of the line, which is what justified spending time on
the build rather than on the library.

One LFN behaviour worth knowing, because it looks like a bug: `dir` now prints `test.txt` rather
than `TEST.TXT`. That is correct -- with LFN enabled `f_readdir` returns the long name, which
preserves the case the file was created with. A test asserting the 8.3 name will fail against
correct output.

### Why FF_FS_READONLY stays at 1

> **It is 0 now.** `-fno-store-merging` removes the store described here, and a second, worse one
> the checker could not see -- see "Writing to the card" at the end of this file.

Setting it to 0, which would make the configuration identical to the Pico's, is blocked by the
toolchain rather than by choice. `check68000.py` rejects the result:

```
dos.elf: 1 instruction(s) the 68000 cannot execute:
  odd displacement:    103696:	movew #3840,%a0@(11)
```

3840 is `$0F00` and offset 11 is `DIR_Attr`, so this is FatFs's `dir[11] = AM_LFN; dir[12] = 0;`
-- two adjacent byte stores that GCC merged into one **misaligned word store**, which faults on a
68000. It is the same hazard as the `ld_16` merging that `-fno-expensive-optimizations` was added
for, in the other direction, and `-fno-expensive-optimizations` does not prevent it. Write
support would need that addressed first; the checker is what makes it a build failure instead of
an address error somewhere in the SD code.

## The intermittent stack corruption: characterised here, explained later

> **Since explained:** the SRAM corrupting itself, fixed in the glue -- see "The SRAM corrupts
> itself when all 16 outputs switch at once" and "DOS_READ, closed" below. What follows was
> written while it was open, and its measurements stand.

When this was written it was **not fixed**. It is the same fault family as the original DOS_READ
bug and it is documented here in detail because the evidence is expensive to re-gather.

**What it does.** A stack frame's saved registers, saved frame pointer or return address are
replaced by small integers or by values that are not addresses, and the CPU then executes
somewhere arbitrary -- usually the boot ROM's address-as-data SRAM test pattern, which is why the
symptom is so often a Line-A trap or an odd-address fetch a long way from anything real. Observed
signatures, all from this session:

| | |
|---|---|
| `v=0A pc=0010AFB2 op=AFB0` | executing the test pattern; `$10AFB0` holds `$0010AFB0`, so the word at `$10AFB2` is `$AFB0`, which begins with `$A` |
| `v=03 pc=0017FEFC addr=001056F9 fc=5` | executing inside the stack region itself |
| `v=03 pc=001028F8 addr=0017FFFF fc=5` | SP went **odd** -- `$17FFFF` is one byte below the stack top, and a corrupted frame pointer through `unlk` does exactly this |
| `v=03 pc=00102A94 addr=00000009 fc=6` | `follow_path`'s `rts` popped the integer 9 |

**The one case traced to the instruction.** For the last of those, the 1024-cycle ring showed
`follow_path` storing an incrementing counter through `%sp@(64)`:

```
195 $102AFE  movel %d0,%sp@(60)    ->  $17FDF6   inside the frame
201 $102B06  movel %d0,%sp@(64)    ->  $17FDFA   the return address
204 $17FDFA $0000  WR
205 $17FDFC $0007  WR
```

with successive iterations writing `$0006, $0007, $0008, $0009`.

**The first reading of this was wrong and is corrected here.** It looked like the store was
overrunning the frame, and that was written up as the compiler's idea of SP disagreeing with the
actual SP. Re-deriving the frame base from the same trace says otherwise. Two words are pushed at
`$102AF4`/`$102AF6` and not popped until `$102B16`, so at the store SP is `base-4`:

```
SP at the %sp@(60) store  = $17FDF6 - 60 = $17FDBA   =>  base = $17FDBE
  saved registers  base+0..43 = $17FDBE..$17FDE9
  locals          base+44..63 = $17FDEA..$17FDFD
  RETURN ADDRESS      base+64 = $17FDFE
%sp@(64) with SP=$17FDBA     ->  $17FDFA = base+60 = the LAST LOCAL, in bounds
```

So the store is **correct**. The anomaly is at the other end: the epilogue's
`moveml %sp@+` was observed reading from `$17FDBA`, which is `base-4`. The epilogue ran with SP
four bytes below the frame base -- so `moveml` restored the registers from the wrong place,
`lea %sp@(20),%sp` landed four short, and `rts` popped a local (the counter, value 9) instead of
the return address.

That is a **stack imbalance on some path**: four bytes pushed and not cleaned up before the
function returned. Which path is not established, because the full control-flow graph of this
inlined region was never dumped.

### Why this is probably not a compiler bug, and what the intermittency implies

The decisive argument is that **it is intermittent on identical bytes**: 1 run in 9, 2 in 3,
3 in 12, varying run to run on the same binary. Code generation is deterministic -- a miscompiled
sequence fails every time that sequence executes -- so a defect on a commonly-taken path is ruled
out by observation alone. GCC's m68k backend is thirty-five years old and a basic stack-accounting
error on a common path would break everything rather than one run in nine.

What the evidence IS consistent with is narrower and worth stating precisely:

1. **A rarely-taken path that has a stack imbalance.** This would be intermittent *and* a real
   code defect. It needs something to make the path rare, and this board has an obvious candidate:
   the SD transport has measured marginality (it had to be de-rated from 12.5MHz to 3.125MHz), so
   an occasional retry or error path inside the SD or FatFs layers would be taken rarely and
   non-deterministically. This is the hypothesis most worth testing next.
2. **A hardware or bus-integrity fault** affecting stack memory or the SPI engine.

Both predict the same observable, so the next step is to distinguish them rather than to change
the compiler -- and switching toolchains tests (1) only as a side effect while changing everything
else at once.

**A hypothesis that was tested and refuted.** If SP-relative addressing is the problem, a frame
pointer should avoid it. `-fno-omit-frame-pointer` does remove every `%sp@(6x)` store, and it did
fix the `follow_path` case -- but measured on the same test it made things **worse** overall:

| flags | `cat`, 12 runs |
|---|---|
| `-fno-omit-frame-pointer` | 9 ok, 3 failed |
| `-fomit-frame-pointer` | 12 ok, 0 failed |

So it moved the symptom rather than removing the cause, which is this project's recurring trap,
and it is reverted. Anyone tempted to try it again should read that table first.

**Where it stands.** With LFN on and `-fomit-frame-pointer`, normal operation is clean: 8/8 full
shell runs, 48 checks, and `cat` 12/12. The remaining exposure is the **unstaged** read path
(`DOS_READ_RAW`), which failed 1 of 9 -- and the contrast is the most useful clue available, since
`cat` goes through the staged `DOS_READ` and did not fail once in 12 runs. That is weak support
for the original containment being load-bearing after all, even though its stated mechanism (a
short count caused by a program-space destination) was separately disproved.

**The trap to use next time**, which caught two of these within a few attempts:

```
tools/busdbg.py watch 108000 --mask FF8000 --read --fc 6
```

Arm it AFTER reaching the monitor -- `run --off` disarms the watchpoint, so arming first and then
resetting the board silently loses it.

## A test-harness trap worth knowing

`"A> "` ends with `"> "`. Any check for the monitor prompt that just looks for `"> "` therefore
reports the monitor while the DOS is running, after which an `L 101000` command loads the DOS
image over the running DOS and everything downstream is noise. That cost two test runs and
produced a convincing-looking 12/12 failure that meant nothing. `tools/boardlib.py` has the
check that distinguishes them, and the loaders are worth reusing for the same reason.

## The SD transport measured, and largely exonerated

The SPI master had to be de-rated from 12.5MHz to 3.125MHz during bring-up because every fast
transfer failed, and that fix was found empirically rather than derived -- so the margin at the
rate we settled on had never been measured. With the SD transport one of only two hypotheses
left for the intermittent stack corruption, guessing was not good enough.

Two things were added to make a real measurement possible.

**A programmable SPI half-period**, register 6 at `$F0000D`: rate = 50MHz / (2 * (v+1)), so 63 is
391kHz, 7 is 3.125MHz and 1 is 12.5MHz. Writing 0 hands control back to the old two-rate
`SPI_FAST` bit, which is what keeps the frozen boot ROM working without a rebuild.

**CRC16 verification.** The card always sends a CRC16 after a data block and this driver read it
and threw it away, so a corrupted transfer was indistinguishable from a good one -- precisely the
wrong property when the transport is the suspect. `sd_read_block` now checks it against
CRC-16-CCITT over the 512 bytes and counts failures. Checking is off by default because it costs
4096 shifts a sector and the DOS reads a lot of sectors; enabling it never changes what a read
returns, so the count is the whole diagnostic. A table-driven CRC would make it cheap enough to
leave on permanently.

`sbt sdSweep` then walks the rate range. Nothing above the driver is involved -- no FatFs, no
DOS, no system calls -- so the only things under test are the FPGA's SPI master, the wiring and
the card. Errors are caught three ways: the CRC16, comparison against a reference block read at
391kHz and only accepted when two consecutive reads agree, and the driver's own failure return.

```
  rate   div   reads   CRC bad   mismatch   failed
   390k    63      96         0          0        0
   781k    31      96         0          0        0
  1562k    15      96         0          0        0
  2083k    11      96         0          0        0
  3125k     7      96         0          0        0      <- the rate in use
  4166k     5      96         0          0        0
  5000k     4      96         0          0        0
  6250k     3      96         0          0        0
  8333k     2      96         0          0        0
 12500k     1      96         0          0       96      <- unreliable
```

and `sbt sdSoak`, the same source built with `-DSOAK`, hammers the operating rate and one step up:

```
  3125k     7    1000         0          0        0
  6250k     3    1000         0          0        0
```

**2864 CRC-verified reads, zero errors of any kind, up to 8.33MHz.** Three conclusions.

**The transport has large margin at the rate we use.** Clean to 8.33MHz against an operating rate
of 3.125MHz is a factor of 2.7. It is not marginal.

**The 12.5MHz failure is a cliff, not degradation.** 96 of 96 reads fail, with the card's R1 and
the data tokens both garbage -- not the handful of bad blocks that a marginal setup would give.
That matches the bring-up diagnosis exactly: at 12.5MHz the two-stage BufferCC synchroniser on
MISO has no settling budget. The divider is integer, so 8.33MHz and 12.5MHz are adjacent steps
and nothing between them can be tried.

**This largely exonerates the transport as the cause of the intermittent stack corruption**, and
it removes the mechanism that made the leading hypothesis plausible. The idea was that a
transport returning occasional bad data would send the SD and FatFs layers down rarely-taken
error paths, one of which might have a stack imbalance. But none of those 2864 reads took an
error path, so whatever makes the corruption rare is not an SD error. The remaining candidates
are a rare path reached some other way, and a bus or memory integrity fault that is not the SPI
engine.

**An available change, not yet made.** 1000 clean reads at 6.25MHz means the DOS could set
`SPI_DIV = 3` after init and double its file I/O rate, without touching the boot ROM -- the ROM
keeps using the `SPI_FAST` bit at 3.125MHz, so the standalone boot path is unaffected. Left as a
decision rather than taken, because the SD boot is load-bearing for standalone operation and a
throughput gain is not worth spending that risk without being asked.

## Tests, by layer, now that bring-up is over

The project's failure mode has changed. The bugs left are intermittent and layout-sensitive, and
this project has twice declared one fixed on a three-run sample and been wrong. What is needed is
not "it worked when I tried it" but a stated number of trials with a stated failure count, per
layer, repeatable after every change.

```
sbt tests68k     build the suites
sbt test68k      build them and run them on the board
tools/runtests.py [suite ...]        run them directly
tools/soaktest.py cat --runs 12      failure RATE of a DOS program
tools/readstress.py --styles 01 --patterns 01 --runs 3
                                     t_reads on a chosen subset: changed words per million reads
```

One image per suite, deliberately: a failure in one layer cannot take the others down with it,
and each image links only the layer it tests -- `t_sram` pulls in no SD code at all, so a result
from it cannot be blamed on the card. Each suite's last line is machine-readable, so the runner
is usable as a gate:

```
RESULT <suite> pass=<n> fail=<m>
```

`t.h` provides `t_check`, `t_checku` (which prints both values when they differ) and a soak pair,
`t_soak`/`t_soak_end`, that turns many trials into one pass/fail with the rate printed -- so an
intermittent fault reads as "3 bad of 50" rather than as a suite that sometimes passes.

| suite | layer | result |
|---|---|---|
| `sram` | access widths, big-endian byte order, read-modify-write, address-as-data and its inverse, a byte walk | 13 checks, 0 failed |
| `sd` | driver contract: init, idempotent re-init, capacity sanity, 60 reads of one block and 16 scattered ones all CRC-valid and identical, a read past the end failing cleanly | 11 checks, 0 failed |
| `fatfs` | our port: diskio glue, ffconf, and the 68000 code GCC makes of it | **crashes in f_stat** |

*Later additions:* `bus` (the MOVEM push/pop that first failed), `mstat` (mount/stat/unmount x600)
and `reads` -- fill 64KB, then only read it in five bus patterns and eight data patterns, and count
what changed. `reads` is the one that found the SRAM corrupting itself; see the section on that
below. Then `dos`, the system-call layer tested from inside a DOS program -- see "DOS_READ,
closed" at the end -- and, with writing, `fatw` and `shell` (see "Writing to the card"). Every
suite passes: 9 suites, 252 checks, 0 failed. Then `ported` (see "Sozobon C on the board"):
10 suites, 334 checks, 0 failed. The two
soaks take minutes, so `runtests.py` allows them 600s and 900s against 180s for the rest. A suite
that crashes into the monitor is reported as soon as the ROM prints the exception, not after its
timeout.

### The suite found a bug on its first run: f_stat -- and it was the glue

```
   .. f_mount
   .. f_stat
BUS/ADDRESS ERROR v=03 sr=2700 pc=00102DC0 addr=0017FFAB on a read fc=5 op=008F
```

100% reproducible at `-O0`, and an untested path: the shell only ever uses `f_opendir`,
`f_readdir` and `f_open`, never `f_stat`.

**It was code corruption.** Dumping SRAM after the crash *without reloading first*:

```
before running:   102DB8: 58 8F 3F 40 00 04 4A 6F 00 06 67 54 ...
after the crash:  102DB8: 58 8F 3F 40 00 04 4A 6F 00 8F 67 54 ...
```

The byte at `$102DC1` went from `$06` to `$8F`, turning `tst.w %sp@(6)` into `tst.w %sp@($8F)`
-- and with SP at `$17FF1C`, `$17FF1C + $8F = $17FFAB`, exactly the faulting address. The
exception report had said `op=008F` all along.

**No CPU write cycle did it.** A write watchpoint on `$102DC0` stayed silent. So did one on the
whole low alias, and so did one masked to `$07FFFE` -- every address whose low 19 bits select
that byte, i.e. all four places the 512KB SRAM appears in the map. A control watchpoint on a
known write (`D 110001 55`) fired on the same bitstream, so the instrument was working. A memory
cell changing with no CPU write behind it can only be the glue.

**The cause: the SRAM write strobe outlived the CPU's cycle.** Every CPU strobe passes through a
two-stage BufferCC, and `/WE` was built from the synchronised copies alone, so it stayed asserted
20-60ns after the 68000 negated `/UDS` and `/LDS`. The 68000 only guarantees the address and data
for 15ns after that (parameter 13). In the gap the bus moves on to the next cycle -- usually an
instruction fetch near the PC -- and the SRAM was still writing. That is why the damage was in
code right next to the code that was running, and why no watchpoint could see it: the watchpoint
saw the legitimate write, at the legitimate address.

**The fix** qualifies `/WE` with the raw `/UDS`/`/LDS` pins as well, so it ends within a few ns of
the CPU ending its strobes. The start is unchanged. Same test image, one strobe changed: 100%
crash became 13/13 with the 40x open/read/close soak clean.

This had been in the design since bring-up. It should have been found by a timing audit of the
glue against the 68000 AC table before any software was blamed, and the audit is now being done
properly rather than one hazard at a time.

### What is left at -Os

With the fix, the same suite built at `-Os` passes 14 of 15 runs. The failure is always the same:

```
BUS/ADDRESS ERROR v=03 sr=2704 pc=0010244E addr=0010277B on a read fc=6 op=7000
```

an instruction fetch from an odd address. `tools/imgdiff.py`, which compares every read-only byte
of an image against the file after a crash, found **no** corruption in a failing run -- so this
one corrupts control flow without touching code. A fixed bad address that appears only some of
the time is the shape of a timing fault rather than a logic one, which is why the next step is a
CPU clock sweep rather than more reading of the generated code.

### The bus trace's data field is trustworthy -- a retraction, retracted

While chasing the f_stat crash the trace showed `$008F` at `$102DC0`, the ELF and a dump of SRAM
both said `$0006`, and the trace's data field was written up as unreliable. That was wrong. The
SRAM dump had been taken AFTER RELOADING the image, which restored the corrupted byte and
destroyed the evidence. Dumped without the reload, SRAM said `$008F` -- the trace had been right.

The lesson is worth more than the correction. A check that disturbs the thing it is checking is
not a check; `tools/imgdiff.py` exists so that the after-the-crash comparison is always made
without a reload, and its docstring says why.

## -O0 against -Os: the fault is optimisation-dependent

Measured on the `rdtest` path, which is the one that fails:

| flags | result |
|---|---|
| `-Os` | 8 ok of 9 |
| `-O0` | **58 ok of 58** |

If the rate were still 1 in 9, 58 consecutive clean runs happens about 0.1% of the time, so this
is a real difference rather than the symptom moving. It does **not** distinguish a defect in the
optimiser's output from layout sensitivity -- `-O0` changes register allocation, frame handling
and layout all at once -- but it does implicate the optimiser's output, which earlier notes in
this file were too quick to rule out.

`-O0` was briefly the default on the strength of this. It is not any more: the glue fix above
removed the corruption that `-O0` had merely been avoiding, and `-Os` is back. With hindsight the
optimisation dependence was a layout effect after all -- which code happened to follow a write --
and not a compiler defect, which is what the intermittency argument had said from the start.

**`-fno-jump-tables` was added at the same time, and it is a verification decision rather than a
performance one.** A switch compiled to a jump table puts 16-bit offsets in `.text`, and objdump
disassembles them linearly as instructions, so `check68000.py` sees plausible 68020 opcodes that
are really table data -- `oriw #29184,%a0@(2f,%d3:w:2)` in the `-O0` build, which is three table
entries of `ff_wtoupper`'s switch. That false positive has now happened twice and both times sent
a hunt after a compiler bug that did not exist. Comparison chains cost a little speed and make
the static check sound. The checker also now treats the words after a `jmp %pc@(...)` as suspect
rather than fatal, as a second line of defence.

## The fault left after the /WE fix is electrical, not logical

**Status: fixed -- see the next section.** It was electrical, and at the SRAM: the chip damages
itself when it turns on all sixteen outputs at once. What follows is the evidence that moved the
search off the FPGA logic and onto the board, kept as written at the time.

### The FPGA logic provably does not request the bad writes

Three successive changes were made to when the glue writes the SRAM, each one closing a real
hazard, and the corruption survived all three:

1. `/WE` gated by the raw `/UDS`/`/LDS` pins, so it ends with the CPU's strobes (the fix for the
   f_stat crash, which it did cure on that build).
2. `/WE` as a **fixed registered pulse** of four clk50 ticks that ends about 100ns before the
   68000 can end a write cycle, so no route length can make it outlive the address. The SDC was
   tightened at the same time: pin-to-pin SRAM paths were allowed 40-80ns, now 20ns.
3. A write additionally requires **write-cycle strobe timing** -- data strobes not yet asserted at
   tick 2, which is when a read's are -- so a slow or glitchy R/W at a read-after-write boundary
   cannot turn a read into a write. Switchable at run time (`busdbg.py anomaly --unsafe`) so it
   could be A/B tested on one placement.

On the same bitstream, with the qualifier on and then off, the same cells were corrupted with the
same values. A **bus anomaly detector** counted zero read cycles with R/W low at the strobes, zero
mid-cycle R/W changes and zero mid-cycle address changes. And a write watchpoint masked to
`$07FFFE` -- every address that can physically reach the victim cell, all four SRAM aliases --
stayed silent while the cell changed, with a positive control (`D 110001 55`) firing on the same
bitstream. No CPU write cycle reaches these cells, and the glue does not drive /WE at them.

### What the corruption looks like

On the current build `t_fatfs` fails deterministically (FR_NO_FILE) because code in
`mount_volume` is damaged while it runs:

```
$1020E3   $10 -> $54      inside `jsr __mulsi3` (the address word)
$1020F7   $00 -> $41      inside `andi.l #$FFFF,%d7`
$1020FB   $83 -> $93      `add.l %d3,%d7` becomes `add.l (%a3),%d7`
```

`tools/imgdiff.py --no-run` proves the loader stores the image correctly, so this happens at run
time. Freezing on the CPU's fetches bracketed it: `$1020E2` reads back good at its fetch and is bad
afterwards; `$1020F6` likewise; `$1020FA` is already bad on its first read, immediately after a
read of `$1020F8 = $FFFF`. The whole window from the `jsr` to that read is 46 bus cycles, every one
of them in the trace, and the only writes in it are the legitimate stack pushes at
`$17FF20-$17FF2A`.

So the victims are cells being **read** at about the time they change, and across every corruption
captured in this project six of seven only ever **set** bits (`$02->$8B`, `$10->$54`, `$00->$41`,
`$83->$93`, `$06->$8F`, `$54->$DD`; the exception is `$A8->$7B`). That is what a brief write during
a read would do if the bus were being pulled towards ones at that instant.

### Suspects, in order

- **A glitch on an SRAM control line at the SRAM**, most plausibly `/WE`. Pin 59 sits directly
  between `sdCsN` (58) and `sdCd` (60) and two pins from `sdSclk`/`sdMosi`; every output is at the
  default 8mA with fast slew and no drive strength assigned. Simultaneous switching on the bus
  (the `$0000` -> `$FFFF` reads beside the victims) is a plausible trigger.
- **What the bus floats to.** The bits-only-set pattern fits if the 64 bus LEDs pull the lines UP
  when nothing drives them. Their topology decides this. *(Later, from the netlist: data and
  address LEDs go to 0V, so they pull down; the active-low ones, `/WE` included, hang from 3V3.
  Not the cause.)*
- The SRAM itself: its access time, supply and decoupling.

Every FPGA rebuild has moved this fault, which is itself evidence for an electrical cause: the
logic is identical between builds but the pin-to-pin timing and switching skew are not.

### Instruments added for this, all kept

- **Shadow-memory coherency checker** (`busdbg.py check`): a 1024-entry M9K table of the last data
  the CPU wrote to each cell, compared against every SRAM read twice -- before the CPU samples
  /DTACK, so it can freeze the CPU inside a bad read, and again beside the trace sample. Zero false
  positives in 8.2 million known-good reads. Blind to code loaded long ago, whose entries have been
  evicted; `imgdiff` covers that.
- **Bus anomaly detector** (`busdbg.py anomaly`).
- `t_bus` (the MOVEM pattern that first failed, 216,000 longs, never fails) and `t_mstat` (mount,
  stat, unmount in a loop -- the fast reproducer).
- `tools/imgdiff.py [--no-run] [wait]`: compare every read-only byte after a run, without
  reloading -- or after loading only, to check the loader.

## The SRAM corrupts itself when all 16 outputs switch at once

**Status: fixed in the glue, by staggering the byte lanes.** This is the fault the previous
section left open -- and the one under the DOS_READ, dir_next and mount_volume symptoms before it.

### A read-only reproducer

`firmware/tests/t_reads.c` fills 64KB and then only **reads** it, in several bus patterns, and
counts the words that changed. Nothing between a fill and a check writes to the buffer, and a
check straight after each fill separates damage done by the fill's writes from damage done by the
reads. It reports a rate, which is the thing the FatFs failure could never give: that one is a
single deterministic event whose position moves with every rebuild.

With MOVEM reads of alternating `$FFFF`/`$0000` -- sixteen data lines swinging together on every
cycle -- it failed on its very first pass, on a build where `t_sram` and `t_bus` both pass:

```
MOVEM reads: 940 words changed in 262080 word reads
changed by the fills (writes), not the reads: 0
bits: 0 set, 2226 cleared
FAIL this suite's own code unchanged
```

Every change was a `$FFFF` cell losing bits. The same addresses recurred run after run, and the
suite's own code was damaged too -- which is why its reports of the *expected* value came out as
nonsense while the addresses and the values read stayed true.

### Not a write to the damaged cell

Freezing the CPU on the fetch of a damaged instruction (`busdbg.py watch ... --read --fc 6`)
showed that `$1019FE` read back intact as data at startup, and was bad at its fetch -- with **no
access to it at all in between**. What ran in between was a loop fetching its neighbours,
`$1019CE-$1019D6`, thousands of times. Five bytes in `$1019C7-$1019FF` were damaged that way. A
spurious write cycle would land on the address being driven; this lands near it.

### One bitstream, four strobe timings

Every rebuild had moved this fault, so the glue gained three SRAM strobe variants switchable at
run time (`busdbg.py anomaly --strobes raw,late,stagger|none`) and they were measured on one
placement. Changed words per million reads, MOVEM reads of `$FFFF`/`$0000`, 786,240 reads each:

| strobes | per run (3 runs) | per million |
|---|---|---|
| original | 1487, 1444, 1449 | 5,571 |
| `/CE` released by the raw `/AS` pin | 2526, 2583, 2544 | 9,734 |
| `/CE` asserted two ticks after `/OE`, `/UB`, `/LB` | 110, 96, 113 | 406 |
| **upper byte lane enabled after the lower** | **0, 0, 0** | **0** |
| all three | 0, 0, 0 | 0 |
| original again (control) | 1504, 1470, 1398 | 5,561 |

Then with staggered lanes across every read style -- MOVEM, MOVE.W, an FPGA read before each SRAM
read, SRAM reads under a running SPI clock, and code that is only ever fetched -- and all eight
data patterns: **0 changed in 19,333,376 reads**. And the workload that started all this:

```
original strobes:  fatfs pass=3  fail=4   (FR_NO_FILE, as on every recent build)
staggered lanes:   fatfs pass=13 fail=0
original strobes:  fatfs pass=3  fail=4
staggered lanes:   fatfs pass=13 fail=0
```

Every suite, with staggered lanes, on that bitstream:

```
bus 3/3   reads 6/6   sram 13/13   sd 11/11   fatfs 13/13   mstat 1/1 (600 mount/stat/unmount)
6 suite(s), 47 checks passed, 0 failed
```

And on the bitstream that ships, which has the stagger as its power-on default and therefore a
different placement, the same A/B again: with the original strobes the stress damaged the suite's
own code fast enough to crash one run and hang the other; with the default, 0 changed in 524,160
reads. The fault is present on the final placement, and the stagger is what suppresses it.

The cause is the SRAM's own output switching. When it turns on all sixteen outputs at once it
damages cells near the one it is reading; eight at a time it does not. Turning on its outputs is
exactly what the lane stagger spreads out, and the other two variants move the rate in the same
terms: asserting `/CE` last changes the instant the outputs come on and cuts it 14x, while
releasing `/CE` early (an otherwise sound change, so that `/CE` cannot outlive the address)
makes it worse. Whether the damage is done by supply bounce inside the chip or by coupling into
its own `/WE` at the package is not separated by these measurements; the remedy is the same.

The load it is switching is heavy for a 10ns part (IS61WV25616EDBLL**-10**TLI, the part soldered on
the board; the schematic's netlist names the 8ns `-8`, which is wrong, and these notes had followed
it): every data line goes to the CPU, the FPGA, a header pin and an LED with its 680R, and the
whole carrier's 3V3 is decoupled by four 0402 capacitors (C5-C8) fed through the module header. The
LED topology, from the netlist: active-high lines go signal -> 680R -> LED -> 0V, active-low ones
(including `/WE`) 3V3 -> 680R -> LED -> signal, so a high data line sources about 2mA into its LED.

### The fix, and what it costs

`laneStag` is on at power-up: on reads, `/UB` is asserted three clk50 ticks (60ns) after `/LB`.
Writes are untouched -- their strobes come a clock later anyway. At 6.25MHz the CPU samples read
data about 300ns after `/AS`, so the delay is free. The two other variants stay in the glue,
switchable, for the next time a strobe needs an A/B; `raw` stays off because it measured worse.

Hardware that would add margin, none of it required now: a 100nF (and a bulk 10uF) right at the
SRAM's VDD pins 11 and 33; and leaving the data-bus LED resistors unpopulated, which removes their
load from every high bit.

## DOS_READ, closed: it was the SRAM

`DOS_READ` has three write-ups above: what was ruled out, what the debugger disproved, and the
stack corruption that looked like its sibling. None of them could name a cause, because the cause
was not in the software. With the SRAM fault found it could finally be tested directly: one
binary and one bitstream, with only the runtime strobe switch changing.

### A suite for the system-call layer

`firmware/tests/t_dos.c` is the layer the tests were missing. It is a DOS program rather than a
bare image: `runtests.py` starts the DOS, loads the suite at `$120000` with the shell's `l` and
runs it with `go test.txt`. Every check therefore goes through the trap entry, the register frame
and the dispatcher exactly as a program's would, and the suite reports through `DOS_PUTS`
(`dcon.c`). It holds the DOS to the contract in `dosabi.h`:

- the arguments, rejected function numbers, and the rule that only the low word of `%d0` counts;
- that every register but `%d0` survives a call. `dosregs.S` loads d3-d7 and a1-a6 with patterns
  around one `TRAP #1` and stores what comes back -- the crashes this hunt kept hitting were saved
  registers and return addresses replaced in a stack frame;
- open and size, and reads of several kinds: larger than the file, larger than the 512-byte
  staging buffer, one byte at a time, to odd addresses, and of zero and negative length -- each
  with guard bytes either side of the destination;
- bad, closed and doubly closed handles; the handle table filling at `DOS_NFILES` (now in
  `dosabi.h`) and freeing a slot; two handles on one file keeping separate positions;
- and 100 open/read/close cycles as a soak.

### The A/B

| strobes | `dos` suite, as first written | after retiring `DOS_READ_RAW` |
|---|---|---|
| original | **fails 8 of 8 runs** | **fails 6 of 6 runs** |
| staggered lanes | passes 8 of 8, 51 checks each | passes 6 of 6, 50 checks each |

**How it failed as first written.** `DOS_READ` on a valid handle returned `DOS_EBADHANDLE`, and
opening `DOS_NFILES` files stopped giving distinct handles. Seven runs showed the same three
failures; the eighth showed two of them and then crashed at `pc=$82000004`. Both failures say
`in_use[]`, the four-byte handle table, had changed, and nothing writes it except open and
close. It sits at `$104DB0`, between the 512-byte staging buffer and the `FIL` objects FatFs reads
on every call. That is the pattern `t_reads` measured: damage next to addresses being read hard.

**How it fails now.** Retiring the diagnostic call made the DOS 352 bytes smaller, which moves
everything, and the original strobes crash it instead:

- five runs: an instruction fetch at the odd address `$1029DF`, one byte off a real target;
- one run: `pc=$17F000`, the CPU executing the monitor's variables.

Those are the signatures of the original hunt: control landing a byte off a legitimate address,
and the CPU running data as code. The staggered strobes pass every run.

On the same bitstream `fatfs` does the same. With the original strobes one of two runs crashed in
`f_open` reading address 9, a corrupted pointer; with the stagger, two of two pass.

### What does not reproduce, and why that fits

The old reproductions do not fail on this bitstream, even with the original strobes:

- the pre-staging source rebuilt from `fcdc55a`, with `cat.bin` byte-identical to the one that
  failed three times in a row, ran 20 of 20;
- `rdtest` ran 20 of 20.

That is the fault's signature rather than evidence against it. Which cells get damaged depends on
what is read and where, so the fault moves with both the code layout and the FPGA placement. That
is how every earlier failure behaved: appearing and vanishing with rebuilds that did not touch
the code under suspicion. The original events cannot be replayed, because their bitstreams had no
strobe switch. For those the attribution is by signature; for `DOS_READ` itself it is now by
measurement.

### What changed

- **The staging stays, for the design reason only:** FatFs never sees a user pointer. Its comment
  in `syscall.c` no longer calls it a fix.
- **`DOS_READ_RAW` and `firmware/dosapps/rdtest.c` are retired.** They existed to compare the two
  read paths while the cause was unknown. Function 9 is now unused and rejected like any other
  (`DOS_NCALLS` is 9).
- **`DOS_NFILES` is in `dosabi.h`**, so a program can know the handle limit.

**Gap:** the card holds one ten-byte file and the DOS cannot write (FatFs is read-only). So a read
that spans several staging chunks or crosses a cluster is untested. That needs a file larger than
512 bytes copied onto the card from a PC.

*Closed since:* the DOS can write, so the `dos` suite makes its own 3,000-byte file and reads it
back across six staging chunks, and `fatw` reads a 40,000-byte one across three clusters.

## Writing to the card

The DOS can now create, write, append, truncate, rename and delete files, and make and remove
directories. It was built one layer at a time, each layer under its own test before the next one
used it:

| layer | suite | what it holds the layer to |
|---|---|---|
| SD block writes | `sd`, +15 checks | a write lands where it was sent, reads back exactly with a valid CRC (34 writes), touches neither neighbour, and fails cleanly past the end of the card |
| FatFs writing | `fatw`, 52 checks | create, 40,000 bytes in odd-sized writes, overwrite, append, truncate, a long mixed-case name, rename, the lock rules, a remount, a 20-file soak -- and every cluster back afterwards |
| system calls | `dos`, +44 checks | every open mode, `DOS_WRITE` across the staging buffer, seek, the in-use rules, rename and delete, the new error codes, registers preserved, a 50-file soak |
| the shell | `shell`, 44 checks | typed at from the host: `mkdir`, `ls`, `df`, `l` then `save` then run, a bare name from `/bin` and never from the root, `cp` (into a directory, and onto itself), `mv` (into a directory, and not over a file), `rm` and `rmdir` and each refusing the other's kind, quoted names, a file a program leaves open, and the error wording |

Full gate after a cold reconfigure: 9 suites, 235 checks, 0 failed (514s). The shell's commands
were renamed to Linux's afterwards (`ls`, `cat`, `cp`, `mv`, `rm`, `mkdir`, `rmdir`, `df`, `exit`,
and a program run by naming it); the `shell` suite grew to 39 checks with them, and the gate
then stood at 9 suites, 247 checks, 0 failed (521s). The tools that leave the DOS for
the monitor send `exit` and then `bye`, so a card still holding an older DOS as its boot image
is not a dead end.

Then programs went onto the card in `/bin` (`sbt installApps`, written by the board through `l`
and `save`), and the shell took `/bin` as its PATH: a bare name is looked for there and only
there, and a program at the root is `./name`, as on Linux. Five more `shell` checks (44), and the
gate from a cold start of the installed DOS: 9 suites, 252 checks, 0 failed (523s).

### The compiler had to be stopped from merging stores

`FF_FS_READONLY` had been stuck at 1 because `check68000.py` rejected a word store at an odd
displacement, `movew #3840,%a0@(11)`: FatFs's `dir[11] = AM_LFN; dir[12] = 0;`, two byte stores
GCC's store-merging pass had joined. That was the visible one. Looking at what the pass did to the
rest of `ff.c` found a worse one in the long-name writer, `put_lfn` (inlined into
`dir_register`):

```
moveb %a1@(0,%d2:l),%d6       | LfnOfs[s]: 1, 3, 5, 7, 9, 14, ...
movew %d1,%d7
rorw  #8,%d7                  | FatFs's st_word, little-endian, merged into one access
movew %d7,%a0@(0,%d6:l)       | a word store at dir + 1, 3, 5, 7 or 9
```

FatFs writes UTF-16 name characters a byte at a time precisely so that alignment never matters,
and the merged store puts a word at an odd address computed at run time -- an address error on
the first long file name created, and invisible to any static check of displacements. There
were eleven byte swaps of that kind in the read-write `ff.o`, and none with the flag.

`-mstrict-align` does not stop it (same code, byte for byte). `-fno-store-merging` does, for 252
bytes of FatFs, and it is now in `m68kCFlags` for everything. `check68000.py` gained a fifth
rule: any `ror.w #8` / `rol.w #8` fails the build, because nothing in this code swaps bytes on
purpose and a merged little-endian access always leaves one behind. Every image is clean under
it. The long-name test in `fatw` is the run-time check on the same thing.

### What the SD card does after an error, measured

The SD suite's first write test never ran: its safety check reads the MBR first, and that read
failed, straight after the existing "read past the end fails cleanly" check. A failed read was
taking the next command down with it -- the old suite had simply never issued one afterwards.
Four throwaway probes printed the raw bytes:

| sequence | what the card did |
|---|---|
| read past the end | R1=00, then error token 08 (out of range) -- correct |
| then any command | R1=40, parameter error: the out-of-range status is clear-on-read and turns up in the *next* response |
| CMD13 after the error | R1=40, status 80 -- read and cleared, but the next read still got R1=00 and then no token at all, ever |
| extra clocks, then CMD13 | the same: no token |
| CMD12 straight after the error | R1=40 rather than "illegal command" -- so the card thought a transfer was still running -- and every read after it worked |
| CMD12 when nothing is wrong | R1=00: harmless |
| write past the end | R1=00 and data response E5, **accepted**; only CMD13 shows it (40 80) |

So after a read's error token this card stays in its sending-data state, even for a single block,
until CMD12 stops it. The driver now ends every failed transfer with `recover()`: CMD12, wait out
its busy, then CMD13 so the status reads clear -- after printing the failure report, so the
report still shows the failing command's R1. And a write is not reported done until CMD13 says
the programming succeeded, because the data response alone would have called a write past the
end a success.

### The first free-space query scans the whole FAT

The first `fatw` run seemed to hang before its first check. The debugger said otherwise: the CPU
was inside `sd_read_block`, reading sector after sector. Read-write FatFs reads the FAT32 FSInfo
sector at mount, and this card's did not hold a usable free-cluster count, so the first
`f_getfree` counted every cluster itself -- 14,904 FAT sectors at about 10ms each, some two and a
half minutes. FatFs writes the count back to FSInfo when it next syncs, so it happens once; the
suite now has 600 seconds so that the once is not reported as a hang.

### What it does not do

- **No clock.** `FF_FS_NORTC`: every file is dated 1 January 2026.
- **A program that crashes loses what it had not closed.** The DOS closes a program's files when
  it *returns*; an exception drops to the ROM monitor and the DOS never runs again, so unflushed
  data is lost and clusters allocated to it may be left orphaned. A PC's fsck finds those.
  Power loss mid-write is the same.
- **Writes are synchronous and slow.** Each sector goes out as it fills, at roughly 10ms a
  sector including the card's programming time; nothing is cached beyond FatFs's own buffers.

## Sozobon C on the board

The question was whether a C compiler could run on the board itself. vbcc was ruled out: it needs
about a megabyte for even small programs, and its licence forbids commercial use. Sozobon C 2.0 is
small, freely redistributable, and a complete K&R toolchain for this very CPU: `hcc`, `top`, `jas`
and `ld`, written for the Atari ST.

### Relocatable programs, in the Atari's format

Sozobon's `ld` writes GEMDOS executables, and those are relocatable, which the DOS's programs were
not: they linked at `$120000`, so one program could never load another. The DOS now loads that
format (README, "Relocatable programs"), and the choice of it is what lets the compiler's output
run unchanged. GCC programs reach it through `tools/elf2prg.py`. A raw image still loads as before;
the first word tells them apart.

Three things came with it. A basepage, at the bottom of the program's memory in GEMDOS's layout,
is how a relocatable program learns where its bss ends and its memory stops -- a link-time
constant can no longer say. `dos_run` (`syscall.S`) calls every program with the DOS's registers
and stack pointer saved, so that `DOS_EXIT`, new as call 14, can unwind to the shell from any
depth. And the loader checks every fixup before it applies it, with a refusal and a reason for
each way a file can be wrong; the `ported` suite feeds it one of each.

`DOS_EXIT` took the number the `dos` suite used as its "no such call" probe, `DOS_NCALLS`. A copy
of `t_dos.bin` built before the change called 14 expecting `DOS_EBADCALL`, and exited instead,
silently, in the middle of its checks: the suite then timed out. Rebuilding it fixes it, and the
copy in `/bin` was replaced.

### hcc

Cross-built with GCC on `firmware/libc`, `hcc` compiled all seventeen of its own sources on the
board, each byte for byte what a 32-bit host build made of it: 20 to 35 seconds a file, at most
82KB of heap (`out_st.c`) and 1.7KB of stack. Two changes to its sources:

- **`nodes.h`: a floating-point constant is kept as a 4-byte float.** A node has two views that
  overlay each other, laid out for Sozobon's own compiler, whose `double` was 4 bytes. With
  GCC's 8-byte double the second half of `e_fval` lies under `g_betw`, so a constant lost its low
  word on the board and its exponent on x86 when the node changed view: 0.1 came out as
  `$ccccc83d` instead of `$cccccd3d`. The value is narrowed to 24-bit FFP in the end, so a float
  loses nothing. With the change, 0.1, 10.0, 1e10 and 1e-10 come out exactly as Sozobon's own
  `subs_tos.s` has them.
- **`main.c`: `optnl()` is declared static before its first use**, because GCC rejects a static
  definition after an implicit declaration. The 2016 git import had made it `void optnl()`, which
  `hcc` then rejects in its own source ("bad 2nd decl of optnl"); the import here is the 1991
  original, so it compiles itself cleanly.

The runtime it was measured on needed two discoveries of its own. Debian's `libgcc` soft float is
68020 code (`bsr.l`, and FPU instructions in the conversions), which `check68000.py` rejected, so
the library builds GCC's `lb1sf68.S` and `fpgnulib.c` itself, for the 68000. And in a GNU `ld`
script `. = ASSERT(...)` leaves the location counter at 1, the value of the condition: the first
version computed its heap start after one, put the heap at `$10`, and the first `malloc` wrote
into the vector table -- caught by its write protection. The relocatable link has no such symbols
at all now; the heap comes from the basepage.

### top, jas and ld

`top` needed its static functions declared before use, as `main.c` did (`io.c`, `peep1.c` and
`reg.c`, marked). `ld` needed `<ar.h>`, which was part of the Atari system rather than the sources:
`firmware/sozobon/include/ar.h` rebuilds it from `crossar.h`. The library grew what they use:
Unix file descriptors, `freopen` (jas writes its object through `stdout`), `setjmp`, a small
`fscanf`, and dLibs' `lread`.

Then `jas` hung on the board assembling `crt0.s`, while the host build of it assembled the same
file. Cutting the file in pieces narrowed it to a symbol name of exactly eight characters,
`__brklim`. The name copy in `sym.c` is

    for ( i = 0; p->name.here[i] && i < 8; i++ )

which reads `here[8]` before testing the bound. That read is undefined behaviour, so GCC may
assume it never happens -- that `i < 8` always holds -- and it did: the board's code had no bound
test left. An eight-character name ran the copy off the end of the destination, and the zero-fill
loop after it, which stops only at `i == 8`, then wrote zeros round memory for ever. The 1991
compilers never made that inference. Sozobon is now built with `-fno-aggressive-loop-optimizations`,
which keeps the test, and with `-fno-strict-aliasing -fwrapv -fno-delete-null-pointer-checks` for
the other assumptions old code makes in the same way; the sources are unchanged. The host build,
at `-O1`, evidently did not make it -- which is why only the board showed it. The `ported` suite assembles `crt0.s`, so it holds the fix.

### What the checks rest on

The board's outputs are compared with what host builds of the same tools make: 32-bit builds,
because Sozobon assumes 32-bit `long`s and pointers throughout. The expected outputs in
`firmware/sozobon/tests/expected` were first made on another machine, since the VM had no 32-bit
C library, and are checked in rather than made by the build. It has one now, and `sbt sozobonRef`
remakes them there and checks them, in a few seconds and without the board: it builds `hcc`,
`top`, `jas` and `ld` for the host, 32-bit, from the units and with the flags the board build
uses -- one list in `build.sbt` serves both -- plus `-DUNIXHOST -DLITTLE_ENDIAN` and `cross.c` for
`jas` and `ld`, as their `make.unx` have it; runs the `ported` suite's steps; and compares the
four outputs with `tests/expected`, byte for byte. A change to one of the tools that changes what
it makes fails there first. When the change is meant, `sbt updateSozobonRef` rewrites the files.

The package to install for that is `gcc-14-multilib`, not `gcc-multilib`. Debian's `gcc-multilib`
conflicts with every cross compiler, and installing it removes `gcc-m68k-linux-gnu` without
asking; `gcc-14-multilib` brings the same 32-bit libraries and conflicts with nothing.

### A library for hcc's programs

`hcc` makes `int` 16 bits, as Atari's Alcyon compiler did, so its programs need a library of
their own: `firmware/hcclib` (its README has the conventions). A 32-bit `int` is a switch in
`param.h`, `NOLONGS`, and was tried first, but the code it makes is wrong in four places: the
caller pushes a small constant, a `char` or a `short` in 2 bytes where the callee reads 4; a
`switch` compares only the low word (`cmp.w #100000,d0`); a `short` index is scaled before it is
widened; and `unsigned short` becomes 4 bytes, there being no separate type for it. The branch
was never finished, and the library is 16-bit.

It is K&R C and assembly, and the board builds it with its own tools: `tools/hcclib.py` sends the
sources and runs `hcc`, `top`, `jas` and `ar` on each, 566 seconds in all. With no prototypes,
every argument travels as its own type, which shapes the whole interface: `NULL` is `0L`, so it
can be passed for a pointer; counts are `int` or `unsigned`, as K&R code passes them, with `l`
forms taking a `long`; and the headers declare only functions that return something other than an
`int`, since `hcc` rejects a second declaration that disagrees with the first. The first board run
of `libtest` found one that was missing: `bsearch`, undeclared, came back as an `int` -- 16 bits
of a pointer, sign-extended.

The floating point is Motorola's FFP format, which is what `hcc` emits: a 24-bit mantissa, sign
and 7-bit exponent, from 5.4e-20 to 9.2e18. `fpmath.s` rounds every result to nearest, ties to
even; `printf` writes a float from its bits exactly, with integer arithmetic on its 64 integer
and 112 fraction bits, and `strtod` reads one exactly, as a big integer divided by a power of five
by repeated short division, which is exact because the floor of a floor is the floor of the
whole. `tests/mkcases.py` computes every expected result with Python's fractions, so the tests
check the library against arithmetic rather than against itself; the one disagreement on the
first run was Python's, whose `'%#x' % 0` is `0x0` where C's is `0`.

### Two bugs in hcc

`ffptest` crashed the host's `hcc` before it ran: folding two float constants, `2.75 * 4.0`.
`b2f` in `p2.c` calls `newfcon(np, x)`, and `newfcon` takes three arguments, the third the new
leaf's flags. K&R C does not check, so the flags were whatever lay on the stack, and when they
happened to include `C_AND_A` -- commutative and associative -- `confold` handed the leaf to
`b_assoc`, which follows its children, and a leaf has none. The unary minus of a float constant
made the same call. Both now pass flags; and `b2f` also folded `<=` as `>=` and the reverse, so
`2.0 <= 3.0` was 0. `b2i`, the integer version, had them right. None of `hcc`'s own sources folds
a float, which is why compiling them never met either.

### top took eight minutes over one file

The first build of the library on the board took 19 minutes, and more than half of that was
`top` on two files: 487 seconds for `scanf.s` and 176 for `printf.s`, where the others took 4 to
38. On the host the same run took 22ms, so nothing was looping; it was doing far more work than
the file's size suggests. Counting found 5.7 million calls to `strcmp` for `scanf.s`, and 23,000
for `io.s`, which is about as long. All of them came from `getsym`, which finds the block a label
starts by searching a list of every label in the function, one `strcmp` each. `scan_ref`, in
`health.c`, asks whether a register is still needed by walking the flow graph, and when a block
holds a switch's jump table it looks up every `dc.l` entry's target with `getsym` -- for each
register, at each step. `_doscan` and `_doprnt` are the library's two switch tables, 22
entries each, in functions of 152 and 115 labels. `getsym` now hashes, through a 128-entry
table, and `scanf.s` makes 113,000 calls to `strcmp`. `top`'s output is unchanged, byte for byte,
for every library file and for the `ported` suite's `hcctest`.

### The shell's line was 127 characters

The same build's `ar rc` made a library of seven members, not fifteen, and said nothing. The
shell reads a line into 128 bytes, the `ar` line was 266 characters, and the cut happened to fall
on a space, so `ar` saw seven good names. The shell's line is now 256 bytes, which is what
programs built on `firmware/libc` already took. `hcclib`'s startup reads the line through
`DOS_ARGS`, not from the basepage, whose copy is cut at 126 characters as TOS's was; and
`tools/hcclib.py` splits the archive's line across two `ar` commands to keep each under 200.

`ar t` showed a second problem: a member called `hl.tmp/printf.`. `ar` stores a file under the
name after the last path separator, and its separator was the Atari's `\`, so it stored the whole
path, cut to the header's 14 characters. It is `/` now.

### jas leaked two blocks a statement

With the library built, `jas` ran out of memory assembling `libtest`: 100KB of assembly, most of
it the expected results in `cases.h`. A program has the memory from the end of its bss to
`$17E000`, less its stack, about 340KB for `jas`; run on the host with the same allocator,
`jas` needed 623KB. Peak live memory was 580KB in 17,000 blocks, so the space was genuinely in
use and not lost to fragmentation, and most of the blocks were 16 bytes. `yylex` copies each word
it scans twice, into a 16-byte buffer and then an exact copy, and frees both when the word turns
out to be a symbol -- but returns early, freeing neither, when it is a directive or a mnemonic,
which is the first word of every statement. Freeing them there takes `libtest` to 248KB at its
peak, most of it the code buffer `jas` keeps until the end, and the objects it makes are
unchanged, byte for byte, for every file of the library and its tests. It also takes the
allocator's work from 12 million list steps to 77,000: a freed block between two leaked ones
could not merge with its neighbours, so the free list had grown to thousands of small pieces.

### The gate

`ported` copies the current builds into a directory of its own and runs them from there, so it
tests the tree rather than whatever `/bin` holds: the hand-made relocatable program and the six
broken ones, `libctest` and `fptest` (their checks counted into its own), `cmp`, and the four
tools against `tests/expected`, ending with the program they built running. 82 checks.

`hcclib` does the same for the library. It copies the current tools, the library's sources and
its two tests into a directory of its own, builds the library there by `tools/hcclib.py`'s own
list of steps, checks that `ar t` lists the members in order, then builds `libtest` and `ffptest`
against it and runs them, counting their checks into its own: 149 checks, in 18 minutes, nearly
all of it compiling. The full gate, after a reconfigure of the FPGA:
11 suites, 483 checks, 0 failed (1695s).

### Not done yet

- `cc`, to run the passes itself, which needs a system call for one program to run another --
  now possible, since a relocatable child can load above its parent.
- `hcc` looks for a quoted include in the root, not beside the source, since there is no current
  directory; `-I` with the source's directory does instead.
- `argv[0]` is `"prog"`: the DOS does not pass a program its own name.
- `top` is still slow on a function with a switch table: 116 seconds for `scanf.s`, now in its
  register analysis proper rather than in finding labels.
