// 68sec000: an MC68SEC000 single-board computer whose glue logic, memory controller and boot ROM
// live in a Waveshare CoreEP4CE6 (Cyclone IV E EP4CE6E22C8) carried on a custom carrier board --
// schematic SCH_MC68SEC000-CoreEP4CE6. Sibling project to w65c02-10m02sce144, same method, same
// SpinalHDL -> Verilog -> Quartus -> board workflow, different CPU.
//
// The board: an MC68SEC000FU20 (QFP-64, 20MHz grade) on a 16-bit bus shared directly with an
// IS61WV25616EDBLL-10TLI (256K x 16 SRAM, 10ns), two CH340E USB-UART bridges, and a microSD socket. The FPGA observes the CPU's address
// bus and drives only the strobes, /DTACK and -- for boot ROM and UART reads -- the data bus.
//
// Usage:
//   sbt bootRom                   assemble firmware/m68k/boot.S -> boot.bin
//   sbt fitM68kGlue               compile the glue (assembles the boot ROM first)
//   sbt programM68kGlue           load it over JTAG (volatile SRAM configuration)
//   sbt fitM68kDbus               compile the data-bus integrity tester
//   sbt dbusTest                  load it and decode what it reports
//   sbt fitM68kSpy                compile the diagnostic twin of the glue
//   sbt busSpy                    load it and decode the bus trace it reports
//   sbt fitM68kProbe              compile the bring-up bitstream
//   sbt programM68kProbe          load it over JTAG
//   sbt demoImage                 assemble firmware/m68k/hello.S -> hello.bin
//   sbt loadDemo                  push hello.bin into SRAM over UART1 and run it
//   sbt "loadImage <file> [addr]" push any raw binary into SRAM and run it
//   sbt installDemo               push hello.bin in and write it to the SD card as the boot image
//   sbt configFlashM68kGlue       write the module's EPCS so the FPGA configures itself at power-on
//   sbt reloadFromFlash          make the FPGA reconfigure from the EPCS, no power cycle needed
//   sbt cDemo                     build firmware/m68k/chello.c with gcc -m68000, load it and run it
//   sbt fatTest                   build the FatFs test with gcc, load it and run it
//   sbt dosImage                  build the DOS
//   sbt runDos                    build the DOS, load it at $101000 and start it
//   sbt installDos                build it and write it to the card as the boot image
//   sbt dosApp                    build firmware/dosapps/cat.c, a program for the DOS
//   sbt portedApps                build the relocatable programs: libctest, fptest, cmp, and
//                                 Sozobon's hcc, top, jas, ld and ar
//   sbt installApps               put the DOS programs on the card in /bin
//   sbt installHcclib             build the C library for hcc's programs on the board, with the
//                                 board's own tools, into /usr/lib; the headers to /usr/include
//   sbt sozobonRef                build Sozobon's tools for the host, 32-bit, and check what they
//                                 make against firmware/sozobon/tests/expected; no board needed
//   sbt updateSozobonRef          rewrite tests/expected from those builds, after a deliberate change
//
// Tool locations are settings rather than hardcoded:
//   sbt -DquartusBin=/opt/altera/25.1/quartus/bin fitM68kProbe
//   sbt -DserialPort=/dev/ttyUSB1 programM68kProbe

import scala.sys.process._

lazy val hdl = (project in file("hdl"))
  .settings(
    name := "hdl",
    scalaVersion := "2.13.18",
    libraryDependencies ++= Seq(
      "com.github.spinalhdl" %% "spinalhdl-core" % "1.12.2",
      "com.github.spinalhdl" %% "spinalhdl-lib"  % "1.12.2",
      compilerPlugin("com.github.spinalhdl" %% "spinalhdl-idsl-plugin" % "1.12.2")
    ),
    libraryDependencies += "org.scalatest" %% "scalatest" % "3.2.19" % Test,
    fork := true,
    Test / fork := true,
    Test / parallelExecution := false,
    Compile / run / baseDirectory := (ThisBuild / baseDirectory).value
  )

lazy val quartusBin = settingKey[File]("Quartus bin/ directory")
lazy val jtagCable  = settingKey[String]("cable name for quartus_pgm")
lazy val serialPort = settingKey[String]("host tty UART1 appears on")
lazy val epcsDevice = settingKey[String]("CoreEP4CE6 serial configuration device")

ThisBuild / quartusBin := file(sys.props.getOrElse("quartusBin",
  sys.env.getOrElse("QUARTUS_BIN", "/opt/altera/18.1/quartus/bin")))
ThisBuild / jtagCable  := sys.props.getOrElse("jtagCable", "USB-Blaster")
// UART1 is a CH340E, which the ch341 driver exposes as ttyUSB -- not the ttyACM an MCP2221A
// would give. UART0 is wired identically but does not enumerate (see docs/board-notes.md).
ThisBuild / serialPort := sys.props.getOrElse("serialPort", "/dev/ttyUSB0")
// The sibling project's CoreEP4CE6 read back silicon ID 0x14, which is EPCS16 (EPCS4 is 0x12,
// EPCS64 0x16). Same Waveshare module, so that is the default -- but it is a setting rather than
// a hardcode because the ID is a property of the board in front of you, not of the design.
// configFlashM68kGlue logs whatever the programmer reports; override with -DepcsDevice=... if it
// disagrees.
ThisBuild / epcsDevice := sys.props.getOrElse("epcsDevice", "EPCS16")

lazy val m68kPrefix = settingKey[String]("GNU binutils program prefix for m68k")

// Debian's binutils-m68k-linux-gnu. The "linux-gnu" in the name is cosmetic here: only as, ld
// and objcopy are used, with an explicit linker script and a flat binary out, so nothing
// Linux-specific is involved.
ThisBuild / m68kPrefix := sys.props.getOrElse("m68kPrefix", "m68k-linux-gnu-")

lazy val bootRom = taskKey[File]("assemble firmware/m68k/boot.S into boot.bin")
reloadFromFlash := {
  val log = streams.value.log
  val bin = quartusBin.value
  val tcl = (ThisBuild / baseDirectory).value / "tools" / "jtag-reload.tcl"
  if (!tcl.exists()) sys.error(s"$tcl does not exist")

  // Issuing PULSE_NCONFIG rather than downloading the .sof is the whole point: a download would
  // prove nothing about what is in flash, whereas reconfiguring from flash proves exactly that.
  log.info("issuing PULSE_NCONFIG -- the FPGA reconfigures from the EPCS")
  val rc = Process(Seq(quartusTool(bin, "quartus_stp"), "-t", tcl.getAbsolutePath)) !
    ProcessLogger(l => if (l.startsWith("hardware:") || l.startsWith("device:") ||
                           l.contains("PULSE_NCONFIG") || l.contains("Error") ||
                           l.contains("error")) log.info(l.trim),
                  l => log.error(l))
  if (rc != 0) sys.error(s"quartus_stp failed (exit $rc)")
  log.info("reconfigured from flash -- give the CPU a moment to reach the monitor prompt")
}

lazy val demoImage = taskKey[File]("assemble firmware/m68k/hello.S into hello.bin")
lazy val loadDemo = taskKey[Unit]("load hello.bin into SRAM over UART1 and run it")
lazy val loadImage = inputKey[Unit]("load a raw binary into SRAM over UART1 and run it")
lazy val installDemo = taskKey[Unit]("load hello.bin and install it on the SD card as the boot image")
lazy val cDemo = taskKey[Unit]("build the C demo with gcc -m68000, load it and run it")
lazy val fatTest = taskKey[Unit]("build the FatFs test, load it into SRAM and run it")
lazy val dosImage = taskKey[File]("build the DOS")
lazy val runDos = taskKey[Unit]("build the DOS, load it at $101000 and start it")
lazy val installDos = taskKey[Unit]("build the DOS and install it on the card as the boot image")
lazy val installApps = taskKey[Unit]("put the DOS programs on the card, in /bin, through the DOS itself")
lazy val installHcclib = taskKey[Unit]("build firmware/hcclib on the board with its own tools, into /usr/lib")
lazy val sozobonRef = taskKey[Unit]("check firmware/sozobon/tests/expected against 32-bit host builds of the tools")
lazy val updateSozobonRef = taskKey[Unit]("rewrite firmware/sozobon/tests/expected from 32-bit host builds")
lazy val sdSweep   = taskKey[Unit]("build the SD transport sweep (firmware/sdsweep)")
lazy val sdSoak    = taskKey[Unit]("build the SD soak: many reads at the operating rate")
lazy val tests68k  = taskKey[Unit]("build the on-board test suites (firmware/tests)")
lazy val test68k   = taskKey[Unit]("build and run the on-board test suites on the board")
lazy val dosApp = taskKey[File]("build firmware/dosapps/cat.c into a DOS program")
lazy val libcRuntime = taskKey[Seq[File]]("build firmware/libc: startup, C library and soft float")
lazy val portedApps = taskKey[Seq[File]]("build the relocatable programs, into target/m68k/bin")
lazy val generateM68kGlue = taskKey[Unit]("generate Verilog for the glue (bakes in the boot ROM)")
lazy val fitM68kGlue = taskKey[Unit]("full Quartus compile of the glue")
lazy val programM68kGlue = taskKey[Unit]("configure the FPGA with the glue over JTAG")
lazy val generateM68kDbus = taskKey[Unit]("generate Verilog for the data-bus integrity tester")
lazy val fitM68kDbus = taskKey[Unit]("full Quartus compile of the data-bus integrity tester")
lazy val dbusTest = taskKey[Unit]("load the data-bus tester and decode what it reports")
lazy val generateM68kSpy = taskKey[Unit]("generate Verilog for the bus-spy variant of the glue")
lazy val fitM68kSpy = taskKey[Unit]("full Quartus compile of the bus-spy variant")
lazy val busSpy = taskKey[Unit]("load the spy bitstream and decode the bus trace it reports")
lazy val generateM68kProbe = taskKey[Unit]("generate Verilog for the bring-up bitstream")
lazy val fitM68kProbe      = taskKey[Unit]("full Quartus compile of the bring-up bitstream")
lazy val programM68kProbe  = taskKey[Unit]("configure the FPGA with the probe over JTAG")
lazy val configFlashM68kGlue = taskKey[Unit]("write the module's EPCS so the FPGA self-configures")
lazy val reloadFromFlash     = taskKey[Unit]("reconfigure the FPGA from the EPCS over JTAG")

def quartusTool(bin: File, tool: String): String = {
  val f = bin / tool
  if (!f.exists()) sys.error(s"$f not found -- pass -DquartusBin=<path to quartus/bin>")
  f.getAbsolutePath
}

// Quartus is extremely chatty, so only the lines that say whether it worked are forwarded; the
// fitter's resource counts come from the summary file afterwards.
def quartusCompile(bin: File, boardDir: File, project: String, log: Logger): Unit = {
  val interesting = Seq("Worst-case", "fully constrained", "Error", "Critical Warning")
  log.info(s"quartus_sh --flow compile $project   (in ${boardDir.getName})")
  val rc = Process(Seq(quartusTool(bin, "quartus_sh"), "--flow", "compile", project), boardDir) !
    ProcessLogger(l => if (interesting.exists(l.contains)) log.info(l.trim), l => log.error(l))
  if (rc != 0) sys.error(s"Quartus compile failed (exit $rc); see ${boardDir / "output_files"}")
  val summary = boardDir / "output_files" / s"$project.fit.summary"
  if (summary.exists())
    IO.readLines(summary)
      .filter(l => l.contains("Total logic elements") || l.contains("Total memory bits") ||
                   l.contains("Total pins") || l.contains("Family") || l.contains("Device"))
      .foreach(l => log.info(l.trim))
}

// Cyclone IV E takes a .sof into SRAM configuration: live immediately, gone at power-down. There
// is no non-volatile step in this project yet -- the module's EPCS is reachable the same way the
// w65c02 project reaches it, but nothing here is stable enough to want it persistent.
def programImage(bin: File, boardDir: File, image: String, cable: String, log: Logger): Unit = {
  val img = boardDir / "output_files" / image
  if (!img.exists()) sys.error(s"$img does not exist -- run this board's fit task first")
  log.info(s"quartus_pgm -c $cable -m JTAG -o p;${img.getName}")
  val rc = Process(Seq(quartusTool(bin, "quartus_pgm"), "-c", cable, "-m", "JTAG",
                       "-o", s"p;${img.getAbsolutePath}"), boardDir) !
    ProcessLogger(l => if (l.contains("successful") || l.contains("Error")) log.info(l.trim),
                  l => log.error(l))
  if (rc != 0) sys.error(s"quartus_pgm failed (exit $rc) -- is the USB-Blaster readable? " +
                         s"jtagconfig should list the device")
}

// as -> ld -> objcopy, staleness-checked. Shared by the boot ROM and by anything built to be
// pushed in over the serial loader, which differ only in their linker script: m68k.ld links at
// absolute zero for the FPGA's M9K, ram.ld at $100000 for the SRAM.
def assembleM68k(fw: File, pfx: String, stem: String, ldName: String, log: Logger): File = {
  val src = fw / s"$stem.S"
  val ld  = fw / ldName
  val obj = fw / s"$stem.o"
  val elf = fw / s"$stem.elf"
  val bin = fw / s"$stem.bin"
  // Every .S in the directory counts as a dependency, not just the named one: boot.S pulls in
  // sd.S with .include, and a staleness check that missed it would silently ship a stale ROM.
  val deps  = Option(fw.listFiles()).toSeq.flatten.filter(_.getName.endsWith(".S")) :+ ld
  val stale = !bin.exists() || deps.exists(_.lastModified() > bin.lastModified())
  if (!stale) { log.debug(s"$stem.bin up to date"); bin }
  else {
    def run(cmd: Seq[String]): Unit = {
      log.info(cmd.mkString(" "))
      val rc = Process(cmd, fw) ! ProcessLogger(l => log.info(l), l => log.error(l))
      if (rc != 0) sys.error(s"${cmd.head} failed (exit $rc) -- is binutils-m68k-linux-gnu " +
                             s"installed? Override with -Dm68kPrefix=<prefix>")
    }
    run(Seq(pfx + "as", "-m68000", "-o", obj.getAbsolutePath, src.getAbsolutePath))
    run(Seq(pfx + "ld", "-T", ld.getAbsolutePath, "-o", elf.getAbsolutePath, obj.getAbsolutePath))
    run(Seq(pfx + "objcopy", "-O", "binary", elf.getAbsolutePath, bin.getAbsolutePath))
    log.info(s"$stem.bin: ${bin.length()} bytes")
    bin
  }
}

// Quartus ships prebuilt Serial Flash Loader images keyed by JTAG IDCODE. The EP4CE6's is
// 020F10DD -- shared with the Cyclone 10 LP 10CL006, which is why jtagconfig names both.
def sflImage(bin: File, idcode: String): File =
  bin.getParentFile / "common" / "devinfo" / "programmer" / s"sfl_enhanced_01_$idcode.sof"

// Cyclone IV E is SRAM-configured: a .sof lasts until power-down, which is why every task above
// needs a USB-Blaster attached. To make the board come up on its own the bitstream has to go
// into the module's EPCS serial configuration flash, which the FPGA reads in Active Serial mode
// at power-on. No RTL or pin change is needed: the AS pins (ASDO/DATA1 6, nCSO 8, DCLK 12,
// DATA0 13) are all reserved and unused by this design, as the fitter's pin report confirms, and
// MSEL[2:0] (94/96/97) are strapped on the module.
//
// The two-step is the part worth recording, because the failure looks like a cable fault and is
// not one. Programming a .jic writes the flash *through* the FPGA, which must first be
// configured with a Serial Flash Loader. The Programmer GUI does that implicitly; the command
// line does not, so `quartus_pgm -o "p;x.jic"` on its own fails with "Flash Loader IP not loaded
// on device 1". So load Quartus's prebuilt SFL for this IDCODE first, then program the .jic.
//
// This leaves the FPGA holding the SFL rather than the glue, so a power cycle is required to run
// what was just written -- and on this board that means switching the CoreEP4CE6 off and on,
// because the module feeds the whole thing (see docs/board-notes.md). That is also what makes
// the result unambiguous: a power cycle clears SRAM configuration, so whatever runs afterwards
// came out of the EPCS.
//
// Power-on is safe here, which is not obvious and is worth knowing. During configuration every
// user I/O is tri-stated with a weak pull-up, so /RESET and /HALT float high and the 68SEC000 is
// NOT held in reset. It does not matter, because cpuClk is an FPGA output too and therefore
// static: a 68000 with no clock edges cannot execute anything, and /CE on the SRAM floats high
// so nothing is driving the bus either. The instant the FPGA takes over, its POR counter starts
// from zero and asserts /RESET and /HALT for 168ms.
configFlashM68kGlue := {
  val log      = streams.value.log
  val bin      = quartusBin.value
  val boardDir = (ThisBuild / baseDirectory).value / "boards" / "coreep4ce6-m68k"
  val sof      = boardDir / "output_files" / "m68k_glue.sof"
  if (!sof.exists()) sys.error(s"$sof does not exist -- run `sbt fitM68kGlue` first")
  val jic = boardDir / "output_files" / "m68k_glue.jic"

  val dev = epcsDevice.value
  log.info(s"quartus_cpf -c -d $dev -s EP4CE6E22C8 ${sof.getName} ${jic.getName}")
  val cpf = Process(Seq(quartusTool(bin, "quartus_cpf"), "-c", "-d", dev, "-s", "EP4CE6E22C8",
                        sof.getAbsolutePath, jic.getAbsolutePath), boardDir) !
    ProcessLogger(l => if (l.contains("Error")) log.error(l.trim), l => log.error(l))
  if (cpf != 0) sys.error(s"quartus_cpf failed (exit $cpf)")

  val sfl = sflImage(bin, "020f10dd")
  if (!sfl.exists()) sys.error(s"Serial Flash Loader image not found at $sfl")
  log.info(s"loading the Serial Flash Loader (${sfl.getName}) -- required before a .jic write")
  // Not programImage: that resolves names inside a board's output_files/, and this image lives
  // in the Quartus install tree.
  val sflRc = Process(Seq(quartusTool(bin, "quartus_pgm"), "-c", jtagCable.value, "-m", "JTAG",
                          "-o", s"p;${sfl.getAbsolutePath}"), boardDir) !
    ProcessLogger(l => if (l.contains("successful") || l.contains("Error")) log.info(l.trim),
                  l => log.error(l))
  if (sflRc != 0) sys.error(s"loading the Serial Flash Loader failed (exit $sflRc)")

  log.info("programming + verifying the EPCS")
  val rc = Process(Seq(quartusTool(bin, "quartus_pgm"), "-c", jtagCable.value, "-m", "JTAG",
                       "-o", s"pv;${jic.getAbsolutePath}"), boardDir) !
    ProcessLogger(l => if (Seq("silicon ID", "successful", "Error").exists(l.contains))
                         log.info(l.trim),
                  l => log.error(l))
  if (rc != 0) sys.error(s"EPCS programming failed (exit $rc) -- if it could not recognise the " +
                        s"silicon ID, try -DepcsDevice=EPCS4 or EPCS64")
  log.info("done -- the FPGA holds the SFL now, so it is not running your design.")
  log.info("        `sbt reloadFromFlash` makes it configure from the EPCS; a power cycle also works.")
}

// The boot ROM is a *generation-time* input: Cyclone IV initialises M9K from the programming
// file, so the firmware has to exist before the Verilog is written. Expressing that as a task
// dependency makes the wrong order impossible rather than merely documented.
bootRom := assembleM68k((ThisBuild / baseDirectory).value / "firmware" / "m68k",
                        m68kPrefix.value, "boot", "m68k.ld", streams.value.log)

demoImage := assembleM68k((ThisBuild / baseDirectory).value / "firmware" / "m68k",
                          m68kPrefix.value, "hello", "ram.ld", streams.value.log)

// The point of the serial loader: this path involves no Quartus compile at all. Changing an
// image and seeing it run is two seconds, against two minutes to rebake the M9K.
def loadAndRun(base: File, port: String, image: File, addr: String, log: Logger,
               extra: Seq[String] = Nil): Unit = {
  if (!image.exists()) sys.error(s"$image does not exist")
  val cmd = Seq("python3", "-I", "-B", (base / "tools" / "m68kload.py").getAbsolutePath,
                "--port", port, "--addr", addr, "--run") ++ extra :+ image.getAbsolutePath
  log.info(cmd.mkString(" "))
  val rc = Process(cmd, base) ! ProcessLogger(l => log.info(l), l => log.error(l))
  if (rc != 0) sys.error(s"m68kload.py failed (exit $rc)")
}

loadDemo := {
  val base = (ThisBuild / baseDirectory).value
  loadAndRun(base, serialPort.value, demoImage.value, "101000", streams.value.log)
}

// Load and then install, so the board boots it at the next reset with nothing attached but
// power. The image goes over the UART and onto the card without a card reader ever being
// involved, which is the point of having the SD driver in ROM alongside the monitor.
installDemo := {
  val base = (ThisBuild / baseDirectory).value
  loadAndRun(base, serialPort.value, demoImage.value, "101000", streams.value.log,
             extra = Seq("--install"))
}

// Proof that C is usable on this board, and the seed of anything larger written in it.
//
// The flags are the interesting part. -m68000 is a real target in GCC (-mcpu=68000), not an
// approximation, and it knows the 68000 has no 32-bit multiply or divide -- it emits calls to
// __mulsi3 / __udivsi3 instead. Those live in libgcc, and although Debian's m68k multilib is
// built for the 68020 baseline, the arithmetic helpers are hand-written assembly using muluw and
// divuw and are therefore 68000-safe. -nostdlib keeps the Linux startup files and libc out;
// -fno-pic matters because Debian's gcc defaults to PIC and this links at an absolute address.
//
// cstart.S is linked FIRST and deliberately: both the serial loader and the SD boot jump to the
// load address, so something executable has to be at offset 0.
//
// The 68020-only opcode scan afterwards is not decoration. Nothing in the build would otherwise
// stop a future libgcc routine, or an unnoticed flag change, from slipping in an instruction
// this CPU does not have -- and the failure mode on hardware is an illegal-instruction
// exception a long way from the cause. Note that a long index register, `%a0@(0,%d1:l)`, is
// legal on the 68000; it is the SCALE factor (`:l:4`) that is not, which is why the pattern
// looks for the scale rather than for `:l`.
cDemo := {
  val log  = streams.value.log
  val base = (ThisBuild / baseDirectory).value
  val fw   = base / "firmware" / "m68k"
  val pfx  = m68kPrefix.value
  def run(cmd: Seq[String]): Unit = {
    log.info(cmd.mkString(" "))
    val rc = Process(cmd, fw) ! ProcessLogger(l => log.info(l), l => log.error(l))
    if (rc != 0) sys.error(s"${cmd.head} failed (exit $rc) -- is gcc-m68k-linux-gnu installed?")
  }
  run(Seq(pfx + "gcc", "-m68000", "-Os", "-ffreestanding", "-nostdlib", "-fno-builtin",
          "-fno-pic", "-fomit-frame-pointer", "-Wall", "-Wextra", "-c", "chello.c",
          "-o", "chello.o"))
  run(Seq(pfx + "as", "-m68000", "-o", "cstart.o", "cstart.S"))
  run(Seq(pfx + "ld", "-T", "ram.ld", "-o", "chello.elf", "cstart.o", "chello.o"))
  run(Seq(pfx + "objcopy", "-O", "binary", "chello.elf", "chello.bin"))

  // Process(.., fw) rather than a bare Seq: sbt runs tasks from the build root, so a relative
  // path here looks for the ELF in the wrong directory and the task dies with a bare exit 1.
  val bad = Process(Seq(pfx + "objdump", "-d", "--no-show-raw-insn", "chello.elf"), fw).!!
    .linesIterator.filter(l => Seq(":w:2", ":w:4", ":w:8", ":l:2", ":l:4", ":l:8",
                                   "mulsl ", "mulul ", "divsl ", "divul ", "bfextu", "bfexts",
                                   "bfins", "extbl", "linkl", "rtd ", "pack ", "unpk ",
                                   "moves ", "cas ", "cmp2", "chk2").exists(l.contains)).toList
  if (bad.nonEmpty)
    sys.error(("the image uses instructions the 68000 does not have:" +: bad).mkString("\n"))
  log.info(s"chello.bin: ${(fw / "chello.bin").length()} bytes, clean 68000 code")

  loadAndRun(base, serialPort.value, fw / "chello.bin", "101000", log)
}

// The C flags for anything built for this board. Three are not style, they are load-bearing,
// and each was established by a failure on hardware -- see docs/board-notes.md:
//
//   -fno-expensive-optimizations  GCC's bswap pass rewrites byte-assembly loads such as FatFs's
//     ld_16 into a single big-endian word load. Correct arithmetic, misaligned access, and the
//     68000 takes an address error where the 68020 would not.
//
//   -funsigned-char  char is SIGNED on m68k and UNSIGNED on ARM. Code that is portable in
//     practice because it has only ever run on ARM can depend on that without anyone noticing.
//
//   -fno-pic  Debian's gcc defaults to PIC; these images link at an absolute address.
//
// -nostdlib keeps the Linux startup files and libc out, which is why firmware/dos/minilibc.c
// exists: GCC emits calls to memcpy and memset of its own accord, so they would be needed even
// if FatFs did not ask for them.
// -fno-jump-tables is a verification decision, not a performance one. A switch compiled to a
// jump table puts 16-bit offsets in .text, and objdump disassembles them linearly as
// instructions -- so check68000.py sees plausible-looking 68020 opcodes that are really table
// data. That has produced a false positive twice now, each time sending a hunt after a compiler
// bug that did not exist. Comparison chains cost a little speed and make the static check sound.
//
// -fno-store-merging keeps byte stores as byte stores. FatFs writes little-endian fields a byte
// at a time precisely so that alignment never matters, and GCC's store-merging pass undoes that:
// it turned `dir[11] = AM_LFN; dir[12] = 0` into one word store at an odd offset, and the
// long-name writer's byte pairs into `ror.w #8` plus a word store at dir + 1, 3, 5, 7 and 9 --
// computed addresses, so no static check can see that they are odd. (-mstrict-align does not
// stop it.) It costs FatFs 252 bytes. check68000.py rejects any byte-swap sequence, which is
// what a merge of little-endian bytes leaves behind.
val m68kCFlags = Seq("-m68000", "-Os", "-fno-expensive-optimizations", "-funsigned-char",
                     "-fno-jump-tables", "-fno-store-merging",
                     "-ffreestanding", "-nostdlib", "-fno-builtin", "-fno-pic",
                     "-fomit-frame-pointer")

// The FatFs test: mounts the card, lists the root directory and reads a file, using the same
// vendored ChaN FatFs the atari800-spinalhdl supervisor uses. Read-only, 8.3 names -- see
// docs/board-notes.md for why long filenames are off.
fatTest := {
  val log  = streams.value.log
  val base = (ThisBuild / baseDirectory).value
  val dir  = base / "firmware" / "dos"
  val pfx  = m68kPrefix.value
  def run(cmd: Seq[String]): Unit = {
    val rc = Process(cmd, dir) ! ProcessLogger(l => log.info(l), l => log.error(l))
    if (rc != 0) sys.error(s"${cmd.head} failed (exit $rc) -- is gcc-m68k-linux-gnu installed?")
  }
  val cflags = m68kCFlags ++ Seq("-I.", "-Ilib/fatfs")
  val units  = Seq("con", "sd_spi", "diskio", "minilibc", "m68kdiv", "fattest")
  units.foreach(u => run(Seq(pfx + "gcc") ++ cflags ++ Seq("-Wall", "-c", s"$u.c", "-o", s"$u.o")))
  run(Seq(pfx + "gcc") ++ cflags ++ Seq("-c", "lib/fatfs/ff.c", "-o", "ff.o"))
  run(Seq(pfx + "as", "-m68000", "-o", "cstart.o", "cstart.S"))
  run(Seq(pfx + "gcc", "-m68000", "-nostdlib", "-Wl,--no-warn-rwx-segments", "-T", "dos.ld",
          "-o", "fattest.elf") ++ ("cstart.o" +: units.map(_ + ".o")) ++ Seq("ff.o", "-lgcc"))
  run(Seq(pfx + "objcopy", "-O", "binary", "fattest.elf", "fattest.bin"))
  // Reject 68020 instructions before they reach the board, where they surface as an exception
  // a long way from the cause. Four checks, each of which caught a real defect.
  run(Seq("python3", "-I", "-B", (base / "tools" / "check68000.py").getAbsolutePath,
          pfx + "objdump", "fattest.elf"))
  log.info(s"fattest.bin: ${(dir / "fattest.bin").length()} bytes")
  loadAndRun(base, serialPort.value, dir / "fattest.bin", "101000", log)
}

// Compile a set of .c/.S units in one directory and link them with a given script, then refuse
// the result if it contains an instruction the 68000 cannot execute. Shared by the DOS and by
// the programs that run on it, so neither can drift from the flags the other proved.
def buildM68kC(base: File, dir: File, pfx: String, extraInc: Seq[String], asm: Seq[String],
               cUnits: Seq[String], ld: String, stem: String, log: Logger): File = {
  def run(cmd: Seq[String]): Unit = {
    val rc = Process(cmd, dir) ! ProcessLogger(l => log.info(l), l => log.error(l))
    if (rc != 0) sys.error(s"${cmd.head} failed (exit $rc) -- is gcc-m68k-linux-gnu installed?")
  }
  val cflags = m68kCFlags ++ Seq("-I.") ++ extraInc
  cUnits.foreach(u => run(Seq(pfx + "gcc") ++ cflags ++
                          Seq("-Wall", "-c", s"$u.c", "-o", s"${u.replace('/', '_')}.o")))
  asm.foreach(a => run(Seq(pfx + "as", "-m68000", "-o",
                           a.split('/').last.replace(".S", "") + "_s.o", a)))
  val objs = asm.map(a => a.split('/').last.replace(".S", "") + "_s.o") ++
             cUnits.map(u => u.replace('/', '_') + ".o")
  run(Seq(pfx + "gcc", "-m68000", "-nostdlib", "-Wl,--no-warn-rwx-segments", "-T", ld,
          "-o", s"$stem.elf") ++ objs ++ Seq("-lgcc"))
  run(Seq(pfx + "objcopy", "-O", "binary", s"$stem.elf", s"$stem.bin"))
  run(Seq("python3", "-I", "-B", (base / "tools" / "check68000.py").getAbsolutePath,
          pfx + "objdump", s"$stem.elf"))
  val bin = dir / s"$stem.bin"
  log.info(s"$stem.bin: ${bin.length()} bytes")
  bin
}

// The DOS: shell, TRAP #1 dispatcher and FatFs, built as a loaded image rather than ROM code.
// The ROM is 8KB and every change to it costs a Quartus compile; this is a five-second round
// trip. The ROM keeps only the jobs that must be in ROM -- bootstrap, the vector table handover
// and a monitor to fall back to.
dosImage := {
  val base = (ThisBuild / baseDirectory).value
  buildM68kC(base, base / "firmware" / "dos", m68kPrefix.value, Seq("-Ilib/fatfs"),
             Seq("cstart.S", "syscall.S"),
             // ffunicode is required the moment FF_USE_LFN is non-zero: ff.c's get_fileinfo and
             // follow_path call ff_uni2oem, ff_oem2uni and ff_wtoupper, which live there. With
             // LFN off nothing references them, which is why the list could omit it and still
             // link -- and why turning LFN on fails at link time rather than anywhere useful.
             Seq("dos", "syscall", "con", "sd_spi", "diskio", "minilibc", "m68kdiv",
                 "lib/fatfs/ff", "lib/fatfs/ffunicode"),
             "dos.ld", "dos", streams.value.log)
}

runDos := {
  val base = (ThisBuild / baseDirectory).value
  loadAndRun(base, serialPort.value, dosImage.value, "101000", streams.value.log)
}

installDos := {
  val base = (ThisBuild / baseDirectory).value
  loadAndRun(base, serialPort.value, dosImage.value, "101000", streams.value.log,
             extra = Seq("--install"))
}

// Every program the build makes that runs under the DOS, copied to /bin by the board itself:
// tools/dosput.py sends each with the shell's `l` and writes it with `save`. The standalone suites
// are not among them -- they load at $101000, over the DOS, and bring their own FatFs.
installApps := {
  val base = (ThisBuild / baseDirectory).value
  val log  = streams.value.log
  dosApp.value
  tests68k.value
  val progs = Seq(base / "firmware" / "dosapps" / "cat.bin",
                  base / "firmware" / "tests" / "t_dos.bin") ++ portedApps.value
  val cmd = Seq("python3", "-I", "-B", (base / "tools" / "dosput.py").getAbsolutePath) ++
            progs.map(_.getAbsolutePath)
  log.info(cmd.mkString(" "))
  val rc = Process(cmd, base) ! ProcessLogger(l => log.info(l), l => log.error(l))
  if (rc != 0) sys.error(s"dosput.py failed (exit $rc)")
}

// The library for the programs hcc compiles. Nothing of it is compiled here: tools/hcclib.py
// sends the sources and has the board's hcc, top, jas and ar -- the ones installApps put in /bin
// -- build crt0.o and libc.a in /usr/lib, leaving the sources in /usr/src/libc.
installHcclib := {
  val base = (ThisBuild / baseDirectory).value
  val log  = streams.value.log
  installApps.value
  val cmd = Seq("python3", "-I", "-B", (base / "tools" / "hcclib.py").getAbsolutePath)
  val rc = Process(cmd, base) ! ProcessLogger(l => log.info(l), l => log.error(l))
  if (rc != 0) sys.error(s"hcclib.py failed (exit $rc)")
}

// A program for the DOS: links at $120000 and reaches the outside world only through TRAP #1.
// It shares cstart.S and minilibc.c with the DOS rather than having copies -- the paths look odd
// in the object names and that is the price of not duplicating them.
sdSweep := {
  val base = (ThisBuild / baseDirectory).value
  // Reuses the DOS's driver and console verbatim: the point is to measure the transport the
  // operating system actually uses, not a separate copy of it that might differ.
  buildM68kC(base, base / "firmware" / "sdsweep", m68kPrefix.value, Seq("-I../dos"),
             Seq("../dos/cstart.S"),
             Seq("sweep", "../dos/sd_spi", "../dos/con", "../dos/minilibc", "../dos/m68kdiv"),
             "../dos/dos.ld", "sweep", streams.value.log)
}

sdSoak := {
  val base = (ThisBuild / baseDirectory).value
  buildM68kC(base, base / "firmware" / "sdsweep", m68kPrefix.value, Seq("-I../dos", "-DSOAK"),
             Seq("../dos/cstart.S"),
             Seq("sweep", "../dos/sd_spi", "../dos/con", "../dos/minilibc", "../dos/m68kdiv"),
             "../dos/dos.ld", "soak", streams.value.log)
}

// One image per suite, on purpose. A failure in one layer then cannot take the others down
// with it, and each image links only the layer it is testing -- t_sram pulls in no SD code at
// all, so a result from it cannot be blamed on the card.
tests68k := {
  val base = (ThisBuild / baseDirectory).value
  val dir  = base / "firmware" / "tests"
  val log  = streams.value.log
  val common = Seq("t", "../dos/con", "../dos/minilibc", "../dos/m68kdiv")
  def suite(name: String, extra: Seq[String], asm: Seq[String] = Seq()): Unit =
    buildM68kC(base, dir, m68kPrefix.value, Seq("-I../dos", "-I../dos/lib/fatfs"),
               Seq("../dos/cstart.S") ++ asm, Seq("t_" + name) ++ common ++ extra,
               "../dos/dos.ld", "t_" + name, log)

  suite("bus",   Seq(), Seq("bus.S"))
  suite("reads", Seq(), Seq("reads.S"))
  suite("sram",  Seq())
  suite("sd",    Seq("../dos/sd_spi"))
  suite("fatfs", Seq("../dos/sd_spi", "../dos/diskio",
                     "../dos/lib/fatfs/ff", "../dos/lib/fatfs/ffunicode"))
  suite("fatw",  Seq("../dos/sd_spi", "../dos/diskio",
                     "../dos/lib/fatfs/ff", "../dos/lib/fatfs/ffunicode"))
  suite("mstat", Seq("../dos/sd_spi", "../dos/diskio",
                     "../dos/lib/fatfs/ff", "../dos/lib/fatfs/ffunicode"))

  // The system-call layer is tested from where programs see it, so this one is a DOS program:
  // it links at $120000, talks only through TRAP #1 (dcon.c gives t.c a console over DOS_PUTS)
  // and runtests.py starts the DOS before loading it. It needs the DOS image to be current too.
  dosImage.value
  buildM68kC(base, dir, m68kPrefix.value, Seq("-I../dos"),
             Seq("../dos/cstart.S", "../dosapps/dosabi.S", "dosregs.S"),
             Seq("t_dos", "t", "dcon", "../dos/minilibc", "../dos/m68kdiv"),
             "../dosapps/app.ld", "t_dos", log)
}

test68k := {
  tests68k.value
  val base = (ThisBuild / baseDirectory).value
  val log  = streams.value.log
  log.info("running the suites on the board")
  val rc = Process(Seq("python3", "-I", "-B", "tools/runtests.py"), base) !
    ProcessLogger(l => log.info(l), l => log.warn(l))
  if (rc != 0) sys.error(s"on-board tests failed (exit $rc)")
}

dosApp := {
  val base = (ThisBuild / baseDirectory).value
  buildM68kC(base, base / "firmware" / "dosapps", m68kPrefix.value, Seq("-I../dos"),
             Seq("../dos/cstart.S", "dosabi.S"), Seq("cat", "../dos/minilibc"),
             "app.ld", "cat", streams.value.log)
}

// Programs ported to the DOS, on firmware/libc. Unlike the DOS's own programs they are relocatable
// (firmware/dos/dosabi.h): linked at 0 with --emit-relocs, then made into Atari-format executables
// by tools/elf2prg.py. The DOS places them and gives them the rest of memory for a heap and a stack.
// Everything goes under target/m68k, so the imported Sozobon sources stay as they are; the finished
// programs land in target/m68k/bin, without an extension, which is what they are called in /bin.
def m68kRun(dir: File, log: Logger)(cmd: Seq[String]): Unit = {
  val rc = Process(cmd, dir) ! ProcessLogger(l => log.info(l), l => log.error(l))
  if (rc != 0) sys.error(s"${cmd.head} failed (exit $rc)")
}

libcRuntime := {
  val base = (ThisBuild / baseDirectory).value
  val log  = streams.value.log
  val pfx  = m68kPrefix.value
  val src  = base / "firmware" / "libc"
  val out  = base / "target" / "m68k" / "libc"
  IO.createDirectory(out)
  val run = m68kRun(out, log) _
  val cflags = portedCFlags(base, pfx) :+ "-Wall"
  run(Seq(pfx + "gcc") ++ cflags ++ Seq("-c", (src / "libc.c").toString, "-o", "libc.o"))
  run(Seq(pfx + "gcc") ++ cflags ++ Seq("-c", (base / "firmware" / "dos" / "m68kdiv.c").toString,
                                         "-o", "m68kdiv.o"))
  run(Seq(pfx + "as", "-m68000", "-o", "crt0.o", (src / "crt0.S").toString))
  run(Seq(pfx + "as", "-m68000", "-o", "setjmp.o", (src / "setjmp.S").toString))
  run(Seq(pfx + "as", "-m68000", "-o", "dosabi.o", (base / "firmware" / "dosapps" / "dosabi.S").toString))
  // Software floating point from GCC's own m68k sources, built for a plain 68000: Debian's libgcc
  // has the same routines built for the 68020 (bsr.l, and FPU instructions in the conversions),
  // which check68000.py rejects. lb1sf68.S holds the arithmetic, the comparisons and __mulsi3, one
  // L_ section at a time; fpgnulib.c the conversions between int, float and double.
  val sf = Seq("floatex", "mulsi3", "double", "float", "eqdf2", "nedf2", "gtdf2", "gedf2", "ltdf2",
               "ledf2", "eqsf2", "nesf2", "gtsf2", "gesf2", "ltsf2", "lesf2")
  sf.foreach(l => run(Seq(pfx + "gcc", "-m68000", "-msoft-float", s"-DL_$l", "-c",
                          (src / "softfp" / "lb1sf68.S").toString, "-o", s"sf_$l.o")))
  run(Seq(pfx + "gcc") ++ m68kCFlags ++ Seq("-msoft-float", "-c",
          (src / "softfp" / "fpgnulib.c").toString, "-o", "sf_fpgnulib.o"))
  IO.delete(out / "libsoftfp.a")
  run(Seq(pfx + "ar", "rcs", "libsoftfp.a") ++ (sf.map(l => s"sf_$l.o") :+ "sf_fpgnulib.o"))
  Seq(out / "crt0.o", out / "libc.o", out / "setjmp.o", out / "dosabi.o", out / "m68kdiv.o",
      out / "libsoftfp.a")
}

// Ported code sees firmware/libc/include and GCC's own headers (stdarg.h and the like), and nothing
// else: -nostdinc keeps the cross compiler's glibc headers out, so a header the library does not
// provide is an error at compile time rather than a declaration of something that is not there.
def portedCFlags(base: File, pfx: String): Seq[String] = {
  val gccInc = Process(Seq(pfx + "gcc", "-print-file-name=include")).!!.trim
  m68kCFlags ++ Seq("-nostdinc", "-isystem", gccInc, "-I" + (base / "firmware" / "libc" / "include"),
                    "-I" + (base / "firmware" / "dos"))
}

// Compile `srcs` into `out` and link a relocatable program, bin/<stem>.
def buildPorted(base: File, out: File, pfx: String, runtime: Seq[File], cflags: Seq[String],
                srcs: Seq[File], stem: String, log: Logger): File = {
  IO.createDirectory(out)
  val run = m68kRun(out, log) _
  val objs = srcs.map { s =>
    val o = out / (s.base + ".o")
    run(Seq(pfx + "gcc") ++ cflags ++ Seq("-c", s.toString, "-o", o.toString))
    o.toString
  }
  val elf = out / s"$stem.elf"
  val bin = base / "target" / "m68k" / "bin" / stem
  IO.createDirectory(bin.getParentFile)
  run(Seq(pfx + "gcc", "-m68000", "-nostdlib", "-Wl,-q", "-Wl,--no-warn-rwx-segments",
          "-T", (base / "firmware" / "libc" / "prog.ld").toString, "-o", elf.toString,
          runtime.head.toString) ++ objs ++ runtime.tail.map(_.toString))
  run(Seq("python3", "-I", "-B", (base / "tools" / "check68000.py").toString, pfx + "objdump",
          elf.toString))
  run(Seq("python3", "-I", "-B", (base / "tools" / "elf2prg.py").toString, elf.toString,
          bin.toString))
  bin
}

// Sozobon's four tools as both builds compile them -- portedApps for the board, sozobonReference
// for the host: each tool's units, in firmware/sozobon/<tool>, and the defines it wants.
val sozobonTools = Seq(
  ("hcc", Seq("d2", "decl", "expr", "fix", "fun", "g2", "gen", "gsub", "gunk", "main", "md", "nodes",
              "out_st", "p2", "pre", "tok", "subs_c"), Seq("-DUNIX")),
  ("top", Seq("main", "io", "util", "sym", "func", "branch", "inst", "opcodes", "health", "data",
              "peep1", "peep2", "peep3", "reg"), Seq()),
  ("jas", Seq("cbuf", "cpy", "gen", "hdr", "lex", "main", "ops", "opt", "parse", "pass", "scan",
              "sym"), Seq()),
  ("ld",  Seq("main", "pass1", "pass2", "bio", "syms", "rel", "utls"), Seq("-DNHASH=64")))

// What GCC is told for Sozobon's sources, for either machine; portedApps explains each flag.
def sozobonFlags(sozo: File): Seq[String] =
  Seq("-fsigned-char", "-std=c89", "-w", "-I" + (sozo / "include"),
      "-fno-aggressive-loop-optimizations", "-fno-strict-aliasing", "-fwrapv",
      "-fno-delete-null-pointer-checks", "-include", (sozo / "compat.h").toString)

portedApps := {
  val base = (ThisBuild / baseDirectory).value
  val log  = streams.value.log
  val pfx  = m68kPrefix.value
  val rt   = libcRuntime.value
  val m    = base / "target" / "m68k"
  val libc = base / "firmware" / "libc"
  val sozo = base / "firmware" / "sozobon"
  val cflags = portedCFlags(base, pfx)
  val tests = Seq("libctest", "fptest").map(t =>
    buildPorted(base, m / t, pfx, rt, cflags :+ "-Wall", Seq(libc / s"$t.c"), t, log))
  // Small Linux-style utilities, one source file each.
  val utils = Seq("cmp").map(u =>
    buildPorted(base, m / u, pfx, rt, cflags :+ "-Wall", Seq(base / "firmware" / "utils" / s"$u.c"),
                u, log))
  // Sozobon as it was built on the Atari: K&R C with signed char (hcc compares a char with EOF),
  // and neither TOS nor UNIXHOST defined, so paths take '/' and files are read in the board's own
  // byte order. hcc also wants UNIX, which gives it an IEEE-to-FFP conversion for float constants;
  // ld wants NHASH, its symbol hash size, as its makefile gave it. compat.h declares the library
  // functions Sozobon leaves undeclared, which GCC 14 would reject; include/ has <ar.h>.
  //
  // And GCC is told not to exploit undefined behaviour that a 1991 compiler never did. jas copies
  // a symbol name with `for (i = 0; p->name.here[i] && i < 8; i++)`, reading here[8] before the
  // bound is tested; GCC reasons that the read means i < 8 always holds, drops the test, and an
  // eight-character name then runs the copy off the end of an 8-byte array and the zero-fill
  // after it round memory for ever -- a hang on the board that the host build never showed.
  // -fno-aggressive-loop-optimizations keeps the test; the other three cover type punning,
  // signed overflow and null checks, which old code relies on in the same way.
  val sozoFlags = cflags ++ sozobonFlags(sozo)
  val tools = sozobonTools.map { case (tool, units, extra) =>
    buildPorted(base, m / tool, pfx, rt, sozoFlags ++ extra, units.map(u => sozo / tool / s"$u.c"),
                tool, log)
  }
  val ar  = buildPorted(base, m / "ar", pfx, rt, sozoFlags, Seq(sozo / "tools" / "ar.c"), "ar", log)
  tests ++ utils ++ tools :+ ar
}

// The reference outputs the `ported` suite holds the board's tools to, made by host builds of the
// same tools. They are 32-bit builds, since Sozobon assumes 32-bit longs and pointers throughout,
// with the board build's units and flags; jas and ld add what their make.unx gives a cross build,
// -DUNIXHOST -DLITTLE_ENDIAN and cross.c, which put what they write in the 68000's byte order. The
// steps are the ones the suite runs on the board. Neither test source includes a header -- a host
// hcc would look in the host's /usr/include -- so nothing outside the tree goes into them. Returns
// each output's name in tests/expected with the file just made.
def sozobonReference(base: File, log: Logger): Seq[(String, File)] = {
  val sozo = base / "firmware" / "sozobon"
  val out  = base / "target" / "host32"
  val work = out / "work"
  IO.delete(out)
  IO.createDirectory(work)
  val cc = Seq("gcc", "-m32", "-O1") ++ sozobonFlags(sozo)
  IO.write(out / "probe.c", "int main(void) { return 0; }\n")
  if (Process(cc ++ Seq("-o", (out / "probe").toString, (out / "probe.c").toString)).!(
        ProcessLogger(_ => (), _ => ())) != 0)
    sys.error("gcc -m32 cannot build a 32-bit program here: install gcc-14-multilib -- not " +
              "gcc-multilib, which conflicts with gcc-m68k-linux-gnu and removes it")
  sozobonTools.foreach { case (tool, units, extra) =>
    val cross = if (tool == "jas" || tool == "ld") Seq("-DUNIXHOST", "-DLITTLE_ENDIAN") else Seq()
    val srcs  = (if (cross.isEmpty) units else units :+ "cross").map(u => (sozo / tool / s"$u.c").toString)
    m68kRun(out, log)(cc ++ extra ++ cross ++ Seq("-o", tool) ++ srcs)
  }
  Seq(sozo / "tests" / "hcctest.c", sozo / "tests" / "hello.c",
      base / "firmware" / "hcclib" / "crt0.s", base / "firmware" / "hcclib" / "dos.s")
    .foreach(f => IO.copyFile(f, work / f.getName))
  val t = (tool: String) => (out / tool).toString
  Seq(Seq(t("hcc"), "hcctest.c"), Seq(t("top"), "hcctest.s", "hcctest2.s"),
      Seq(t("jas"), "-o", "hcctest.o", "hcctest2.s"),
      Seq(t("hcc"), "hello.c"), Seq(t("top"), "hello.s", "hello2.s"),
      Seq(t("jas"), "-o", "hello.o", "hello2.s"), Seq(t("jas"), "-o", "crt0.o", "crt0.s"),
      Seq(t("jas"), "-o", "dos.o", "dos.s"), Seq(t("ld"), "-o", "hello", "crt0.o", "hello.o", "dos.o"))
    .foreach(m68kRun(work, log))
  Seq("hcctest.s", "hcctest2.s", "hcctest.o", "hello").map(n => (n, work / n))
}

def sameBytes(a: File, b: File): Boolean =
  b.exists && java.util.Arrays.equals(IO.readBytes(a), IO.readBytes(b))

sozobonRef := {
  val base = (ThisBuild / baseDirectory).value
  val log  = streams.value.log
  val exp  = base / "firmware" / "sozobon" / "tests" / "expected"
  val differ = sozobonReference(base, log).collect { case (n, f) if !sameBytes(f, exp / n) => n }
  if (differ.nonEmpty)
    sys.error(s"${differ.mkString(", ")} ${if (differ.size == 1) "differs" else "differ"} from " +
              "tests/expected; what the tools made is in target/host32/work. If the change is " +
              "meant, run updateSozobonRef")
  log.info("all four reference outputs match tests/expected, byte for byte")
}

updateSozobonRef := {
  val base = (ThisBuild / baseDirectory).value
  val log  = streams.value.log
  val exp  = base / "firmware" / "sozobon" / "tests" / "expected"
  sozobonReference(base, log).foreach { case (n, f) =>
    val same = sameBytes(f, exp / n)
    if (!same) IO.copyFile(f, exp / n)
    log.info(s"  ${if (same) "unchanged" else "updated  "}  $n")
  }
}

// sbt "loadImage path/to/thing.bin"  or  sbt "loadImage path/to/thing.bin 110000"
loadImage := {
  val args = sbt.complete.DefaultParsers.spaceDelimited("<image> [<hex addr>]").parsed
  if (args.isEmpty) sys.error("usage: loadImage <image.bin> [<hex load address>]")
  val base = (ThisBuild / baseDirectory).value
  loadAndRun(base, serialPort.value, file(args.head).getAbsoluteFile,
             args.lift(1).getOrElse("101000"), streams.value.log)
}

generateM68kGlue := Def.taskDyn {
  val _ = bootRom.value
  (hdl / Compile / runMain).toTask(" m68k.boards.M68kGlueTopVerilog")
}.value

fitM68kGlue := {
  generateM68kGlue.value
  quartusCompile(quartusBin.value,
                 (ThisBuild / baseDirectory).value / "boards" / "coreep4ce6-m68k",
                 "m68k_glue", streams.value.log)
}

programM68kGlue := {
  val boardDir = (ThisBuild / baseDirectory).value / "boards" / "coreep4ce6-m68k"
  programImage(quartusBin.value, boardDir, "m68k_glue.sof", jtagCable.value, streams.value.log)
}

// No boot ROM dependency: this one holds the CPU in reset and never executes anything.
generateM68kDbus := Def.taskDyn {
  (hdl / Compile / runMain).toTask(" m68k.boards.M68kDbusTestTopVerilog")
}.value

fitM68kDbus := {
  generateM68kDbus.value
  quartusCompile(quartusBin.value,
                 (ThisBuild / baseDirectory).value / "boards" / "coreep4ce6-m68k-dbus",
                 "m68k_dbus", streams.value.log)
}

dbusTest := {
  val log  = streams.value.log
  val base = (ThisBuild / baseDirectory).value
  val sof  = base / "boards" / "coreep4ce6-m68k-dbus" / "output_files" / "m68k_dbus.sof"
  if (!sof.exists()) sys.error(s"$sof does not exist -- run `sbt fitM68kDbus` first")
  val cmd = Seq("python3", "-I", "-B", (base / "tools" / "dbustest.py").getAbsolutePath,
                "--port", serialPort.value, "--sof", sof.getAbsolutePath,
                "--quartus", quartusTool(quartusBin.value, "quartus_pgm"),
                "--cable", jtagCable.value)
  log.info(cmd.mkString(" "))
  val rc = Process(cmd, base) ! ProcessLogger(l => log.info(l), l => log.error(l))
  if (rc != 0) sys.error(s"dbustest.py failed (exit $rc)")
}

generateM68kSpy := Def.taskDyn {
  val _ = bootRom.value
  (hdl / Compile / runMain).toTask(" m68k.boards.M68kGlueSpyVerilog")
}.value

fitM68kSpy := {
  generateM68kSpy.value
  quartusCompile(quartusBin.value,
                 (ThisBuild / baseDirectory).value / "boards" / "coreep4ce6-m68k-spy",
                 "m68k_spy", streams.value.log)
}

// Loads the spy and decodes what it reports. One task rather than two because the trace only
// exists in the window just after configuration -- the host has to already be listening.
busSpy := {
  val log  = streams.value.log
  val base = (ThisBuild / baseDirectory).value
  val sof  = base / "boards" / "coreep4ce6-m68k-spy" / "output_files" / "m68k_spy.sof"
  if (!sof.exists()) sys.error(s"$sof does not exist -- run `sbt fitM68kSpy` first")
  val cmd = Seq("python3", "-I", "-B", (base / "tools" / "busspy.py").getAbsolutePath,
                "--port", serialPort.value, "--sof", sof.getAbsolutePath,
                "--quartus", quartusTool(quartusBin.value, "quartus_pgm"),
                "--cable", jtagCable.value)
  log.info(cmd.mkString(" "))
  val rc = Process(cmd, base) ! ProcessLogger(l => log.info(l), l => log.error(l))
  if (rc != 0) sys.error(s"busspy.py failed (exit $rc)")
}

generateM68kProbe := Def.taskDyn {
  (hdl / Compile / runMain).toTask(" m68k.boards.M68kProbeTopVerilog")
}.value

fitM68kProbe := {
  generateM68kProbe.value
  quartusCompile(quartusBin.value,
                 (ThisBuild / baseDirectory).value / "boards" / "coreep4ce6-m68k-probe",
                 "m68k_probe", streams.value.log)
}

programM68kProbe := {
  val boardDir = (ThisBuild / baseDirectory).value / "boards" / "coreep4ce6-m68k-probe"
  programImage(quartusBin.value, boardDir, "m68k_probe.sof", jtagCable.value, streams.value.log)
}
