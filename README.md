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

Bring-up. `M68kProbeTop` holds the 68SEC000 in reset and exercises UART1:
verified on hardware, banner out plus a clean echo of 11 test bytes including
`00`, `FF`, `AA` and `55`. 183 LEs, 11.3ns setup slack.

Next: the glue proper -- 68k bus interface, `/DTACK` generation, an M9K boot
ROM and a monitor. Planned memory map, decoding on A23-A20:

| range | contents |
|---|---|
| `$000000` | boot ROM, 8KB M9K, read-only; reset SSP/PC vectors live here |
| `$100000` | SRAM, 512KB (CPU A1-A18 -> SRAM A0-A17, already wired that way) |
| `$F00001`, `$F00003` | UART data and status, odd addresses so `move.b` lands on `/LDS` and D7-D0 |

## Tasks

| task | does |
|---|---|
| `sbt fitM68kProbe` | compile the bring-up bitstream |
| `sbt programM68kProbe` | load it over JTAG (volatile -- gone at power-down) |

Watching the serial port:

```bash
picocom -b 115200 /dev/ttyUSB0      # Ctrl-A Ctrl-X to exit
```

UART1 is a CH340E, so it appears as `ttyUSB`, not the `ttyACM` an MCP2221A
gives. See `docs/board-notes.md` for why UART0 does not enumerate and for the
full FPGA pin map.
