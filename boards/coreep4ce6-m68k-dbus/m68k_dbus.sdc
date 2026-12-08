create_clock -name clk50 -period 20.000 [get_ports clk50]
create_generated_clock -name cpuClk -source [get_ports clk50] -divide_by 8 [get_ports cpuClk]
derive_clock_uncertainty

set boardTraceMaxNs 2.0
set boardTraceMinNs 0.5

# The FPGA is the bus master in this design, so the address bus is an output and the only input
# that matters is the data bus coming back from the SRAM, plus rxd.
set fpgaOutputs {cpuA[*] cpuResetN cpuHaltN cpuMode cpuDtackN cpuBerrN cpuAvecN cpuIplN[*] \
                 cpuBrN sramCeN sramOeN sramWeN sramUbN sramLbN txd ctsN led}

set_input_delay  -clock clk50 -max $boardTraceMaxNs [get_ports {rxd cpuD[*]}]
set_input_delay  -clock clk50 -min $boardTraceMinNs [get_ports {rxd cpuD[*]}]
set_output_delay -clock clk50 -max $boardTraceMaxNs [get_ports $fpgaOutputs]
set_output_delay -clock clk50 -min $boardTraceMinNs [get_ports $fpgaOutputs]
set_output_delay -clock clk50 -max $boardTraceMaxNs [get_ports {cpuD[*]}]
set_output_delay -clock clk50 -min $boardTraceMinNs [get_ports {cpuD[*]}]

# Each test phase is four clk50 ticks, so every strobe and the data it goes with have 80ns to
# settle, not 20ns. The sample point is a further 160ns after OE# falls.
set_multicycle_path -setup -from [get_registers *] -to [get_ports [concat $fpgaOutputs {cpuD[*]}]] 4
set_multicycle_path -hold  -from [get_registers *] -to [get_ports [concat $fpgaOutputs {cpuD[*]}]] 3
