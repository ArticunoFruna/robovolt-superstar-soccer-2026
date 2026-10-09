# create_project.tcl
# Crea desde cero el proyecto Vivado 2023.1 de RoboVolt 2026 y su block design.
# Uso: vivado -mode batch -source hw/scripts/create_project.tcl
#      (antes: hw/scripts/package_ips.tcl para empaquetar los IP propios)
#
# Bloques:
#   ps7            Zynq (preset Zybo Z7-10, UART1, SD0, FCLK0 = 100 MHz)
#   rv_lcd_0       pantalla ST7735 con doble framebuffer en BRAM   (IP propio)
#   rv_adc_0       escáner del ADC BH2715FV                        (IP propio)
#   rv_audio_0     sintetizador NES -> buzzer                      (IP propio)
#   rv_rgb_0       PWM del LED RGB                                 (IP propio)
#   iic_sensors    AXI IIC: OPT3001 (luz) y TMP006 (temperatura)
#   gpio_buttons   botón 1, botón 2 y botón del joystick
#   gpio_sensors   interrupciones del OPT3001 y del TMP006 (con IRQ)
#   timer_audio    tick de 1 kHz del secuenciador de música         (IRQ)
#   timer_game     tick de 60 Hz del juego                         (IRQ)
#   ila_0 / vio_0  depuración (SPI de pantalla y ADC, mezcla de audio, mute)

set root  [file normalize [file join [file dirname [info script]] ../..]]
set build "$root/build/vivado"
set part  xc7z010clg400-1
set board digilentinc.com:zybo-z7-10:part0:1.2

create_project robovolt2026 $build -part $part -force
set_property board_part $board [current_project]
set_property target_language VHDL [current_project]
set_property ip_repo_paths "$root/hw/ip" [current_project]
update_ip_catalog

create_bd_design robovolt

# ------------------------------------------------------------------ Zynq PS
set ps [create_bd_cell -type ip -vlnv xilinx.com:ip:processing_system7:5.5 ps7]
apply_bd_automation -rule xilinx.com:bd_rule:processing_system7 \
    -config {make_external "FIXED_IO, DDR" apply_board_preset "1" Master "Disable" Slave "Disable"} $ps
set_property -dict [list \
    CONFIG.PCW_FPGA0_PERIPHERAL_FREQMHZ {100} \
    CONFIG.PCW_USE_FABRIC_INTERRUPT {1} \
    CONFIG.PCW_IRQ_F2P_INTR {1} \
    CONFIG.PCW_SD0_PERIPHERAL_ENABLE {1} \
    CONFIG.PCW_UART1_PERIPHERAL_ENABLE {1} \
    CONFIG.PCW_USE_M_AXI_GP0 {1} \
] $ps

# ------------------------------------------------------------------ IP propios
set lcd   [create_bd_cell -type ip -vlnv robovolt.cl:rv:rv_lcd:1.0   rv_lcd_0]
set adc   [create_bd_cell -type ip -vlnv robovolt.cl:rv:rv_adc:1.0   rv_adc_0]
set audio [create_bd_cell -type ip -vlnv robovolt.cl:rv:rv_audio:1.0 rv_audio_0]
set rgb   [create_bd_cell -type ip -vlnv robovolt.cl:rv:rv_rgb:1.0   rv_rgb_0]

# ------------------------------------------------------------------ IP de Xilinx
set iic [create_bd_cell -type ip -vlnv xilinx.com:ip:axi_iic:2.1 iic_sensors]
set_property CONFIG.IIC_FREQ_KHZ {400} $iic

set gbtn [create_bd_cell -type ip -vlnv xilinx.com:ip:axi_gpio:2.0 gpio_buttons]
set_property -dict [list CONFIG.C_GPIO_WIDTH {3} CONFIG.C_ALL_INPUTS {1}] $gbtn

set gsen [create_bd_cell -type ip -vlnv xilinx.com:ip:axi_gpio:2.0 gpio_sensors]
set_property -dict [list CONFIG.C_GPIO_WIDTH {2} CONFIG.C_ALL_INPUTS {1} \
                         CONFIG.C_INTERRUPT_PRESENT {1}] $gsen

set tmr_audio [create_bd_cell -type ip -vlnv xilinx.com:ip:axi_timer:2.0 timer_audio]
set tmr_game  [create_bd_cell -type ip -vlnv xilinx.com:ip:axi_timer:2.0 timer_game]
set_property CONFIG.enable_timer2 {0} $tmr_audio
set_property CONFIG.enable_timer2 {0} $tmr_game

# ------------------------------------------------------------------ AXI (GP0)
foreach slv [list rv_lcd_0/s_axi rv_adc_0/s_axi rv_audio_0/s_axi rv_rgb_0/s_axi \
                  iic_sensors/S_AXI gpio_buttons/S_AXI gpio_sensors/S_AXI \
                  timer_audio/S_AXI timer_game/S_AXI] {
    apply_bd_automation -rule xilinx.com:bd_rule:axi4 \
        -config {Master "/ps7/M_AXI_GP0" Clk_master "Auto" Clk_slave "Auto" Clk_xbar "Auto" intc_ip "Auto" master_apm "0"} \
        [get_bd_intf_pins $slv]
}

# ------------------------------------------------------------------ interrupciones
set irq_cat [create_bd_cell -type ip -vlnv xilinx.com:ip:xlconcat:2.1 irq_concat]
set_property CONFIG.NUM_PORTS {4} $irq_cat
connect_bd_net [get_bd_pins timer_audio/interrupt]   [get_bd_pins irq_concat/In0]
connect_bd_net [get_bd_pins timer_game/interrupt]    [get_bd_pins irq_concat/In1]
connect_bd_net [get_bd_pins gpio_sensors/ip2intc_irpt] [get_bd_pins irq_concat/In2]
connect_bd_net [get_bd_pins rv_lcd_0/irq]            [get_bd_pins irq_concat/In3]
connect_bd_net [get_bd_pins irq_concat/dout]         [get_bd_pins ps7/IRQ_F2P]

# ------------------------------------------------------------------ puertos externos
foreach p {lcd_sck lcd_mosi lcd_cs_n lcd_dc lcd_rst_n} {
    create_bd_port -dir O $p
    connect_bd_net [get_bd_pins rv_lcd_0/$p] [get_bd_ports $p]
}
foreach p {adc_sclk adc_cs_n adc_sdin} {
    create_bd_port -dir O $p
    connect_bd_net [get_bd_pins rv_adc_0/$p] [get_bd_ports $p]
}
create_bd_port -dir I adc_sdout
connect_bd_net [get_bd_ports adc_sdout] [get_bd_pins rv_adc_0/adc_sdout]

create_bd_port -dir O buzzer
connect_bd_net [get_bd_pins rv_audio_0/buzzer] [get_bd_ports buzzer]

foreach p {led_r led_g led_b} {
    create_bd_port -dir O $p
    connect_bd_net [get_bd_pins rv_rgb_0/$p] [get_bd_ports $p]
}

create_bd_intf_port -mode Master -vlnv xilinx.com:interface:iic_rtl:1.0 iic
connect_bd_intf_net [get_bd_intf_pins iic_sensors/IIC] [get_bd_intf_ports iic]

create_bd_intf_port -mode Master -vlnv xilinx.com:interface:gpio_rtl:1.0 buttons
connect_bd_intf_net [get_bd_intf_pins gpio_buttons/GPIO] [get_bd_intf_ports buttons]

create_bd_intf_port -mode Master -vlnv xilinx.com:interface:gpio_rtl:1.0 sensor_irq
connect_bd_intf_net [get_bd_intf_pins gpio_sensors/GPIO] [get_bd_intf_ports sensor_irq]

# ------------------------------------------------------------------ depuración (AC5)
# ILA: mira las señales físicas para validar las transacciones SPI y el audio.
set lcd_bus [create_bd_cell -type ip -vlnv xilinx.com:ip:xlconcat:2.1 ila_lcd_bus]
set_property CONFIG.NUM_PORTS {4} $lcd_bus
connect_bd_net [get_bd_pins rv_lcd_0/lcd_sck]  [get_bd_pins ila_lcd_bus/In0]
connect_bd_net [get_bd_pins rv_lcd_0/lcd_mosi] [get_bd_pins ila_lcd_bus/In1]
connect_bd_net [get_bd_pins rv_lcd_0/lcd_cs_n] [get_bd_pins ila_lcd_bus/In2]
connect_bd_net [get_bd_pins rv_lcd_0/lcd_dc]   [get_bd_pins ila_lcd_bus/In3]

set adc_bus [create_bd_cell -type ip -vlnv xilinx.com:ip:xlconcat:2.1 ila_adc_bus]
set_property CONFIG.NUM_PORTS {4} $adc_bus
connect_bd_net [get_bd_pins rv_adc_0/adc_sclk]  [get_bd_pins ila_adc_bus/In0]
connect_bd_net [get_bd_pins rv_adc_0/adc_cs_n]  [get_bd_pins ila_adc_bus/In1]
connect_bd_net [get_bd_pins rv_adc_0/adc_sdin]  [get_bd_pins ila_adc_bus/In2]
connect_bd_net [get_bd_ports adc_sdout]         [get_bd_pins ila_adc_bus/In3]

set ila [create_bd_cell -type ip -vlnv xilinx.com:ip:ila:6.2 ila_0]
set_property -dict [list \
    CONFIG.C_MONITOR_TYPE {Native} \
    CONFIG.C_ENABLE_ILA_AXI_MON {false} \
    CONFIG.C_NUM_OF_PROBES {5} \
    CONFIG.C_DATA_DEPTH {4096} \
    CONFIG.C_PROBE0_WIDTH {8} \
    CONFIG.C_PROBE1_WIDTH {1} \
    CONFIG.C_PROBE2_WIDTH {4} \
    CONFIG.C_PROBE3_WIDTH {4} \
    CONFIG.C_PROBE4_WIDTH {10} \
] $ila
connect_bd_net [get_bd_pins rv_audio_0/level]  [get_bd_pins ila_0/probe0]
connect_bd_net [get_bd_pins rv_audio_0/buzzer] [get_bd_pins ila_0/probe1]
connect_bd_net [get_bd_pins ila_lcd_bus/dout]  [get_bd_pins ila_0/probe2]
connect_bd_net [get_bd_pins ila_adc_bus/dout]  [get_bd_pins ila_0/probe3]
connect_bd_net [get_bd_pins rv_adc_0/mic_level] [get_bd_pins ila_0/probe4]
connect_bd_net [get_bd_pins ps7/FCLK_CLK0]     [get_bd_pins ila_0/clk]

# VIO: silencia el buzzer desde Vivado y muestra en vivo el micrófono y el audio.
set vio [create_bd_cell -type ip -vlnv xilinx.com:ip:vio:3.0 vio_0]
set_property -dict [list \
    CONFIG.C_NUM_PROBE_IN {2} \
    CONFIG.C_NUM_PROBE_OUT {1} \
    CONFIG.C_PROBE_IN0_WIDTH {10} \
    CONFIG.C_PROBE_IN1_WIDTH {8} \
    CONFIG.C_PROBE_OUT0_WIDTH {1} \
    CONFIG.C_PROBE_OUT0_INIT_VAL {0x0} \
] $vio
connect_bd_net [get_bd_pins ps7/FCLK_CLK0]      [get_bd_pins vio_0/clk]
connect_bd_net [get_bd_pins rv_adc_0/mic_level] [get_bd_pins vio_0/probe_in0]
connect_bd_net [get_bd_pins rv_audio_0/level]   [get_bd_pins vio_0/probe_in1]
connect_bd_net [get_bd_pins vio_0/probe_out0]   [get_bd_pins rv_audio_0/mute]

# ------------------------------------------------------------------ direcciones
assign_bd_address
# IP propios en direcciones fáciles de recordar
set_property offset 0x43C00000 [get_bd_addr_segs {ps7/Data/SEG_rv_lcd_0_reg0}]
set_property range  64K        [get_bd_addr_segs {ps7/Data/SEG_rv_lcd_0_reg0}]
set_property offset 0x43C10000 [get_bd_addr_segs {ps7/Data/SEG_rv_adc_0_reg0}]
set_property offset 0x43C20000 [get_bd_addr_segs {ps7/Data/SEG_rv_audio_0_reg0}]
set_property offset 0x43C30000 [get_bd_addr_segs {ps7/Data/SEG_rv_rgb_0_reg0}]

regenerate_bd_layout
validate_bd_design
save_bd_design

# ------------------------------------------------------------------ wrapper + XDC
set bd_file [get_files robovolt.bd]
make_wrapper -files $bd_file -top
add_files -norecurse "$build/robovolt2026.gen/sources_1/bd/robovolt/hdl/robovolt_wrapper.vhd"
set_property top robovolt_wrapper [current_fileset]
add_files -fileset constrs_1 -norecurse "$root/hw/constraints/zybo_booster.xdc"
update_compile_order -fileset sources_1

puts "==> Proyecto creado en $build"
