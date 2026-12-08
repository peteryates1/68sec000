# 68sec000

An MC68SEC000 single-board computer whose glue logic, memory controller and boot
ROM live in an FPGA. Sibling to [w65c02-10m02sce144](../w65c02-10m02sce144) --
same method and the same SpinalHDL -> Verilog -> Quartus -> board workflow, with
a 68k in place of the 6502.

Schematic: `SCH_MC68SEC000-CoreEP4CE6`.

## The board

| part | role |
|---|---|
| U1 | MC68SEC000, QFP-64, 16-bit mode |
| U2 | Waveshare CoreEP4CE6 module -- Cyclone IV E EP4CE6E22C8, 50MHz onboard oscillator |
| U5 | IS61WV25616, 256K x 16 SRAM (512KB), 8ns |
| U3, U4 | CH340E USB-UART bridges on USB-C (J2 = UART0, J3 = UART1) |
| J6 | microSD socket |
| D3-D66 | 64 bus LEDs, 680R series, for stepping and visual inspection |

The CPU and the SRAM share the address and data buses **directly**. The FPGA
observes the address bus and drives only the strobes (`/CE`, `/OE`, `/WE`,
`/UB`, `/LB`), `/DTACK`, the CPU's control inputs, and the data bus when it is
itself the responder -- boot ROM and UART reads.

## Status

Working. The MC68SEC000 boots from the FPGA's M9K boot ROM into a monitor over
UART1, and the full 512KB of SRAM passes an address-as-data test:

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

Monitor commands:

| command | does |
|---|---|
| `M <addr>` | dump 16 bytes, hex and ASCII |
| `D <addr> <bb> ...` | deposit bytes |
| `G <addr>` | call it; an `rts` comes back to the prompt |
| `T` | rerun the SRAM test |
| `?` | help |

Exceptions are reported rather than silent -- `EXCEPTION sr=2700 pc=00100000`
-- and return to the prompt, with separate handlers for the seven-word bus and
address error frames.

Memory map, decoding on A23-A20:

| range | contents |
|---|---|
| `$000000` | boot ROM, 8KB M9K, read-only; reset SSP/PC vectors live here |
| `$100000` | SRAM, 512KB (CPU A1-A18 -> SRAM A0-A17, already wired that way) |
| `$F00001`, `$F00003` | UART data and status, odd addresses so `move.b` lands on `/LDS` and D7-D0 |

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

Watching the serial port:

```bash
picocom -b 115200 /dev/ttyUSB0      # Ctrl-A Ctrl-X to exit
```

UART1 is a CH340E, so it appears as `ttyUSB`, not the `ttyACM` an MCP2221A
gives. See `docs/board-notes.md` for why UART0 does not enumerate and for the
full FPGA pin map.
