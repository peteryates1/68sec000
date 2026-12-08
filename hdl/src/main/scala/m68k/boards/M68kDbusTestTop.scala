package m68k.boards

import spinal.core._
import spinal.lib.com.uart._

// Data-bus integrity tester: localises the stuck D7 found by the bus spy (see
// docs/board-notes.md) by taking the CPU out of the picture entirely.
//
// The method. With /RESET and /HALT both asserted the 68SEC000 tri-states its address bus, data
// bus, /AS, /UDS, /LDS, R/W and FC, so the FPGA can safely become the bus master -- the same
// trick the w65c02 project's BootstrapTop uses via CPU_BE. This component then writes a pattern
// into the SRAM and reads it straight back, over a path that never touches the CPU's pins.
//
// What the answer means:
//   every bit good  -> FPGA <-> SRAM is intact, so the break is on the CPU's side of the net:
//                      U1.53 (QFP-64, 0.8mm) is the suspect.
//   D7 fails here   -> the break is between the FPGA/module and BOTH other devices, so it is on
//                      the module-header side rather than at the CPU.
//
// Why the address bus is DRIVEN rather than left to weak pull-ups. Each address line carries a
// 680R-plus-LED load to ground (see docs/board-notes.md), and a ~25k internal pull-up against
// that divider settles around the LED's forward voltage -- an indeterminate level, which would
// make the SRAM address unstable and the result meaningless. Driving it gives clean levels, and
// is safe precisely because the CPU is tri-stated.
//
// Note the SRAM's chip select comes straight from this component, not from any address decode, so
// the address only chooses which word is used. cpuA(18 downto 1) reaches the IS61WV25616's
// A0-A17 on the PCB, so $100000 is word 0.
class M68kDbusTestTop extends Component {
  // Four fixed patterns then a walking one. The walking one is what localises a single stuck
  // line: a bit that is open reads back 0 in its own pattern and 0 in every other, so the
  // failing column is unambiguous rather than inferred.
  val patterns: Seq[Int] = Seq(0x0000, 0xFFFF, 0xAAAA, 0x5555) ++ (0 until 16).map(1 << _)
  val nPat = patterns.length

  val io = new Bundle {
    val clk50 = in Bool()

    // The FPGA is the bus master here, so the address bus is an OUTPUT -- unlike M68kGlueTop.
    val cpuA = out UInt (24 bits)
    val cpuD = inout(Analog(Bits(16 bits)))

    // Held asserted for this component's entire life, which is what makes the above safe.
    val cpuResetN = out Bool()
    val cpuHaltN  = out Bool()
    val cpuMode   = out Bool()
    val cpuClk    = out Bool()
    val cpuDtackN = out Bool()
    val cpuBerrN  = out Bool()
    val cpuAvecN  = out Bool()
    val cpuIplN   = out Bits (3 bits)
    val cpuBrN    = out Bool()

    val sramCeN = out Bool()
    val sramOeN = out Bool()
    val sramWeN = out Bool()
    val sramUbN = out Bool()
    val sramLbN = out Bool()

    val rxd  = in Bool()
    val txd  = out Bool()
    val ctsN = out Bool()
    val led  = out Bool()
  }
  noIoPrefix()

  val coreClock = ClockDomain(
    clock     = io.clk50,
    config    = ClockDomainConfig(clockEdge = RISING, resetKind = BOOT),
    frequency = ClockDomain.FixedFrequency(50 MHz)
  )

  val core = new ClockingArea(coreClock) {
    io.cpuResetN := False
    io.cpuHaltN  := False
    io.cpuMode   := True
    io.cpuDtackN := True
    io.cpuBerrN  := True
    io.cpuAvecN  := True
    io.cpuIplN   := B"111"
    io.cpuBrN    := True
    io.ctsN      := False
    io.cpuA      := U(0x100000, 24 bits) // SRAM word 0

    val clkDiv    = Reg(UInt(2 bits)) init 0
    val cpuClkReg = Reg(Bool()) init False
    clkDiv := clkDiv + 1
    when(clkDiv === 3) { cpuClkReg := !cpuClkReg }
    io.cpuClk := cpuClkReg

    val hb = Reg(UInt(25 bits)) init 0
    hb := hb + 1
    io.led := hb.msb

    // ---- the test sequence ----
    // Six phases of four ticks (80ns) each. Uniform rather than minimal: the SRAM is an 8ns
    // part, so there is no reason to be clever, and equal phases make the waveform trivial to
    // reason about. Phase 1 is where WE# rises with data still driven -- that is the latch.
    val patRom = Vec(patterns.map(p => B(p, 16 bits)))
    val patIdx = Reg(UInt(log2Up(nPat + 1) bits)) init 0
    val phase  = Reg(UInt(3 bits)) init 0
    val tick   = Reg(UInt(2 bits)) init 0
    val running = patIdx < nPat

    when(running) {
      tick := tick + 1
      when(tick === 3) {
        when(phase === 5) { phase := 0; patIdx := patIdx + 1 }
          .otherwise { phase := phase + 1 }
      }
    }

    val isWrite = running && (phase === 0 || phase === 1)
    val isRead  = running && (phase === 3 || phase === 4)
    val selected = isWrite || isRead

    io.sramCeN := !selected
    io.sramUbN := !selected
    io.sramLbN := !selected
    io.sramWeN := !(running && phase === 0)
    io.sramOeN := !isRead

    val results = Mem(Bits(32 bits), nPat)
    val badBits = Reg(Bits(16 bits)) init 0
    // Sampled at the end of phase 4, so the SRAM has had a full 160ns of OE# before it is read.
    when(running && phase === 4 && tick === 3) {
      results.write(patIdx.resized, patRom(patIdx.resized) ## io.cpuD)
      badBits := badBits | (patRom(patIdx.resized) ^ io.cpuD)
    }

    // ---- UART1 report ----
    val uartCtrl = new UartCtrl(UartCtrlGenerics(clockDividerWidth = 8))
    uartCtrl.io.config.setClockDivider(115200 Hz)
    uartCtrl.io.config.frame.dataLength := 7
    uartCtrl.io.config.frame.parity     := UartParityType.NONE
    uartCtrl.io.config.frame.stop       := UartStopType.ONE
    uartCtrl.io.writeBreak := False
    uartCtrl.io.uart.rxd := io.rxd
    io.txd := uartCtrl.io.uart.txd
    uartCtrl.io.read.ready := True // nothing is expected from the host

    val txData = Reg(Bits(8 bits)) init 0
    val txBusy = Reg(Bool()) init False
    uartCtrl.io.write.valid   := txBusy
    uartCtrl.io.write.payload := txData
    when(uartCtrl.io.write.fire) { txBusy := False }

    // Plain ASCII, and repeated forever with a pause between passes, rather than one binary
    // record. Two reasons, both learned the hard way: the serial bridge reaches this machine by
    // per-device USB passthrough and is not always attached, so a one-shot report streamed
    // microseconds after configuration is simply lost; and a human-readable result can be read
    // with picocom alone, needing neither the passthrough nor tools/dbustest.py.
    def hexOf(v: Bits): Bits = {
      val n = v.asUInt
      val r = Bits(8 bits)
      when(n < 10) { r := (U(0x30, 8 bits) + n.resize(8)).asBits }   // '0'
        .otherwise { r := (U(0x37, 8 bits) + n.resize(8)).asBits }   // 'A' - 10
      r
    }

    val header   = "\r\nDBUS TEST  wrote/read\r\n".map(_.toInt)
    val tailPre  = "BADBITS ".map(_.toInt)
    val entryLen = 11 // "WWWW RRRR\r\n"
    val tailLen  = tailPre.length + 4 + 2

    // Separate counters per region rather than one index with divide-and-modulo: 11 is not a
    // power of two, and a real divider for a formatting detail would be absurd.
    val stage  = Reg(UInt(2 bits)) init 0 // 0 header, 1 body, 2 tail, 3 pause
    val hIdx   = Reg(UInt(log2Up(header.length + 1) bits)) init 0
    val dEntry = Reg(UInt(log2Up(nPat + 1) bits)) init 0
    val dField = Reg(UInt(log2Up(entryLen + 1) bits)) init 0
    val tIdx   = Reg(UInt(log2Up(tailLen + 1) bits)) init 0
    val gap    = Reg(UInt(26 bits)) init 0 // ~0.67s between passes

    val rec = results.readAsync(dEntry.resized)
    val pat = rec(31 downto 16)
    val rdb = rec(15 downto 0)

    // Field layout within an entry: 0-3 pattern nibbles, 4 space, 5-8 readback nibbles, 9 CR,
    // 10 LF -- most significant nibble first, so it reads as ordinary hex.
    val nibSrc = Bits(16 bits)
    nibSrc := pat
    when(dField >= 5) { nibSrc := rdb }
    val nib = Bits(4 bits)
    nib := nibSrc(3 downto 0)
    switch(dField) {
      is(0, 5) { nib := nibSrc(15 downto 12) }
      is(1, 6) { nib := nibSrc(11 downto 8) }
      is(2, 7) { nib := nibSrc(7 downto 4) }
      is(3, 8) { nib := nibSrc(3 downto 0) }
    }
    val bodyByte = Bits(8 bits)
    bodyByte := hexOf(nib)
    when(dField === 4)  { bodyByte := B(0x20, 8 bits) }
    when(dField === 9)  { bodyByte := B(0x0D, 8 bits) }
    when(dField === 10) { bodyByte := B(0x0A, 8 bits) }

    val tailNib = Bits(4 bits)
    tailNib := badBits(3 downto 0)
    switch(tIdx) {
      is(8)  { tailNib := badBits(15 downto 12) }
      is(9)  { tailNib := badBits(11 downto 8) }
      is(10) { tailNib := badBits(7 downto 4) }
      is(11) { tailNib := badBits(3 downto 0) }
    }
    val tailByte = Bits(8 bits)
    tailByte := hexOf(tailNib)
    for ((c, i) <- tailPre.zipWithIndex) when(tIdx === i) { tailByte := B(c, 8 bits) }
    when(tIdx === tailPre.length + 4)     { tailByte := B(0x0D, 8 bits) }
    when(tIdx === tailPre.length + 5)     { tailByte := B(0x0A, 8 bits) }

    val headerByte = Bits(8 bits)
    headerByte := B(0x20, 8 bits)
    for ((c, i) <- header.zipWithIndex) when(hIdx === i) { headerByte := B(c, 8 bits) }

    val byteOut = Bits(8 bits)
    byteOut := headerByte
    when(stage === 1) { byteOut := bodyByte }
    when(stage === 2) { byteOut := tailByte }

    val canSend = !running && stage =/= 3 && !txBusy
    when(canSend) {
      txData := byteOut
      txBusy := True
      switch(stage) {
        is(0) {
          hIdx := hIdx + 1
          when(hIdx === header.length - 1) { stage := 1; dEntry := 0; dField := 0 }
        }
        is(1) {
          dField := dField + 1
          when(dField === entryLen - 1) {
            dField := 0
            dEntry := dEntry + 1
            when(dEntry === nPat - 1) { stage := 2; tIdx := 0 }
          }
        }
        is(2) {
          tIdx := tIdx + 1
          when(tIdx === tailLen - 1) { stage := 3; gap := 0 }
        }
      }
    }
    when(stage === 3) {
      gap := gap + 1
      when(gap.msb) { stage := 0; hIdx := 0 }
    }

    // Drive the bus only while writing. Released before OE# is ever asserted, so the FPGA and
    // the SRAM never drive together.
    val driveD = isWrite.addTag(spinal.core.sim.SimPublic)
    when(driveD) {
      io.cpuD := patRom(patIdx.resized)
    }
  }
}

object M68kDbusTestTopVerilog extends App {
  SpinalConfig(mode = Verilog, targetDirectory = "boards/coreep4ce6-m68k-dbus/generated")
    .generate(new M68kDbusTestTop)
}
