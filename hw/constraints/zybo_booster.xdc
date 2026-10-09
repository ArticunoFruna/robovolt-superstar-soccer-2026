## zybo_booster.xdc
## Pines de la Zybo Z7-10 hacia la tarjeta adaptadora + BoosterPack MKII.
## Solo se restringen los pines que usa el diseño (el XDC de 2024 tenía un
## puerto BTN_JY inexistente que generaba un critical warning).

## ---------------------------------------------------------------- Pmod JC
## ADC BH2715FV (SPI, máx. 3.52 MHz)
set_property -dict { PACKAGE_PIN T12 IOSTANDARD LVCMOS33 } [get_ports adc_sclk]
set_property -dict { PACKAGE_PIN U12 IOSTANDARD LVCMOS33 } [get_ports adc_cs_n]
set_property -dict { PACKAGE_PIN Y14 IOSTANDARD LVCMOS33 } [get_ports adc_sdin]
set_property -dict { PACKAGE_PIN W14 IOSTANDARD LVCMOS33 } [get_ports adc_sdout]
## LED RGB (cada color maneja un NPN: '1' = encendido)
set_property -dict { PACKAGE_PIN W15 IOSTANDARD LVCMOS33 } [get_ports led_r]
set_property -dict { PACKAGE_PIN T11 IOSTANDARD LVCMOS33 } [get_ports led_g]
set_property -dict { PACKAGE_PIN T10 IOSTANDARD LVCMOS33 } [get_ports led_b]

## ---------------------------------------------------------------- Pmod JD
set_property -dict { PACKAGE_PIN T14 IOSTANDARD LVCMOS33 } [get_ports buzzer]
## Botones: [0] botón 1 (S1), [1] botón 2 (S2), [2] botón del joystick.
## Todos tienen pull-up en la booster (activos en bajo).
set_property -dict { PACKAGE_PIN T15 IOSTANDARD LVCMOS33 } [get_ports {buttons_tri_i[0]}]
set_property -dict { PACKAGE_PIN P14 IOSTANDARD LVCMOS33 } [get_ports {buttons_tri_i[1]}]
set_property -dict { PACKAGE_PIN R14 IOSTANDARD LVCMOS33 } [get_ports {buttons_tri_i[2]}]
## Interrupciones de sensores (open-drain, activas en bajo): [0] OPT3001, [1] TMP006 DRDY
set_property -dict { PACKAGE_PIN U15 IOSTANDARD LVCMOS33 PULLUP true } [get_ports {sensor_irq_tri_i[0]}]
set_property -dict { PACKAGE_PIN U14 IOSTANDARD LVCMOS33 PULLUP true } [get_ports {sensor_irq_tri_i[1]}]
## I2C (OPT3001 en 0x44, TMP006 en 0x40)
set_property -dict { PACKAGE_PIN V17 IOSTANDARD LVCMOS33 PULLUP true } [get_ports iic_scl_io]
set_property -dict { PACKAGE_PIN V18 IOSTANDARD LVCMOS33 PULLUP true } [get_ports iic_sda_io]

## ---------------------------------------------------------------- Pmod JE
## Pantalla ST7735S (SPI hasta 25 MHz desde rv_lcd)
set_property -dict { PACKAGE_PIN V13 IOSTANDARD LVCMOS33 SLEW FAST } [get_ports lcd_sck]
set_property -dict { PACKAGE_PIN J15 IOSTANDARD LVCMOS33 SLEW FAST } [get_ports lcd_mosi]
set_property -dict { PACKAGE_PIN W16 IOSTANDARD LVCMOS33 } [get_ports lcd_cs_n]
set_property -dict { PACKAGE_PIN V12 IOSTANDARD LVCMOS33 } [get_ports lcd_dc]
set_property -dict { PACKAGE_PIN H15 IOSTANDARD LVCMOS33 } [get_ports lcd_rst_n]

## ---------------------------------------------------------------- Timing
## Las salidas SPI/PWM salen de flip-flops a frecuencias <= 25 MHz y las
## entradas son asíncronas (se sincronizan dentro de los IP): no se analizan
## como rutas síncronas con el reloj de 100 MHz.
set_false_path -to   [get_ports {lcd_* adc_sclk adc_cs_n adc_sdin led_* buzzer}]
set_false_path -from [get_ports {adc_sdout buttons_tri_i[*] sensor_irq_tri_i[*]}]
