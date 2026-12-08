// 68sec000: an MC68SEC000 single-board computer whose glue logic, memory controller and boot ROM
// live in a Waveshare CoreEP4CE6 (Cyclone IV E EP4CE6E22C8) carried on a custom carrier board --
// schematic SCH_MC68SEC000-CoreEP4CE6. Sibling project to w65c02-10m02sce144, same method, same
// SpinalHDL -> Verilog -> Quartus -> board workflow, different CPU.
//
// The board: MC68SEC000 (QFP-64) on a 16-bit bus shared directly with an IS61WV25616 (256K x 16
// SRAM), two CH340E USB-UART bridges, and a microSD socket. The FPGA observes the CPU's address
// bus and drives only the strobes, /DTACK and -- for boot ROM and UART reads -- the data bus.
//
// Usage:
//   sbt fitM68kProbe              compile the bring-up bitstream
//   sbt programM68kProbe          load it over JTAG (volatile SRAM configuration)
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

ThisBuild / quartusBin := file(sys.props.getOrElse("quartusBin",
  sys.env.getOrElse("QUARTUS_BIN", "/opt/altera/18.1/quartus/bin")))
ThisBuild / jtagCable  := sys.props.getOrElse("jtagCable", "USB-Blaster")
// UART1 is a CH340E, which the ch341 driver exposes as ttyUSB -- not the ttyACM an MCP2221A
// would give. UART0 is wired identically but does not enumerate (see docs/board-notes.md).
ThisBuild / serialPort := sys.props.getOrElse("serialPort", "/dev/ttyUSB0")

lazy val generateM68kProbe = taskKey[Unit]("generate Verilog for the bring-up bitstream")
lazy val fitM68kProbe      = taskKey[Unit]("full Quartus compile of the bring-up bitstream")
lazy val programM68kProbe  = taskKey[Unit]("configure the FPGA with the probe over JTAG")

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
