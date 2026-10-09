# run_jtag.tcl
# Programa la FPGA y carga la aplicación por JTAG (sin tocar la SD).
# Uso: xsct sw/scripts/run_jtag.tcl
set root [file normalize [file join [file dirname [info script]] ../..]]

connect
targets -set -nocase -filter {name =~ "APU*"}
rst -system
after 1000
fpga -file "$root/build/robovolt.bit"
targets -set -nocase -filter {name =~ "*A9*#0"}
source "$root/build/vitis/rv_platform/hw/ps7_init.tcl"
ps7_init
ps7_post_config
dow "$root/build/robovolt.elf"
con
puts "==> RoboVolt corriendo"
disconnect
