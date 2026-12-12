create_clock -name clk50 -period 20.000 [get_ports clk50]

# cpuClk is clk50 divided by 8 (6.25MHz) driven straight out of a pin. Declared as a generated
# clock so the divider is analysed rather than treated as don't-care logic.
create_generated_clock -name cpuClk -source [get_ports clk50] -divide_by 8 [get_ports cpuClk]

derive_clock_uncertainty

# Board-trace numbers are placeholders, consistent with the sibling project. Short traces on a
# through-hole module carrier, so pessimistic if anything.
set boardTraceMaxNs 2.0
set boardTraceMinNs 0.5

set cpuInputs {cpuA[*] cpuAsN cpuUdsN cpuLdsN cpuRwN cpuFc[*] cpuBgN rxd}
set fpgaOutputs {cpuDtackN cpuResetN cpuHaltN cpuMode cpuBerrN cpuAvecN cpuIplN[*] cpuBrN \
                 sramCeN sramOeN sramWeN sramUbN sramLbN txd ctsN led}

set_input_delay  -clock clk50 -max $boardTraceMaxNs [get_ports $cpuInputs]
set_input_delay  -clock clk50 -min $boardTraceMinNs [get_ports $cpuInputs]
set_output_delay -clock clk50 -max $boardTraceMaxNs [get_ports $fpgaOutputs]
set_output_delay -clock clk50 -min $boardTraceMinNs [get_ports $fpgaOutputs]

# cpuD is a genuine bidirectional pin -- the CPU, the SRAM and this FPGA all drive it at
# different times -- so constrain both directions.
set_input_delay  -clock clk50 -max $boardTraceMaxNs [get_ports {cpuD[*]}]
set_input_delay  -clock clk50 -min $boardTraceMinNs [get_ports {cpuD[*]}]
set_output_delay -clock clk50 -max $boardTraceMaxNs [get_ports {cpuD[*]}]
set_output_delay -clock clk50 -min $boardTraceMinNs [get_ports {cpuD[*]}]

# The strobes and the data the FPGA drives are combinational functions of the address bus and the
# synchronised strobes, with no registered I/O stage, so plain single-period analysis would hold
# the whole decode chain to 20ns. That is far stricter than the protocol: a 68000 bus cycle here
# is 4 cpuClk periods = 640ns = 32 clk50 ticks, and the address is stable for the whole of it.
# /DTACK is not asserted until `ready` (3 ticks in), which is the real budget. Multicycle 4/3 is
# the conventional N/(N-1) pairing at a quarter of that, leaving a large margin on top.
set_multicycle_path -setup -from [get_ports $cpuInputs] -to [get_ports [concat $fpgaOutputs {cpuD[*]}]] 4
set_multicycle_path -hold  -from [get_ports $cpuInputs] -to [get_ports [concat $fpgaOutputs {cpuD[*]}]] 3

# Reading a register the FPGA holds (the UART's RX byte and status) reaches cpuD through the same
# mux tree and deserves the same relaxation: it only has to be valid when the CPU latches at the
# end of the cycle, not within one clk50 tick of the address changing.
set_multicycle_path -setup -from [get_registers *] -to [get_ports {cpuD[*]}] 4
set_multicycle_path -hold  -from [get_registers *] -to [get_ports {cpuD[*]}] 3

# The one path where the multicycle above would be too loose to be the real requirement: the SRAM
# strobes must not outlast the address they were decoded from, or a write lands in the wrong
# word. Pin it well inside one cpuClk phase (80ns) rather than letting the fitter use the 80ns
# four clk50 periods would permit.
# These pin-to-pin paths decode the address straight into SRAM strobes and the data-bus enable.
# They used to be allowed 40-80ns, which let the placer route them anywhere; a build that routed
# them long reproduced SRAM corruption at a fixed address almost every run. 20ns keeps them short
# on every build. (The write pulse itself no longer depends on them -- see sramWeN in the RTL.)
set_max_delay -from [get_ports {cpuA[*]}] -to [get_ports {sramCeN sramOeN sramUbN sramLbN sramWeN}] 20.0
set_max_delay -from [get_ports {cpuA[*]}] -to [get_ports {cpuD[*]}] 20.0
# ceEndRaw releases /CE straight from the /AS pin, and the point of it is to beat the address
# change that the 68000 may start 30ns after /AS negates. Hold that path well inside it.
set_max_delay -from [get_ports cpuAsN] -to [get_ports sramCeN] 15.0
