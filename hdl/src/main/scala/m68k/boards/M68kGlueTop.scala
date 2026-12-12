package m68k.boards

import spinal.core._
import spinal.lib._
import spinal.lib.com.uart._

// Glue logic, memory controller and boot ROM for the MC68SEC000 + CoreEP4CE6 carrier.
//
// The carrier wires the CPU and the SRAM together directly -- address and data are one shared
// bus, so there is no `sramA` or `sramD` here. The FPGA's job is to watch the address, drive the
// strobes, terminate every cycle with /DTACK, and drive the data bus only when it is itself the
// responder (boot ROM and UART reads). That makes this a much smaller component than the W65C02
// glue, which had to mux a page table into the address path.
//
// Memory map, decoded on A23-A20 alone. Each region therefore mirrors across its whole 1MB
// slot, which is deliberate: it costs nothing, and a monitor that accidentally reads $0F0000
// gets ROM rather than a hang.
//
//   $000000  boot ROM before the remap, SRAM after it -- see "remapping" below
//   $100000  SRAM, 512KB. CPU A1-A18 already reach the IS61WV25616's A0-A17 on the PCB.
//   $E00000  boot ROM, 8KB, read-only, ALWAYS visible and where ROM code actually executes
//   $F00001  UART data    (read: received byte; write: transmit byte)
//   $F00003  UART status  (bit 0 = RX ready, bit 1 = TX busy)
//   $F00005  SPI data     (write: start a transfer; read: what came back from the last one)
//   $F00007  SPI status   (bit 0 = busy, bit 1 = card-detect pin level)
//   $F00009  SPI control  (bit 0 = select the card, bit 1 = fast clock)
//   $F0000B  map control  (bit 0 = RAM at zero, bit 1 = allow writes below $400)
//
// ---- remapping, and why ----
//
// The 68000 has no VBR: the exception vector table is permanently at $000000. So whatever lives
// at zero owns every exception, every TRAP and every interrupt vector. With ROM there, loaded
// code can only get at them through some indirection the ROM provides -- which freezes a ROM ABI
// and still cannot hand over the reset vector. Putting RAM at zero instead is what real 68000
// machines did, for exactly this reason: the Amiga's ROM overlay, the ST's first-fetches trick,
// the Mac's VIA overlay bit.
//
// The CPU needs ROM at zero for precisely eight bytes -- the initial SSP at $000000 and the
// initial PC at $000004. The trick that makes the handover safe is that the ROM is linked at
// $E00000 and its reset vector points there, so ROM code never executes from region 0 at all
// and flipping the map cannot pull the ground out from under the code doing the flipping.
//
// SRAM stays visible at $100000 as well as at $000000, and that alias is load-bearing twice
// over. It lets the ROM populate the vector table before the flip, when $000000 is still
// read-only ROM; and because it is not region 0 it is exempt from the write protection below,
// so installing a vector is an ordinary write to $100000 + n while a null pointer writing to
// $000000 + n is trapped.
//
// A hardware reset clears the remap, so a power cycle always comes up with ROM at zero and the
// monitor reachable. That is deliberate: it is what keeps the board unbrickable.

//
// All of them sit at ODD addresses so that a `move.b` asserts /LDS and lands on D7-D0 -- the
// conventional place for an 8-bit peripheral on a 16-bit 68k bus. Reads replicate the byte into
// both lanes, so a word read works too and costs nothing. Decoded on A3-A1, so the I/O page has
// room for eight byte registers before anything has to move.
//
// Signal directions worth stating, because two of them are counter-intuitive and one was
// originally wrong here:
//   - /BR is a CPU INPUT (an external master asking for the bus) and /BG is a CPU OUTPUT (the
//     CPU granting it). So the FPGA drives /BR high and merely reads /BG. Getting this backwards
//     puts two drivers on /BG the moment anything asserts /BR.
//   - The UART nets are named from the CH340E's point of view, so the net called UART1_TxD is
//     this component's `rxd`. See the .qsf.
//
// /RESET and /HALT caveat: both are bidirectional open-drain on the 68SEC000 -- the CPU drives
// /RESET low for a RESET instruction and /HALT low on a double bus fault -- and this board has no
// pull-up on either. They are driven push-pull here because without pull-ups high-Z would float.
// The consequence is a hard constraint on the firmware: it must not execute RESET, and a double
// bus fault means contention rather than a clean halt. Two 10k resistors to 3V3 would remove the
// constraint; see docs/board-notes.md.
// `spy` builds a diagnostic variant rather than the production one. It is an elaboration-time
// flag, so the normal bitstream carries none of this logic. In spy mode the FPGA -- not the CPU
// -- owns the transmitter: it records the first 16 bus cycles the CPU starts and then streams
// them to the host as one raw binary record, decoded by tools/busspy.py. The point is to tell
// "the CPU never fetched anything" apart from "it fetched from the wrong address" and from "it
// came up in 8-bit mode", none of which a silent terminal distinguishes.
class M68kGlueTop(rom: Seq[Int], spy: Boolean = false) extends Component {
  val romWords = 4096 // 8KB, 16 bits wide
  require(rom.length == romWords, s"rom must be exactly $romWords words, got ${rom.length}")

  val io = new Bundle {
    val clk50 = in Bool() // 50MHz, CoreEP4CE6 onboard oscillator, pin 23 (CLK0)

    // ---- CPU bus, observed ----
    // A0 is included so that cpuA(n) always means An, with no off-by-one to get wrong. In
    // 16-bit mode it carries nothing /UDS and /LDS do not already say, and nothing reads it.
    val cpuA     = in UInt (24 bits)
    val cpuAsN   = in Bool()
    val cpuUdsN  = in Bool()
    val cpuLdsN  = in Bool()
    val cpuRwN   = in Bool()       // R/W: high = read
    val cpuFc    = in Bits (3 bits) // unused for now; needed later for interrupt acknowledge
    val cpuBgN   = in Bool()        // CPU output -- read only, never driven

    // ---- CPU control, driven ----
    val cpuResetN = out Bool()
    val cpuHaltN  = out Bool()
    val cpuMode   = out Bool()
    val cpuClk    = out Bool()
    val cpuDtackN = out Bool()
    val cpuBerrN  = out Bool()
    val cpuAvecN  = out Bool()
    val cpuIplN   = out Bits (3 bits)
    val cpuBrN    = out Bool()

    // ---- shared data bus ----
    val cpuD = inout(Analog(Bits(16 bits)))

    // ---- IS61WV25616 strobes (address comes straight off the CPU bus) ----
    val sramCeN = out Bool()
    val sramOeN = out Bool()
    val sramWeN = out Bool()
    val sramUbN = out Bool()
    val sramLbN = out Bool()

    // ---- UART1 (U4, CH340E) ----
    val rxd  = in Bool()
    val txd  = out Bool()
    val ctsN = out Bool()

    // ---- microSD, in SPI mode (J6) ----
    // The socket's SD-mode names are what the schematic uses, and the mapping to SPI is fixed by
    // the card: DAT3 is CS, CMD is the card's data IN (so our MOSI), DAT0 is its data OUT (our
    // MISO). DAT1 and DAT2 are unused in SPI mode and are left to the .qsf's blanket reserve,
    // which tri-states them with a weak pull-up -- which is what the SD spec asks for anyway.
    val sdCsN  = out Bool()
    val sdSclk = out Bool()
    val sdMosi = out Bool()
    val sdMiso = in Bool()
    val sdCd   = in Bool()

    // ---- status ----
    val led = out Bool()
  }
  noIoPrefix()

  val coreClock = ClockDomain(
    clock     = io.clk50,
    config    = ClockDomainConfig(clockEdge = RISING, resetKind = BOOT),
    frequency = ClockDomain.FixedFrequency(50 MHz)
  )

  val core = new ClockingArea(coreClock) {
    io.cpuMode  := True  // 16-bit data bus; sampled at reset, so constant is the safe choice
    io.cpuAvecN := True
    io.cpuIplN  := B"111"
    io.cpuBrN   := True  // no other bus master
    io.ctsN     := False // CTS# asserted: the bridge is always clear to send

    // ---- CPU clock: 50MHz / 8 = 6.25MHz, exactly 50% duty ----
    // The 68000 needs the duty cycle, not just the frequency. Deliberately slow: a 68000 bus
    // cycle is 4 CPU clocks = 640ns here, which is 32 clk50 ticks, so nothing downstream is
    // remotely tight and the first thing to get right is correctness.
    // Driven by the debugger further down. Stopping the CPU's clock is explicitly sanctioned by
    // the MC68SEC000 datasheet -- "Static design allows for stopping the processor clock", and
    // the low-power section adds that state is kept: "power consumption is reduced to its
    // quiescent value while maintaining the internal state of the processor". That is specific
    // to this part: the M68000 family user's manual says in section 3.9 that the clock "should
    // not be gated off at any time", and its AC characteristics give a 4MHz minimum, both of
    // which describe the older NMOS parts.
    //
    // The datasheet does not give the procedure -- it defers to "Addendum to M68000 8-/16-/32-
    // Bit Microprocessor Users Manual, M68000 UMAD/AD", which we do not have -- so any
    // constraint on WHICH phase to stop in is unknown. The clock is therefore always parked
    // LOW, by letting a high phase finish before holding, so that whatever the rule turns out
    // to be the behaviour is at least consistent and documented.
    val clkStop  = Reg(Bool()) init False
    val clkSteps = Reg(UInt(16 bits)) init 0

    val clkDiv    = Reg(UInt(2 bits)) init 0
    val cpuClkReg = Reg(Bool()) init False
    clkDiv := clkDiv + 1
    when(clkDiv === 3) {
      // `|| cpuClkReg` is what parks it low: a stop requested while the clock is high still
      // allows that one toggle, so it comes to rest in the low phase and never mid-high.
      when(!clkStop || clkSteps =/= 0 || cpuClkReg) {
        cpuClkReg := !cpuClkReg
        when(clkStop && clkSteps =/= 0) { clkSteps := clkSteps - 1 }
      }
    }
    io.cpuClk := cpuClkReg

    // ---- power-on reset: /RESET and /HALT together for ~168ms ----
    // The 68000 requires both asserted simultaneously for a power-on reset, for at least 100ms.
    // A 24-bit counter's msb sets after 8.39M ticks = 168ms at 50MHz.
    val resetCount = Reg(UInt(24 bits)) init 0
    val porDone    = resetCount.msb
    when(!porDone) { resetCount := resetCount + 1 }
    io.cpuResetN := porDone
    io.cpuHaltN  := porDone

    // ---- heartbeat on D69, so "bitstream alive" is distinguishable from "CPU alive" ----
    val hb = Reg(UInt(25 bits)) init 0
    hb := hb + 1
    io.led := hb.msb

    // ---- bus cycle ----
    // The CPU's strobes are generated from cpuClk, which this component divides down from the
    // same clk50 it is sampled in, so they are not truly asynchronous -- but they are not
    // phase-aligned to clk50 edges either, and BufferCC costs two flip-flops. The address is
    // sampled combinationally: the 68000 drives it a full clock before /AS falls, and /AS has
    // then been through two more stages here, so it has been stable for well over 100ns.
    // ---- map control ----
    // Both default to the safe state at reset: ROM at zero so the CPU can find its vectors, and
    // writes below $400 refused so a stray pointer cannot quietly eat the vector table the
    // moment RAM appears there.
    val ramAtZero = Reg(Bool()) init False
    val vecOpen   = Reg(Bool()) init False

    val asN  = BufferCC(io.cpuAsN,  init = True)
    val udsN = BufferCC(io.cpuUdsN, init = True)
    val ldsN = BufferCC(io.cpuLdsN, init = True)
    val rwN  = BufferCC(io.cpuRwN,  init = True)

    val cycleActive = !asN
    val region      = io.cpuA(23 downto 20)
    val lowRegion   = region === 0x0
    val isRom       = cycleActive && (region === 0xE || (lowRegion && !ramAtZero))
    val isSram      = cycleActive && (region === 0x1 || (lowRegion && ramAtZero))
    val isIo        = cycleActive && region === 0xF

    // /DTACK after a fixed settling count rather than per-region: the slowest responder is the
    // M9K's registered read at one clk50 tick, and 3 ticks (60ns) covers that with room spare
    // while still being far inside the 68000's window (it samples /DTACK at the end of S4, about
    // 240ns after /AS falls at 6.25MHz).
    val waitCount = Reg(UInt(3 bits)) init 0
    when(cycleActive) {
      when(waitCount =/= 7) { waitCount := waitCount + 1 }
    } otherwise {
      waitCount := 0
    }
    val ready = waitCount >= 3

    // ---- vector table write protection ----
    // With RAM at zero, a null or wild pointer writes over the vector table and the damage shows
    // up at the next exception, or at the next reset, a long way from the cause. One comparator
    // turns that into a bus error that names the address instead.
    //
    // Only region 0 is protected, which is what makes it usable: the same cells are reachable at
    // $100000, so installing a vector is an ordinary write there and needs no ceremony, while
    // `*(long *)0 = x` is caught. `vecOpen` exists for code that would rather write at zero
    // directly.
    val vecWrite = cycleActive && !rwN && lowRegion && ramAtZero && !vecOpen &&
                   io.cpuA < U(0x400, 24 bits)

    // Driven by the debug unit below. Declared here because /DTACK is assigned next and the
    // whole mechanism is withholding it: the 68000 inserts wait states for as long as /DTACK is
    // absent, which freezes the CPU mid-cycle with the address, data, FC and strobes all still
    // on the bus. That is documented asynchronous bus behaviour -- unlike gating the clock,
    // which the M68000 user's manual explicitly warns against (section 3.9) and which the AC
    // characteristics forbid anyway by specifying a 4MHz minimum.
    val dbgStall = Bool()

    // Unmapped addresses are acknowledged too, rather than left to time out into /BERR. With no
    // bus-error handler in the firmware yet, a hang is harder to diagnose than a read of $FFFF,
    // and this way a mistyped monitor address cannot wedge the board. A protected write is the
    // one case that is deliberately NOT acknowledged: /BERR goes out instead, and /DTACK is
    // withheld so the CPU takes the bus error rather than seeing both at once.
    io.cpuDtackN := !(cycleActive && ready && !vecWrite && !dbgStall)
    io.cpuBerrN  := !(vecWrite && ready)

    // ---- SRAM strobes ----
    // CE# on /AS, but the write strobe on /UDS//LDS, which is the point of the 68000 asserting
    // the data strobes a clock later than /AS on a write: data is valid by then. The IS61WV25616
    // latches on the rising edge of WE#, which happens when the data strobes release at S7,
    // while the CPU is still driving data.
    // A protected write must not reach the chip, or the bus error would report a fault that had
    // already happened.
    val sramActive = isSram && !vecWrite
    // Ticks of clk50 since the synchronised /AS asserted. Used by the strobe variants just below,
    // the write qualifier, the bus trace and the coherency checker, so it lives ahead of them all.
    val capCnt = Reg(UInt(5 bits)) init 0
    when(cycleActive) {
      when(capCnt =/= U(capCnt.maxValue)) { capCnt := capCnt + 1 }
    } otherwise {
      capCnt := 0
    }

    // Three SRAM strobe variants, switchable at run time from the debugger ('J' bits 3-5) so they
    // can be A/B tested on ONE bitstream: every rebuild moves the fault they are aimed at.
    //
    // laneStag is ON by default and is THE FIX for the SRAM corruption that survived the /WE
    // fixes. Measured on one bitstream with tests/t_reads (MOVEM reads of $FFFF/$0000), changed
    // words per million reads: original strobes 5,571 and 5,561 (controls at start and end),
    // ceEndRaw 9,734, ceLate 406, laneStag 0 -- and 0 in 19.3 million reads over every read style
    // and data pattern. t_fatfs, which failed deterministically, flipped fail/pass/fail/pass with
    // the switch alone. The SRAM corrupts ITSELF when it turns on all 16 outputs at once: an 8ns
    // part driving 16 heavily loaded lines (CPU, FPGA, an LED and 680R, a header stub) off four
    // 0402s of decoupling for the whole carrier. Eight at a time does not. See
    // docs/board-notes.md, "The SRAM corrupts itself when all 16 outputs switch at once".
    //
    // ceEndRaw: release /CE on the RAW /AS pin as well. /CE is otherwise built from the
    //   synchronised /AS, so it outlives the CPU's /AS by 20-40ns -- while the 68000 only holds
    //   the address for 30ns after /AS negates (parameter 13, 8MHz part). So /CE can still be low
    //   while the address lines are already moving to the next cycle's address.
    // ceLate:   assert /CE two ticks after /OE, /UB and /LB, so the four strobes do not all fall
    //   on the same edge.
    // laneStag: on reads, enable the upper byte lane after the lower, so the SRAM switches 8 of
    //   its outputs at a time instead of 16. Writes are untouched: their strobes come later.
    val ceEndRaw = Reg(Bool()) init False
    val ceLate   = Reg(Bool()) init False
    val laneStag = Reg(Bool()) init True
    io.sramCeN := !(sramActive && (!ceLate || capCnt >= 2) && (!ceEndRaw || !io.cpuAsN))
    io.sramOeN := !(sramActive && rwN)

    // The SRAM write pulse is a FIXED-LENGTH REGISTERED pulse that ends about 100ns before the
    // 68000 can end its write cycle. It is the second fix to this strobe, and the reasoning is
    // worth keeping because the first one was right in principle and still lost.
    //
    // Fix one: /WE had been built from the BufferCC'd copies of the CPU strobes alone, so it
    // stayed asserted 20-60ns after the CPU ended the cycle, while the 68000 only guarantees the
    // address and data for 15ns after /AS and /DS negate (parameter 13). The SRAM wrote whatever
    // was on the bus to wherever the address had moved. Gating /WE with the raw /UDS and /LDS pins
    // as well made it end within the path delay of those pins -- 10.5 to 11.3ns in the slow-corner
    // timing model of the build that still failed.
    //
    // That left a 2-4ns margin against the 15ns hold, set by whatever route the placer chose, and
    // the SDC allowed those pin-to-pin paths up to 80ns. The proof it was not enough: the same
    // t_mstat image failed once in 3000 iterations on one bitstream and at a fixed address almost
    // every run on the next, when the only change was the FPGA -- and the corrupted byte, at
    // $1020D6, was never the target of any CPU write cycle. The stray writes land at addresses
    // the bus passes THROUGH while its lines are switching from one cycle's address to the next.
    //
    // So stop racing the CPU at all. The FPGA generates the CPU clock and paces every cycle with
    // /DTACK, so it knows the 68000 cannot negate /DS before S7. At 6.25MHz the synchronised
    // write strobe is seen around 390ns into the cycle and /DS negates around 590ns: a pulse of
    // WE_TICKS clk50 ticks, registered, ends near 490ns, giving 80ns of write time (SRAM tWP is
    // tens of ns) and about 100ns of margin before the address can move. No route length matters.
    //
    // The raw-strobe gate is kept as a backstop and should never be the thing that ends the pulse.
    // At 8.33MHz -- the fastest the CPU clock may be driven -- the pulse still ends before /DS.
    val WE_TICKS   = 4

    // WHICH cycles may write. Both fixes above only fixed where the pulse ENDS. This guards where
    // it can START, and is the subject of the third fix.
    //
    // The 68000 asserts /UDS and /LDS together with /AS on a read, but a full clock LATER on a
    // write. Before this, a write was any cycle where the synchronised R/W read low while the
    // data strobes were asserted -- and on a read that follows a write, R/W rises at the cycle
    // boundary while the read's strobes come early, so for a tick or two all three conditions
    // can hold at once. /WE then fires DURING A READ and the SRAM latches whatever is on the
    // bus into the cell being read. That matches what was observed: every corrupted cell was a
    // read address, usually code being fetched, and six of seven corruptions only ever SET bits.
    //
    // So a write must also have the write's timing: the strobes must NOT already be asserted at
    // tick 2, which is when a read's are. That is the bus protocol's own signature of a write
    // cycle, and it cannot be fooled by R/W being slow, late or glitchy at the boundary. It does
    // exclude the second half of a TAS read-modify-write, which nothing on this board uses.
    //
    // wrSafe makes it switchable, deliberately: every FPGA rebuild moves this fault, so the only
    // clean experiment is to A/B the fix on ONE placement. It defaults on.
    val wrSafe    = Reg(Bool()) init True
    val dsEarly   = Reg(Bool()) init False
    val dirKnown  = Reg(Bool()) init False
    when(!cycleActive) { dirKnown := False }
    when(cycleActive && capCnt === 2) {
      dsEarly  := !udsN || !ldsN
      dirKnown := True
    }
    val wantWrite  = sramActive && !rwN && (!udsN || !ldsN) &&
                     (!wrSafe || (dirKnown && !dsEarly))
    val weCount    = Reg(UInt(3 bits)) init 0
    val wePulse    = Reg(Bool()) init False
    when(!wantWrite) {
      weCount := 0
      wePulse := False
    } otherwise {
      when(weCount =/= 7) { weCount := weCount + 1 }
      wePulse := weCount < WE_TICKS
    }
    io.sramWeN := !(wePulse && (!io.cpuUdsN || !io.cpuLdsN))
    io.sramUbN := !(sramActive && !udsN && (!laneStag || !rwN || capCnt >= 3))
    io.sramLbN := !(sramActive && !ldsN)

    // ---- boot ROM: 4096 x 16 in M9K ----
    // readSync, not readAsync, and that is the whole reason it fits: measured on this device, a
    // registered read infers M9K while an asynchronous one becomes LUTs (the w65c02 project's
    // bootstrap burns 1,166 LEs on 4KB that way). The one-tick latency is absorbed by `ready`.
    val romMem  = Mem(Bits(16 bits), romWords) init (rom.map(v => B(v & 0xFFFF, 16 bits)))
    val romData = romMem.readSync(io.cpuA(12 downto 1))

    // ---- UART1, 115200 8N1 ----
    val uartCtrl = new UartCtrl(UartCtrlGenerics(clockDividerWidth = 8))
    uartCtrl.io.config.setClockDivider(115200 Hz)
    uartCtrl.io.config.frame.dataLength := 7 // => 8 bits
    uartCtrl.io.config.frame.parity     := UartParityType.NONE
    uartCtrl.io.config.frame.stop       := UartStopType.ONE
    uartCtrl.io.writeBreak := False
    uartCtrl.io.uart.rxd := io.rxd
    io.txd := uartCtrl.io.uart.txd

    val rxData  = Reg(Bits(8 bits)) init 0
    val rxReady = Reg(Bool()) init False
    val txData  = Reg(Bits(8 bits)) init 0
    val txBusy  = Reg(Bool()) init False

    val dbgMode   = Reg(Bool()) init False   // the debugger owns the UART
    val dbgRxValid = Bool()
    val dbgRxByte  = Bits(8 bits)

    // In debug mode the received byte goes to the command parser instead of the CPU's register,
    // and `ready` is unconditional so a command is never held up by a byte the CPU never read.
    uartCtrl.io.read.ready   := dbgMode ? True | !rxReady
    uartCtrl.io.write.valid  := txBusy
    uartCtrl.io.write.payload := txData

    // A holding register rather than a one-tick pulse onto uartCtrl.io.write: UartCtrlTx's
    // `ready` is not a level-sensitive Stream-ready, and a pulse gets dropped. Same pattern, and
    // the same reason, as the w65c02 glue's uartTxBusy.
    when(uartCtrl.io.write.fire) { txBusy := False }

    // ---- SPI master for the microSD card ----
    // Mode 0, MSB first, byte at a time: SCLK idles low, the card samples MOSI on the rising
    // edge and we sample MISO on the same edge. That is what an SD card in SPI mode requires,
    // and it is also the cheapest thing to build -- one half-period counter and a shift
    // register.
    //
    // Two clock rates, because the card demands both: an SD card must be initialised at no more
    // than 400kHz and only then allowed faster. 50MHz/128 = 391kHz and 50MHz/16 = 3.125MHz, and
    // selecting between them is one register bit rather than a programmable divider nobody would
    // ever set to a third value. Why 3.125MHz and not the 25MHz the card would allow: see the
    // note on the MISO synchroniser below.
    //
    // Byte at a time rather than a sector at a time, and deliberately: the firmware polls `busy`
    // between bytes, which costs about 20 CPU clocks (3.2us) against the 0.64us the transfer
    // itself takes at 12.5MHz. A 512-byte sector therefore lands at roughly 2ms, so a 32KB boot
    // image is ~130ms. That is fast enough that a DMA engine would be optimising the wrong
    // thing, and a polled byte interface is something the monitor can drive by hand to debug a
    // card -- which is the part that actually matters during bring-up.
    val spiFast  = Reg(Bool()) init False
    val spiCsOn  = Reg(Bool()) init False   // "select the card": the pin is active-low
    val spiShift = Reg(Bits(8 bits)) init 0
    val spiRx    = Reg(Bits(8 bits)) init 0
    val spiPhase = Reg(UInt(5 bits)) init 0 // half-clock phases left; 16 = one byte
    val spiSclk  = Reg(Bool()) init False
    val spiHalf  = Reg(UInt(7 bits)) init 0
    val spiBusy  = spiPhase =/= 0

    // MISO is genuinely asynchronous to clk50 -- it comes out of the card -- so it is registered
    // twice before being shifted in. Without this a sector read is a coin flip.
    //
    // That synchroniser is what sets the clock ceiling, and it is worth being explicit about why
    // rather than picking a rate that looks fast. Sampling happens on the rising edge, as mode 0
    // requires, and the value seen there is the pin's level two clk50 ticks (40ns) earlier. So
    // the card's output must be settled 40ns before each rising edge -- i.e. it has
    // (half-period - 40ns) after the previous falling edge in which to drive the next bit.
    //
    // At 12.5MHz the half-period IS 40ns, leaving a budget of zero, and that is not a
    // theoretical worry: at that rate every transfer failed on hardware while initialisation at
    // 391kHz worked perfectly. Sampling on the falling edge instead looks like it should fix it
    // and made things worse -- initialisation stopped working too -- so the rate is what gets
    // fixed here, not the edge.
    //
    // 50MHz/16 = 3.125MHz gives a 160ns half-period and therefore 120ns of settling budget,
    // comfortably past anything an SD card needs. The throughput cost is close to nothing,
    // because the bottleneck is not the SPI clock: the CPU's polled byte loop costs about 3.2us
    // per byte against 2.56us for the transfer itself, so the card is already waiting for the
    // 68000 rather than the other way round.
    val miso = BufferCC(io.sdMiso, init = False)

    // A programmable half-period, so the SPI clock can be swept to find where the transport
    // actually falls over rather than guessing. The rate is 50MHz / (2 * (halfLimit + 1)):
    //
    //   63 -> 391kHz   15 -> 1.56MHz   7 -> 3.125MHz   3 -> 6.25MHz   1 -> 12.5MHz
    //
    // Zero means "use the old two-rate SPI_FAST bit", so the boot ROM and every existing image
    // keep working untouched -- this board's bootstrap is frozen and must not need a rebuild to
    // match a debugging feature.
    val spiDiv    = Reg(UInt(7 bits)) init 0
    val halfLimit = (spiDiv =/= 0) ? spiDiv | (spiFast ? U(7, 7 bits) | U(63, 7 bits))

    when(spiBusy) {
      when(spiHalf === halfLimit) {
        spiHalf  := 0
        spiPhase := spiPhase - 1
        when(!spiSclk) {
          // Rising edge: the card takes MOSI now, and its own bit is on MISO now.
          spiSclk := True
          spiRx   := spiRx(6 downto 0) ## miso
        } otherwise {
          // Falling edge: advance to the next bit, so MOSI is settled well before the next rise.
          spiSclk  := False
          spiShift := spiShift(6 downto 0) ## False
        }
      } otherwise {
        spiHalf := spiHalf + 1
      }
    }

    io.sdSclk := spiSclk
    io.sdCsN  := !spiCsOn
    // High when idle: a deselected card should see MOSI high, and the 74 warm-up clocks the
    // initialisation sequence needs are sent as $FF bytes anyway.
    io.sdMosi := spiBusy ? spiShift.msb | True

    val spiStatus = B(0, 6 bits) ## io.sdCd ## spiBusy

    // One side effect per bus cycle. Without this latch a read of the data register would
    // consume the received byte on every clk50 tick the cycle is open -- 32 of them -- and a
    // write would restart the transmitter just as many times.
    val accessDone = Reg(Bool()) init False
    when(!cycleActive) { accessDone := False }
    val doAccess = cycleActive && ready && !accessDone
    when(doAccess) { accessDone := True }

    val ioReg = io.cpuA(3 downto 1) // 0 UART data, 1 UART status, 2 SPI data, 3 SPI status,
                                    // 4 SPI control, 5 map control, 6 SPI clock divider
    when(doAccess && isIo) {
      when(rwN) {
        when(ioReg === 0) { rxReady := False } // reading the data register consumes the byte
      } otherwise {
        // In spy mode the FPGA owns the transmitter, so a CPU write is accepted and discarded
        // rather than fighting the dump for it.
        if (!spy) {
          when(ioReg === 0) {
            txData := io.cpuD(7 downto 0)
            txBusy := True
          }
        }
        // A write to the SPI data register starts a transfer. Ignored while one is in flight:
        // the firmware polls `busy`, but a dropped byte and a corrupted one are very different
        // things to debug, and refusing costs one comparator.
        when(ioReg === 2 && !spiBusy) {
          spiShift := io.cpuD(7 downto 0)
          spiRx    := 0
          spiSclk  := False
          spiHalf  := 0
          spiPhase := 16
        }
        when(ioReg === 4) {
          spiCsOn := io.cpuD(0)
          spiFast := io.cpuD(1)
        }
        when(ioReg === 6) { spiDiv := io.cpuD(6 downto 0).asUInt }
        when(ioReg === 5) {
          ramAtZero := io.cpuD(0)
          vecOpen   := io.cpuD(1)
        }
      }
    }
    // After the consume above, so a byte arriving in the same tick as a read is kept rather than
    // dropped. (uartCtrl.io.read.ready gating means they cannot actually coincide, but the
    // ordering should not be the thing holding that together.)
    dbgRxValid := uartCtrl.io.read.fire && dbgMode
    dbgRxByte  := uartCtrl.io.read.payload
    when(uartCtrl.io.read.fire && !dbgMode) {
      rxData  := uartCtrl.io.read.payload
      rxReady := True
    }

    val uartStatus = B(0, 6 bits) ## txBusy ## rxReady

    // ---- hardware debugger ----
    //
    // The FPGA generates the CPU's clock and terminates every one of its bus cycles, which makes
    // it the natural place for a debugger: it can stop the CPU between bus cycles, watch every
    // address it touches, and keep a history -- none of which the CPU can be asked to do about
    // itself, and all of which stay true when the CPU is wedged.
    //
    // Entry is a serial BREAK rather than an escape byte, and that matters: the serial loader
    // sends arbitrary binary, so any in-band escape sequence would eventually appear in a
    // payload. A break holds the line low for longer than a character frame, which no data byte
    // can do, and the host sends one with tcsendbreak().
    //
    // What it does NOT do is read memory. That would mean driving the address bus, so cpuA would
    // have to become bidirectional -- real contention risk on this board -- and it is not needed:
    // the monitor reads memory perfectly well while the CPU is running.

    // Break detection. At 115200 a bit is 8.68us = 434 ticks of clk50, and the longest a valid
    // frame can hold the line low is 9 bits (start plus eight zero data bits) = 3906 ticks.
    // 6000 is comfortably past that and comfortably inside a 10-bit break.
    val rxdLow   = Reg(UInt(13 bits)) init 0
    val rxdSync  = BufferCC(io.rxd, init = True)
    when(!rxdSync) {
      when(rxdLow =/= U(6000, 13 bits)) { rxdLow := rxdLow + 1 }
    } otherwise {
      rxdLow := 0
    }
    val breakSeen = rxdLow === U(6000, 13 bits)
    when(breakSeen) { dbgMode := True }

    // Freeze and step. `stepLeft` is a budget of bus cycles the CPU may still complete; when it
    // reaches zero and `freeze` is set, /DTACK stops arriving and the CPU waits in the cycle it
    // has already started -- so the bus still shows what it was doing when it stopped.
    val freeze   = Reg(Bool()) init False
    val stepLeft = Reg(UInt(16 bits)) init 0
    val asNPrev  = RegNext(asN) init True
    val cycleEnd = asN && !asNPrev
    when(cycleEnd && stepLeft =/= 0) { stepLeft := stepLeft - 1 }
    dbgStall := freeze && stepLeft === 0

    // Watchpoint. Compared while the cycle is settling and well before the CPU samples /DTACK
    // at the end of S4, so a hit freezes the CPU ON the offending cycle rather than after it.
    val wpAddr  = Reg(UInt(24 bits)) init 0
    val wpMask  = Reg(UInt(24 bits)) init 0
    val wpWrite = Reg(Bool()) init False
    val wpRead  = Reg(Bool()) init False
    val wpOn    = Reg(Bool()) init False
    // Qualifying on the function code is what makes a wild jump catchable. An address range on
    // its own cannot distinguish the CPU FETCHING from high SRAM, which is the bug, from the
    // stack living up there, which is normal -- and the stack generates far more traffic, so an
    // unqualified watchpoint fires on the wrong thing immediately. FC separates them cleanly:
    // supervisor program is 110, supervisor data 101. With wpFcMask zero the FC is ignored,
    // which is the original behaviour.
    val wpFc     = Reg(Bits(3 bits)) init 0
    val wpFcMask = Reg(Bits(3 bits)) init 0
    val wpHit   = cycleActive && ready && wpOn && porDone &&
                  ((io.cpuA & wpMask) === (wpAddr & wpMask)) &&
                  ((io.cpuFc & wpFcMask) === (wpFc & wpFcMask)) &&
                  ((!rwN && wpWrite) || (rwN && wpRead))
    when(wpHit) { freeze := True }

    // Trace ring. 256 cycles of 8 bytes, captured 120ns into each cycle for the same reason the
    // bus spy does: the 68000 asserts /UDS and /LDS a clock after /AS on a write, and the data
    // bus is only meaningful once whoever is answering has driven it.
    val trDepth = 1024
    val trMem   = Mem(Bits(64 bits), trDepth)
    val trWr    = Reg(UInt(10 bits)) init 0
    val trCount = Reg(UInt(16 bits)) init 0
    val trSeq   = Reg(UInt(8 bits)) init 0
    val trFlags = B(0, 3 bits) ## dbgStall ## rwN ## udsN ## ldsN ## False
    val trFc    = B(0, 5 bits) ## io.cpuFc
    // 8 bytes exactly: flags, fc, seq, A23-16, A15-8, A7-0, D15-8, D7-0. The sequence byte pads
    // the record to a power of two -- which is what lets the host index it with a shift instead
    // of a divide -- and earns its place by letting the host see that records are contiguous.
    val trRec   = trFlags ## trFc ## trSeq.asBits ## io.cpuA.asBits ## io.cpuD
    // WHERE in the cycle to capture, which took two attempts to get right and is worth the
    // arithmetic. At 6.25MHz a clock is 160ns: /AS falls at S2 and rises at S7, so it is low for
    // about 400ns of the 640ns cycle, and `cycleActive` -- two BufferCC stages behind it -- is
    // true for about 20 ticks of clk50.
    //
    // On a write the 68000 asserts /UDS and /LDS a full clock AFTER /AS and drives the data
    // later still, so capturing at tick 6 (what the bus spy uses) reports both strobes
    // deasserted and cannot tell a byte write from a word one -- which is exactly what the
    // first working trace showed. Capturing at tick 20 fixed the strobes and then traced almost
    // nothing, because 20 is the very end of the window and most cycles never reach it.
    //
    // Tick 12 is the middle: comfortably after the strobes appear and comfortably before /AS
    // releases. `waitCount` cannot be used for this at all -- it is 3 bits and saturates at 7.
    // capCnt is declared with the SRAM strobes, which need it to classify cycles.
    // Capture stops while the host is attached, and that is a correctness requirement rather
    // than an optimisation. The readout indexes the ring from trWr, so if trWr keeps advancing
    // during a dump then every byte comes from a different window and the records interleave --
    // observed as sequence numbers running 54, 28, 2, 232, 206, descending by 26 with wraps,
    // instead of incrementing by one. Freezing the ring on attach makes a dump coherent by
    // construction, whether or not the CPU happens to be frozen too.
    val trCap   = cycleActive && capCnt === 12 && porDone && !dbgMode
    when(trCap) {
      trMem.write(trWr, trRec)
      trWr  := trWr + 1
      trSeq := trSeq + 1
      when(trCount =/= U(trCount.maxValue)) { trCount := trCount + 1 }
    }

    // ---- shadow-memory coherency checker ----
    //
    // Every SRAM read is compared with the last data the CPU wrote to that cell. It exists for
    // one fault: after the /WE fix, a MOVEM restore read two longs back with the LOW byte wrong
    // -- $0017FF54 as $0017FFDD and a return address $001027A8 as $0010277B -- and the bus trace
    // showed no write in between carrying either value. The high bytes were right both times,
    // which an address glitch would almost never produce, so the question is narrow: does a
    // read return data that differs from what was written? The FPGA sees every write, so it can
    // answer that on every read, without waiting for a corrupted value to happen to be a return
    // address and crash something.
    //
    // A 1024-entry table indexed by A10-A1, tagged with A18-A11 -- the PHYSICAL SRAM address, so
    // a write through the $100000 alias and a read through the $000000 alias are the same cell.
    // Each byte is tracked separately because byte writes are common and a byte never written
    // must never be compared. Only the CPU writes this SRAM, so the table cannot be stale: a
    // mismatch is either a write the glue performed that the CPU did not make, or a read that
    // came back wrong, and both are exactly the class of fault being hunted.
    //
    // Two comparisons per read. Sample A is taken at tick 5 and judged at tick 6, which is
    // BEFORE the CPU samples /DTACK (about tick 9), so a mismatch there can freeze the CPU
    // inside the bad read with the cell still on the bus. Sample B is taken at tick 11, beside
    // the trace's own sample. Good at A and bad at B means the data CHANGED during the read.
    // Both samples come from a register, never straight from the pins, so a bus genuinely in
    // flux cannot make a metastable sample manufacture a mismatch.
    val chkEn     = Reg(Bool()) init True
    val chkFreeze = Reg(Bool()) init False
    val chkReads  = Reg(UInt(32 bits)) init 0     // reads actually compared
    val chkBadN   = Reg(UInt(32 bits)) init 0     // reads that mismatched
    val chkAddr   = Reg(UInt(24 bits)) init 0
    val chkWant   = Reg(Bits(16 bits)) init 0
    val chkGotA   = Reg(Bits(16 bits)) init 0
    val chkGotB   = Reg(Bits(16 bits)) init 0
    val chkFlags  = Reg(Bits(4 bits)) init 0      // hi@A, lo@A, hi@B, lo@B

    val dReg    = RegNext(io.cpuD)
    val shMem   = Mem(Bits(26 bits), 1024)        // vhi, vlo, tag[8], data[16]
    val shIdx   = io.cpuA(10 downto 1)
    val shTag   = io.cpuA(18 downto 11).asBits
    val shEnt   = shMem.readSync(shIdx)
    val eVhi    = shEnt(25)
    val eVlo    = shEnt(24)
    val eTag    = shEnt(23 downto 16)
    val eDhi    = shEnt(15 downto 8)
    val eDlo    = shEnt(7 downto 0)
    val tagHit  = eTag === shTag
    val sramCyc = isSram && !vecWrite && porDone && chkEn
    val misHi   = tagHit && eVhi && !udsN && dReg(15 downto 8) =/= eDhi
    val misLo   = tagHit && eVlo && !ldsN && dReg(7 downto 0)  =/= eDlo
    val chkA    = sramCyc && rwN && capCnt === 6
    val chkB    = sramCyc && rwN && capCnt === 12

    val pGotA = Reg(Bits(16 bits)) init 0
    val pMisA = Reg(Bits(2 bits)) init 0
    when(chkA) {
      pGotA := dReg
      pMisA := misHi ## misLo
      when((misHi || misLo) && chkFreeze) { freeze := True }   // before /DTACK is sampled
    }
    when(chkB) {
      val misB = misHi ## misLo
      when(tagHit && ((eVhi && !udsN) || (eVlo && !ldsN))) { chkReads := chkReads + 1 }
      when(pMisA =/= 0 || misB =/= 0) {
        chkBadN  := chkBadN + 1
        chkAddr  := io.cpuA
        chkWant  := eDhi ## eDlo
        chkGotA  := pGotA
        chkGotB  := dReg
        chkFlags := pMisA ## misB
        when(chkFreeze) { freeze := True }
      }
    }
    // Writes: record the bytes actually written, merging with the other byte when the entry
    // already describes the same cell. Taken at tick 12, by which point a write's data and
    // strobes have both been valid for a long time.
    when(sramCyc && !rwN && capCnt === 12) {
      val nVhi = !udsN || (tagHit && eVhi)
      val nVlo = !ldsN || (tagHit && eVlo)
      val nDhi = (!udsN) ? dReg(15 downto 8) | eDhi
      val nDlo = (!ldsN) ? dReg(7 downto 0)  | eDlo
      shMem.write(shIdx, nVhi ## nVlo ## shTag ## nDhi ## nDlo)
    }

    // ---- bus anomaly detector ----
    //
    // Counts, on every cycle, the conditions that can make the glue write when the CPU did not
    // mean it to. `rdLateRw` is the hazard the write qualifier above now blocks: a cycle whose
    // data strobes arrived with /AS (read timing) while synchronised R/W still read low. The
    // other two should never happen at all -- R/W or A18-A1 changing between tick 2 and tick 16,
    // which is well inside the cycle on both sides. Address and R/W are sampled through a
    // register, so a bus genuinely in flux cannot make metastability invent an event.
    val aReg     = RegNext(io.cpuA(18 downto 1))
    val cycA     = Reg(UInt(18 bits)) init 0
    val cycRwN   = Reg(Bool()) init True
    val anRdLate = Reg(UInt(32 bits)) init 0
    val anRw     = Reg(UInt(32 bits)) init 0
    val anAddr   = Reg(UInt(32 bits)) init 0
    val anLastA  = Reg(UInt(18 bits)) init 0
    val anSeenA  = Reg(UInt(18 bits)) init 0
    val anFlags  = Reg(Bits(3 bits)) init 0       // rdLateRw, rw changed, address changed
    val anFreeze = Reg(Bool()) init False
    val anRwHit  = Reg(Bool()) init False         // once per cycle, not once per tick
    val anAdHit  = Reg(Bool()) init False
    when(!cycleActive) { anRwHit := False; anAdHit := False }
    when(cycleActive && capCnt === 2 && porDone) {
      cycA   := aReg
      cycRwN := rwN
      when((!udsN || !ldsN) && !rwN) {
        anRdLate := anRdLate + 1
        anLastA  := aReg; anSeenA := aReg; anFlags := B"100"
        when(anFreeze) { freeze := True }
      }
    }
    when(cycleActive && capCnt >= 3 && capCnt <= 16 && porDone) {
      when(rwN =/= cycRwN && !anRwHit) {
        anRwHit := True
        anRw    := anRw + 1
        anLastA := cycA; anSeenA := aReg; anFlags := B"010"
        when(anFreeze) { freeze := True }
      }
      when(aReg =/= cycA && !anAdHit) {
        anAdHit := True
        anAddr  := anAddr + 1
        anLastA := cycA; anSeenA := aReg; anFlags := B"001"
        when(anFreeze) { freeze := True }
      }
    }

    // Command parser. Commands are one byte, some followed by a fixed number of argument bytes;
    // every command answers, so the host is never left guessing whether one was seen.
    val CMD_IDENT = 0x3F  // '?'  -> 8 bytes of identity
    val CMD_HALT  = 0x68  // 'h'
    val CMD_RUN   = 0x72  // 'r'
    val CMD_STEP  = 0x73  // 's'  one bus cycle
    val CMD_STEPN = 0x53  // 'S'  + 2 bytes, big-endian count
    val CMD_STATE = 0x67  // 'g'  -> 10 bytes of current bus state
    val CMD_WATCH = 0x77  // 'w'  + 8 bytes: addr[3], mask[3], flags, fc
    val CMD_TRACE = 0x74  // 't'  -> 2 bytes count then 256 records
    val CMD_EXIT  = 0x78  // 'x'  hand the UART back to the CPU
    val CMD_CSTOP = 0x63  // 'c'  stop the CPU clock outright, parked low
    val CMD_CSTEP = 0x43  // 'C'  + 2 bytes: advance that many clock half-cycles, then stop
    val CMD_CHKGET = 0x6B // 'k'  -> 18 bytes: the coherency checker's counters and last miss
    val CMD_CHKSET = 0x4B // 'K'  + 1 byte: bit0 enable, bit1 freeze on a miss, bit2 clear
    val CMD_ANGET  = 0x6A // 'j'  -> 18 bytes: the bus anomaly detector's counters and last event
    val CMD_ANSET  = 0x4A // 'J'  + 1 byte: bit0 wrSafe (the write qualifier), bit1 freeze, bit2 clear,
                          //      bits 3-5 the SRAM strobe variants ceEndRaw, ceLate, laneStag

    val dbgCmd   = Reg(Bits(8 bits)) init 0
    val dbgArgs  = Vec(Reg(Bits(8 bits)) init 0, 8)
    val dbgNeed  = Reg(UInt(4 bits)) init 0
    val dbgIdx   = Reg(UInt(3 bits)) init 0   // indexes dbgArgs, 8 entries, so exactly 3 bits
    // 14 bits, not 12: a full trace dump is 2 + 1024*8 = 8194 bytes, and 8194 does not fit in
    // 12 bits. It wrapped to 2, so the dump sent its two header bytes and stopped -- a silent
    // truncation rather than an error, which is the kind that wastes an afternoon.
    val dbgSend  = Reg(UInt(14 bits)) init 0   // bytes still to send
    val dbgSent  = Reg(UInt(14 bits)) init 0   // index of the next byte
    // A REGISTERED pulse, not a combinational one, and the distinction is the whole command
    // parser working or not. `dbgCmd` is a register: assigning it and testing it in the same
    // cycle reads the PREVIOUS command, because registers do not update until the cycle ends.
    // Delaying execution by one cycle means dbgCmd -- and, for a command with arguments,
    // dbgArgs -- have settled by the time the switch below looks at them.
    val dbgExec  = Reg(Bool()) init False
    val dbgExit  = Reg(Bool()) init False   // leave debug mode once the ack has drained
    dbgExec := False

    val argCount = UInt(4 bits)
    argCount := 0
    when(dbgRxByte === B(CMD_STEPN, 8 bits)) { argCount := 2 }
    when(dbgRxByte === B(CMD_WATCH, 8 bits)) { argCount := 8 }
    when(dbgRxByte === B(CMD_CSTEP, 8 bits)) { argCount := 2 }
    when(dbgRxByte === B(CMD_CHKSET, 8 bits)) { argCount := 1 }
    when(dbgRxByte === B(CMD_ANSET, 8 bits)) { argCount := 1 }

    when(dbgRxValid) {
      when(dbgNeed =/= 0) {
        dbgArgs(dbgIdx) := dbgRxByte
        dbgIdx  := dbgIdx + 1
        dbgNeed := dbgNeed - 1
        when(dbgNeed === 1) { dbgExec := True }
      } otherwise {
        dbgCmd := dbgRxByte
        dbgIdx := 0
        dbgNeed := argCount
        when(argCount === 0) { dbgExec := True }
      }
    }

    // Executing a command: its side effect, and how many bytes it answers with.
    when(dbgExec) {
      dbgSent := 0
      dbgSend := 1                                   // the default answer is a one-byte ack
      switch(dbgCmd) {
        is(B(CMD_IDENT, 8 bits)) { dbgSend := 8 }
        is(B(CMD_HALT,  8 bits)) { freeze := True;  stepLeft := 0 }
        is(B(CMD_RUN,   8 bits)) { freeze := False; stepLeft := 0
                                   clkStop := False; clkSteps := 0 }
        is(B(CMD_CSTOP, 8 bits)) { clkStop := True;  clkSteps := 0 }
        is(B(CMD_CHKGET, 8 bits)) { dbgSend := 18 }
        is(B(CMD_ANGET,  8 bits)) { dbgSend := 18 }
        is(B(CMD_ANSET,  8 bits)) {
          wrSafe   := dbgArgs(0)(0)
          anFreeze := dbgArgs(0)(1)
          ceEndRaw := dbgArgs(0)(3)
          ceLate   := dbgArgs(0)(4)
          laneStag := dbgArgs(0)(5)
          when(dbgArgs(0)(2)) { anRdLate := 0; anRw := 0; anAddr := 0; anFlags := 0 }
        }
        is(B(CMD_CHKSET, 8 bits)) {
          chkEn     := dbgArgs(0)(0)
          chkFreeze := dbgArgs(0)(1)
          when(dbgArgs(0)(2)) { chkReads := 0; chkBadN := 0; chkFlags := 0 }
        }
        is(B(CMD_CSTEP, 8 bits)) { clkStop := True
                                   clkSteps := (dbgArgs(0) ## dbgArgs(1)).asUInt }
        is(B(CMD_STEP,  8 bits)) { freeze := True;  stepLeft := 1 }
        is(B(CMD_STEPN, 8 bits)) { freeze := True
                                   stepLeft := (dbgArgs(0) ## dbgArgs(1)).asUInt }
        is(B(CMD_STATE, 8 bits)) { dbgSend := 10 }
        is(B(CMD_WATCH, 8 bits)) {
          wpAddr  := (dbgArgs(0) ## dbgArgs(1) ## dbgArgs(2)).asUInt
          wpMask  := (dbgArgs(3) ## dbgArgs(4) ## dbgArgs(5)).asUInt
          wpWrite  := dbgArgs(6)(0)
          wpRead   := dbgArgs(6)(1)
          wpOn     := dbgArgs(6)(7)
          wpFc     := dbgArgs(7)(2 downto 0)
          wpFcMask := dbgArgs(7)(6 downto 4)
        }
        is(B(CMD_TRACE, 8 bits)) { dbgSend := 2 + trDepth * 8 }
        // Not `dbgMode := False` here: that would stop the response being sent, because the
        // push below is gated on dbgMode, and the host would see the detach fail. The exit is
        // deferred until the ack has actually gone out.
        is(B(CMD_EXIT,  8 bits)) { dbgExit := True; freeze := False; stepLeft := 0 }
      }
    }

    // Response bytes. One mux over the send index, the same shape the bus spy uses -- the
    // alternative is a FIFO and a DMA engine for something that is never more than 2KB.
    val ident = Seq(0x36, 0x38, 0x4B, 0x44, 0x42, 0x47, 0x31, 0x00) // "68KDBG1\0"
    val trOff = dbgSent - 2
    // readSync, not readAsync, and for the reason this project learned the hard way: measured on
    // this device a registered read infers M9K while an asynchronous one becomes LUTs, and 256
    // records of 64 bits as LUTs is 16,384 registers -- which Quartus rejects outright with
    // "cannot convert all sets of registers into RAM megafunctions".
    //
    // The one-cycle latency costs nothing here. `dbgSent` only advances when a byte is actually
    // handed to the transmitter, which at 115200 is once every 87us -- more than 4000 clk50
    // ticks -- so the registered read has long since settled by the time the byte is needed.
    //
    // Reading from trWr forwards delivers the ring oldest-first, which is the order the host
    // wants: the last record before the freeze is then the final one in the dump.
    val trRead = trMem.readSync((trWr + (trOff >> 3).resized).resized)
    val trSel  = trOff(2 downto 0)

    val dbgByte = Bits(8 bits)
    dbgByte := B(0x2B, 8 bits)   // '+', the ack
    switch(dbgCmd) {
      is(B(CMD_IDENT, 8 bits)) {
        for ((c, i) <- ident.zipWithIndex)
          when(dbgSent === i) { dbgByte := B(c, 8 bits) }
      }
      is(B(CMD_STATE, 8 bits)) {
        when(dbgSent === 0) { dbgByte := B(0, 3 bits) ## dbgStall ## rwN ## udsN ## ldsN ## cycleActive }
        when(dbgSent === 1) { dbgByte := B(0, 5 bits) ## io.cpuFc }
        when(dbgSent === 2) { dbgByte := io.cpuA(23 downto 16).asBits }
        when(dbgSent === 3) { dbgByte := io.cpuA(15 downto 8).asBits }
        when(dbgSent === 4) { dbgByte := io.cpuA(7 downto 0).asBits }
        when(dbgSent === 5) { dbgByte := io.cpuD(15 downto 8) }
        when(dbgSent === 6) { dbgByte := io.cpuD(7 downto 0) }
        when(dbgSent === 7) { dbgByte := B(0, 3 bits) ## clkStop ## cpuClkReg ## waitCount.asBits }
        when(dbgSent === 8) { dbgByte := trCount(15 downto 8).asBits }
        when(dbgSent === 9) { dbgByte := trCount(7 downto 0).asBits }
      }
      is(B(CMD_ANGET, 8 bits)) {
        // 4+4+4 counters, last cycle's address (3), the address seen (3) -- 18 bytes. The two
        // switches and the event flags ride in the top bits of the address bytes.
        val r = anRdLate.asBits ## anRw.asBits ## anAddr.asBits ##
                (anFlags ## wrSafe ## anFreeze ## B(0, 1 bits) ## anLastA.asBits) ##
                (B(0, 3 bits) ## laneStag ## ceLate ## ceEndRaw ## anSeenA.asBits)
        for (i <- 0 until 18)
          when(dbgSent === i) { dbgByte := r(143 - 8 * i downto 136 - 8 * i) }
      }
      is(B(CMD_CHKGET, 8 bits)) {
        val r = chkBadN.asBits ## chkReads.asBits ## chkAddr.asBits ## chkWant ## chkGotA ##
                chkGotB ## B(0, 2 bits) ## chkFreeze ## chkEn ## chkFlags
        for (i <- 0 until 18)
          when(dbgSent === i) { dbgByte := r(143 - 8 * i downto 136 - 8 * i) }
      }
      is(B(CMD_TRACE, 8 bits)) {
        when(dbgSent === 0) { dbgByte := trCount(15 downto 8).asBits }
        when(dbgSent === 1) { dbgByte := trCount(7 downto 0).asBits }
        when(dbgSent >= 2) {
          switch(trSel) {
            is(0) { dbgByte := trRead(63 downto 56) }
            is(1) { dbgByte := trRead(55 downto 48) }
            is(2) { dbgByte := trRead(47 downto 40) }
            is(3) { dbgByte := trRead(39 downto 32) }
            is(4) { dbgByte := trRead(31 downto 24) }
            is(5) { dbgByte := trRead(23 downto 16) }
            is(6) { dbgByte := trRead(15 downto 8) }
            is(7) { dbgByte := trRead(7 downto 0) }
          }
        }
      }
    }

    // Watchdog: leave debug mode if the host stops talking.
    //
    // This exists because the plain break trigger turned out to be too easy to hit by accident.
    // Opening or closing a serial port can hold the line low for longer than the 120us the break
    // detector needs, so ordinary port churn -- a tool starting up, a script exiting -- could put
    // the FPGA in debug mode with nobody driving it. From then on the FPGA ate every byte meant
    // for the CPU and the board looked dead. That cost two experiments before it was understood,
    // and it is the kind of fault that silently invalidates results rather than announcing
    // itself, so the fix belongs in the hardware rather than in a habit of always detaching.
    //
    // A real host sends '?' immediately and keeps issuing commands, so any genuine session
    // refreshes this long before it expires. 2^24 clk50 ticks is about 335ms.
    //
    // It clears dbgMode ONLY. freeze, clkStop and the watchpoint deliberately survive, because
    // `catch` arms a watchpoint and then detaches on purpose, and halt/step are driven by
    // separate invocations of the host tool: releasing the CPU here would break both. A frozen
    // CPU with the UART handed back cannot talk, but it is genuinely halted, and attaching again
    // and running recovers it.
    val dbgIdle = Reg(UInt(24 bits)) init 0
    when(!dbgMode || dbgRxValid || dbgSend =/= 0 || txBusy) {
      dbgIdle := 0
    } otherwise {
      when(dbgIdle =/= U(dbgIdle.maxValue)) { dbgIdle := dbgIdle + 1 }
    }
    when(dbgMode && dbgIdle === U(dbgIdle.maxValue)) { dbgMode := False }

    // Push the response out. Last assignment wins over the CPU's own write to the data register
    // above, which is what gives the debugger the transmitter -- and the CPU is frozen while
    // this is happening anyway.
    when(dbgMode && dbgSend =/= 0 && !txBusy) {
      txData  := dbgByte
      txBusy  := True
      dbgSent := dbgSent + 1
      dbgSend := dbgSend - 1
    }

    // The deferred half of 'x': hand the UART back only once the last byte has been handed to
    // the transmitter and shifted out, so the host sees its acknowledgement.
    when(dbgExit && dbgSend === 0 && !txBusy) {
      dbgMode := False
      dbgExit := False
    }

    // ---- bus spy (diagnostic builds only) ----
    if (spy) {
      val entries = 32

      // Everything is recorded at ONE point in the cycle -- waitCount 6, i.e. 120ns in -- rather
      // than at the leading edge. That matters for two reasons. The 68000 asserts /UDS and /LDS a
      // clock AFTER /AS on a write, so a leading-edge capture reports both deasserted and cannot
      // tell a byte write from a word one. And the data bus is only meaningful once the responder
      // (or the CPU) is driving it. 120ns is still deep inside a 640ns cycle.
      val capture = cycleActive && waitCount === 6 && porDone
      val capMem  = Mem(Bits(48 bits), entries)
      val capIdx  = Reg(UInt(log2Up(entries + 1) bits)) init 0
      val asCount = Reg(UInt(16 bits)) init 0
      val flags   = B(0, 5 bits) ## rwN ## udsN ## ldsN

      when(capture) {
        // Saturate rather than wrap: "lots" and "exactly 65536" should not look the same.
        when(asCount =/= U(asCount.maxValue)) { asCount := asCount + 1 }
        when(capIdx < entries) {
          capMem.write(capIdx.resized, flags ## io.cpuA.asBits ## io.cpuD)
          capIdx := capIdx + 1
        }
      }

      // Dump once, 0.67s after reset release. Capture is gated on porDone so the garbage cycle
      // the floating bus produces while the CPU is still held in reset is not recorded.
      val dumpWait  = Reg(UInt(25 bits)) init 0
      val dumpArmed = dumpWait.msb
      when(porDone && !dumpArmed) { dumpWait := dumpWait + 1 }

      val perEntry = 6
      val total    = 6 + entries * perEntry
      val dumpIdx  = Reg(UInt(log2Up(total + 1) bits)) init 0
      val dumping  = dumpArmed && dumpIdx < total

      val off = dumpIdx - 6
      val rec = capMem.readAsync((off / perEntry).resized)
      val sel = off % perEntry

      val recByte = Bits(8 bits)
      recByte := rec(7 downto 0)
      switch(sel) {
        is(0) { recByte := rec(47 downto 40) } // flags
        is(1) { recByte := rec(39 downto 32) } // A23-A16
        is(2) { recByte := rec(31 downto 24) } // A15-A8
        is(3) { recByte := rec(23 downto 16) } // A7-A0
        is(4) { recByte := rec(15 downto 8) }  // D15-D8
        is(5) { recByte := rec(7 downto 0) }   // D7-D0
      }

      val byteOut = Bits(8 bits)
      byteOut := recByte
      for ((c, i) <- "SPY2".zipWithIndex) when(dumpIdx === i) { byteOut := B(c.toInt, 8 bits) }
      when(dumpIdx === 4) { byteOut := asCount(15 downto 8).asBits }
      when(dumpIdx === 5) { byteOut := asCount(7 downto 0).asBits }

      when(dumping && !txBusy) {
        txData  := byteOut
        txBusy  := True
        dumpIdx := dumpIdx + 1
      }
    }

    // ---- driving the shared data bus ----
    val readByte = Bits(8 bits)
    readByte := B(0, 8 bits)
    switch(ioReg) {
      is(0) { readByte := rxData }
      is(1) { readByte := uartStatus }
      is(2) { readByte := spiRx }
      is(3) { readByte := spiStatus }
      is(5) { readByte := B(0, 6 bits) ## vecOpen ## ramAtZero }
    }

    val readData = Bits(16 bits)
    readData := romData
    when(isIo) { readData := readByte ## readByte } // both lanes, so byte or word reads both work

    // Named and simPublic for the same reason the w65c02 glue names its equivalent: SpinalHDL's
    // Analog simulation does not model multi-driver contention, so a test bench cannot catch a
    // wrongly asserted drive by looking at the bus value -- it has to watch this condition.
    val fpgaDrivesD = (cycleActive && rwN && (isRom || isIo)).addTag(spinal.core.sim.SimPublic)
    when(fpgaDrivesD) {
      io.cpuD := readData
    }
    // Otherwise left unassigned (high-Z): the SRAM drives its own reads via OE#, and the CPU
    // drives writes. The FPGA never contends with either.
  }
}

// Shared by both generators below so the spy is built from byte-identical firmware.
object M68kRomImage {
  import java.io.File
  import java.nio.file.Files

  private val bin: File = {
    val candidates = Seq(new File("firmware/m68k/boot.bin"), new File("../firmware/m68k/boot.bin"))
    candidates.map(_.getCanonicalFile).find(_.isFile).getOrElse(
      throw new RuntimeException(
        "firmware/m68k/boot.bin not found -- run `sbt bootRom` (cwd=" +
          new File(".").getCanonicalPath + ")"))
  }

  val bytes = Files.readAllBytes(bin.toPath).map(_ & 0xFF)
  val words = 4096
  val name  = bin.getName
  require(bytes.length <= words * 2,
    s"${bin.getName} is ${bytes.length} bytes, which does not fit an ${words * 2}-byte ROM")

  // The 68000 is big-endian: the byte at an even address is the high half of the word. Padding
  // is $FF so that an accidental fetch past the image lands on an illegal instruction rather
  // than on $0000, which decodes as a legal (and silent) `ori.b #0,%d0`.
  private val padded = bytes ++ Array.fill(words * 2 - bytes.length)(0xFF)
  val image = Array.tabulate(words)(i => (padded(2 * i) << 8) | padded(2 * i + 1))
}

object M68kGlueTopVerilog extends App {
  println(s"Baking ${M68kRomImage.bytes.length} bytes of ${M68kRomImage.name} " +
          s"into a ${M68kRomImage.words}-word boot ROM")
  SpinalConfig(mode = Verilog, targetDirectory = "boards/coreep4ce6-m68k/generated")
    .generate(new M68kGlueTop(M68kRomImage.image.toSeq))
}

// Same RTL, same boot ROM, same pins -- only `spy` differs, so what it reports is what the
// production bitstream does on the bus, not a reimplementation of it.
object M68kGlueSpyVerilog extends App {
  println(s"Generating the bus-spy variant from ${M68kRomImage.name}")
  SpinalConfig(mode = Verilog, targetDirectory = "boards/coreep4ce6-m68k-spy/generated")
    .generate(new M68kGlueTop(M68kRomImage.image.toSeq, spy = true))
}
