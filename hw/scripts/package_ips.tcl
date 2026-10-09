# package_ips.tcl
# Empaqueta los IP de RoboVolt (hw/ip/rv_*) para usarlos en el block design.
# Uso: vivado -mode batch -source hw/scripts/package_ips.tcl
#
# Cada IP queda en hw/ip/<nombre>/component.xml. El esclavo AXI común
# (hw/ip/common/rv_axil_slave.vhd) se copia dentro de cada IP para que sean
# autocontenidos.

set root   [file normalize [file join [file dirname [info script]] ../..]]
set ipdir  "$root/hw/ip"
set common "$ipdir/common/rv_axil_slave.vhd"
set part   xc7z010clg400-1

# nombre  título  descripción  tamaño del mapa de memoria
set ips {
    {rv_lcd   "RoboVolt LCD"         "ST7735 con doble framebuffer en BRAM y envío SPI por hardware" 65536}
    {rv_adc   "RoboVolt ADC Scanner" "Escáner automático del ADC BH2715FV (8 canales) con envolvente del micrófono" 128}
    {rv_audio "RoboVolt Audio"       "Sintetizador estilo NES: 3 voces tonales + ruido, salida PWM" 128}
    {rv_rgb   "RoboVolt RGB LED"     "PWM de 8 bits para el LED RGB de la booster" 16}
}

foreach ip $ips {
    lassign $ip name title desc range
    set d "$ipdir/$name"
    puts "==> Empaquetando $name"

    file copy -force $common "$d/hdl/"
    file delete -force "$d/component.xml" "$d/xgui"

    create_project -force pkg_$name "$root/build/ip_pkg/$name" -part $part
    set_property target_language VHDL [current_project]
    add_files [glob "$d/hdl/*.vhd"]
    set_property top $name [current_fileset]
    update_compile_order -fileset sources_1

    ipx::package_project -root_dir $d -vendor robovolt.cl -library rv \
        -taxonomy /RoboVolt -import_files false -set_current true -force
    set core [ipx::current_core]
    set_property name                $name                     $core
    set_property version             1.0                       $core
    set_property display_name        $title                    $core
    set_property description         $desc                     $core
    set_property vendor_display_name "RoboVolt UC (IEE2463)"   $core
    set_property company_url         "https://github.com/IEE2463-SEP" $core
    set_property supported_families  {zynq Production}         $core

    # lcd_rst_n es un pin común hacia la pantalla, no una interfaz de reset
    foreach bi [ipx::get_bus_interfaces -of_objects $core] {
        if {[get_property name $bi] eq "lcd_rst_n"} { ipx::remove_bus_interface lcd_rst_n $core }
    }

    # tamaño del bloque de direcciones del esclavo AXI
    set mm [lindex [ipx::get_memory_maps -of_objects $core] 0]
    set ab [lindex [ipx::get_address_blocks -of_objects $mm] 0]
    puts "    bus: [get_property name [ipx::get_bus_interfaces -of_objects $core]]  memory map: [get_property name $mm]"
    set_property range $range $ab

    ipx::create_xgui_files $core
    ipx::update_checksums  $core
    ipx::check_integrity   $core
    ipx::save_core         $core
    close_project
}
puts "==> IP empaquetados en $ipdir"
