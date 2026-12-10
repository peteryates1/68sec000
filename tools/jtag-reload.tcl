# Force the FPGA to reconfigure from the EPCS without touching the power.
#
# Altera's JTAG instruction set includes PULSE_NCONFIG, which pulses nCONFIG internally and so
# restarts configuration from whatever MSEL selects -- on this module active serial, i.e. the
# EPCS16. The instruction register on Cyclone IV is 10 bits wide and PULSE_NCONFIG is
# 0000000001, hence -ir_value 1.
#
# This is worth having for a reason beyond convenience. A JTAG .sof download proves nothing about
# what is in flash; writing the flash leaves the Serial Flash Loader in the FPGA, not the design.
# Only a reconfiguration FROM flash shows that the bitstream in flash is the one you meant to put
# there -- and that is exactly what this does, with no physical access to the board.
package require ::quartus::jtag

set hw [lindex [get_hardware_names] 0]
if {$hw eq ""} { error "no JTAG hardware found -- is the USB-Blaster connected?" }
puts "hardware: $hw"
set dev [lindex [get_device_names -hardware_name $hw] 0]
if {$dev eq ""} { error "no device on the JTAG chain -- is the module powered?" }
puts "device:   $dev"

open_device -hardware_name $hw -device_name $dev
device_lock -timeout 10000
# The device leaves the chain while it reconfigures, so calls after the shift may fail. That is
# the expected outcome, not an error, so each is tolerated individually.
if {[catch {device_ir_shift -ir_value 1 -no_captured_ir_value} msg]} {
    puts "ir_shift reported: $msg"
}
catch {device_unlock}
catch {close_device}
puts "PULSE_NCONFIG issued"
