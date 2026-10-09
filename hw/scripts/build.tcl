# build.tcl
# Sintetiza, implementa, genera el bitstream y exporta el XSA para Vitis.
# Uso: vivado -mode batch -source hw/scripts/build.tcl
# Resultado: build/robovolt.xsa (con bitstream) y reportes en build/reports/

set root  [file normalize [file join [file dirname [info script]] ../..]]
set build "$root/build"
set jobs  [expr {[info exists ::env(JOBS)] ? $::env(JOBS) : 8}]

open_project "$build/vivado/robovolt2026.xpr"

# mapa de direcciones (lo usa el README y sirve para revisar xparameters.h)
open_bd_design [get_files robovolt.bd]
file mkdir "$build/reports"
set fh [open "$build/reports/address_map.txt" w]
foreach seg [lsort [get_bd_addr_segs -of_objects [get_bd_addr_spaces ps7/Data]]] {
    puts $fh [format "%-40s 0x%08X  %s" [get_property name $seg] \
        [get_property offset $seg] [get_property range $seg]]
}
close $fh
close_bd_design [current_bd_design]

reset_run synth_1
launch_runs synth_1 -jobs $jobs
wait_on_run synth_1
if {[get_property PROGRESS [get_runs synth_1]] ne "100%"} { error "Falló la síntesis" }

launch_runs impl_1 -to_step write_bitstream -jobs $jobs
wait_on_run impl_1
if {[get_property PROGRESS [get_runs impl_1]] ne "100%"} { error "Falló la implementación" }

open_run impl_1
report_timing_summary -file "$build/reports/timing_summary.rpt"
report_utilization    -file "$build/reports/utilization.rpt"
report_utilization -hierarchical -hierarchical_depth 2 -file "$build/reports/utilization_hier.rpt"

set wns [get_property SLACK [get_timing_paths -max_paths 1 -nworst 1 -setup]]
set whs [get_property SLACK [get_timing_paths -max_paths 1 -nworst 1 -hold]]
puts "==> WNS = $wns ns   WHS = $whs ns"

write_hw_platform -fixed -include_bit -force "$build/robovolt.xsa"
file copy -force "$build/vivado/robovolt2026.runs/impl_1/robovolt_wrapper.bit" "$build/robovolt.bit"
file copy -force "$build/vivado/robovolt2026.runs/impl_1/robovolt_wrapper.ltx" "$build/robovolt.ltx"
puts "==> XSA exportado: $build/robovolt.xsa"
