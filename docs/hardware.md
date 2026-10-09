# Hardware (Vivado 2023.1)

Todo el hardware se reconstruye con tres scripts; no hay `.xpr` en el repositorio.

| Script | Qué hace |
|---|---|
| `hw/scripts/package_ips.tcl` | Empaqueta los 4 IP propios (`hw/ip/rv_*`) con `ipx::package_project` |
| `hw/scripts/create_project.tcl` | Crea el proyecto, el block design completo, el wrapper y agrega el XDC |
| `hw/scripts/build.tcl` | Síntesis, implementación, bitstream, reportes y `build/robovolt.xsa` |

## Idea general: separar el protocolo de la lógica

Los cuatro IP comparten [`rv_axil_slave.vhd`](../hw/ip/common/rv_axil_slave.vhd),
un esclavo AXI4-Lite genérico que convierte el protocolo AXI en un "bus de
registros" muy simple:

```
wr_en  wr_addr  wr_data  wr_strb     -> una escritura (dura 1 ciclo)
rd_en  rd_addr  -> rd_data            (el IP responde 1 ciclo después)
```

Así cada IP (`*_core.vhd`) solo describe *su* lógica, sin repetir la
plantilla de 400 líneas que genera Vivado. La latencia de lectura de 1 ciclo
permite leer tanto registros como BRAM.

```mermaid
flowchart LR
  AXI["AXI4-Lite<br/>(GP0)"] --> S["rv_axil_slave"]
  S -- "wr_en, wr_addr,<br/>wr_data, wr_strb" --> C["rv_xxx_core"]
  S -- "rd_en, rd_addr" --> C
  C -- "rd_data (latencia 1)" --> S
  C --> P["pines"]
```

## Mapa de direcciones

| Bloque | Dirección | Tamaño |
|---|---|---|
| `rv_lcd_0` | `0x43C0_0000` | 64 KB (registros + framebuffer) |
| `rv_adc_0` | `0x43C1_0000` | 4 KB |
| `rv_audio_0` | `0x43C2_0000` | 4 KB |
| `rv_rgb_0` | `0x43C3_0000` | 4 KB |
| `gpio_buttons` | `0x4120_0000` | 64 KB |
| `gpio_sensors` | `0x4121_0000` | 64 KB |
| `iic_sensors` | `0x4160_0000` | 64 KB |
| `timer_audio` | `0x4280_0000` | 64 KB |
| `timer_game` | `0x4281_0000` | 64 KB |

Interrupciones (`IRQ_F2P`): 61 `timer_audio`, 62 `timer_game`, 63 `gpio_sensors`, 64 `rv_lcd`.

---

## rv_lcd — pantalla ST7735S con framebuffer en BRAM

**Problema en 2024:** la CPU enviaba cada byte por `XSpi_Transfer` (32 768
llamadas por cuadro) a 6.25 MHz. Además la intro se redibujaba pixel a pixel
en cada vuelta del loop.

**Solución:** el IP guarda **dos framebuffers de 128×128 RGB565 en BRAM**
(2 × 32 KB = 16 BRAM36). La CPU dibuja en DDR, copia el cuadro al buffer
*trasero* (1.6 ms) y escribe `PRESENT`. El IP intercambia los buffers y envía
por su cuenta los comandos de ventana y los 32 768 bytes por SPI, mientras la
CPU ya prepara el cuadro siguiente.

```mermaid
sequenceDiagram
  participant CPU
  participant IP as rv_lcd
  participant LCD as ST7735S
  CPU->>IP: escribe cuadro N en buffer trasero (0x8000..)
  CPU->>IP: PRESENT
  IP->>IP: intercambia buffers
  IP->>LCD: CASET, RASET, RAMWR + 32768 bytes (10.5 ms a 25 MHz)
  CPU->>IP: escribe cuadro N+1 (en paralelo)
  IP-->>CPU: IRQ FRAME_DONE
```

| Offset | Registro | Bits |
|---|---|---|
| `0x00` | CTRL (RW) | `[0]` LCD_RST_N, `[1]` IRQ_EN, `[15:8]` SCK_HALF (SCK = 50 MHz / SCK_HALF) |
| `0x04` | STATUS (R / W1C) | `[0]` BUSY, `[1]` FRAME_BUSY, `[2]` PRESENT_PENDING, `[3]` FRAME_DONE (W1C), `[4]` FRONT_SEL, `[31:16]` cuadros enviados |
| `0x08` | CMD (W) | `[7:0]` byte, `[8]` D/C — envía un byte suelto (inicialización) |
| `0x0C` | PRESENT (W) | intercambia buffers y envía el cuadro |
| `0x10` | OFFSET (RW) | `[7:0]` X, `[15:8]` Y — desfase del panel en la GRAM (por defecto 2, 1) |
| `0x14` | ID (R) | `0x52564C43` ("RVLC") |
| `0x8000–0xFFFF` | FB (W) | palabra *i* = pixel 2*i* en `[15:0]`, pixel 2*i*+1 en `[31:16]` |

Detalles que vale la pena explicar en clases:

- **Sin pausas entre bytes:** mientras se transmite el byte *n*, la dirección
  de lectura de la BRAM ya apunta a la palabra del byte *n*+1, así el dato
  está listo justo cuando termina el byte actual.
- **Doble buffer** = nunca se envía un cuadro a medio dibujar (sin *tearing* de software).
- La velocidad del SPI es un **registro**: se puede cambiar en vivo (`lcd N` en la consola).
- La GRAM de la ST7735S es de 132×162; al arrancar el driver la pinta de negro
  para que no se vea basura fuera de los 128×128.

## rv_adc — escáner del ADC BH2715FV

**Problema en 2024:** el AXI Quad SPI corría con `C_SCK_RATIO=2` → **50 MHz**,
y la [hoja de datos](https://www.farnell.com/datasheets/2736374.pdf) del
BH2715FV dice 0.8–3.52 MHz. Las lecturas salían corridas (el joystick se
centraba en ~255 en vez de ~512) y cada lectura costaba dos transferencias
bloqueantes de la CPU, a veces desde una interrupción.

**Solución:** una máquina de estados que recorre los 8 canales sin ayuda de la
CPU a 3.125 MHz y deja los resultados en registros. Respeta el protocolo del
chip: el canal se pide en los bits `[5:3]` del byte de control y **vale para la
conversión siguiente** (pipeline), y la respuesta trae 4 ceros, 10 bits y 2 ceros.

| Offset | Registro |
|---|---|
| `0x00` CTRL | `[0]` ENABLE, `[15:8]` SCLK_HALF (16 → 3.125 MHz), `[23:16]` CS_GAP |
| `0x04` COUNT | tramas leídas |
| `0x08` MIC_P2P | `[9:0]` pico a pico del micrófono en ventanas de 512 muestras (~23 ms) |
| `0x0C` ID | `0x52564144` ("RVAD") |
| `0x20 + 4n` | RAW[n] último valor del canal n |
| `0x40 + 4n` | FILT[n] filtrado IIR (α = 1/8) |

Canales: 0 joystick X, 1 joystick Y, 2–4 acelerómetro X/Y/Z, 5 micrófono, 6–7 potenciómetros.

El **pico a pico del micrófono** se calcula en hardware: una sola muestra de
una señal alterna no dice nada del volumen (eso hacía el código de 2024).

## rv_audio — sintetizador estilo NES

**Problema en 2024:** `pwm_period <= CLK_FREQ / frequency_val` sintetizaba un
divisor combinacional de 32 bits: 272 niveles de lógica, 82 ns de ruta y
**WNS = −72 ns**. Funcionaba "de suerte".

**Solución:** osciladores DDS. La CPU escribe directamente el **incremento de fase**:

```
FREQ = f_Hz · 2^32 / 100 MHz ≈ 42.95 · f
```

y el hardware solo suma. Sin divisores, el diseño cumple timing.

- Voces 0–2: pulso con ciclo de trabajo de 8 bits, triángulo o sierra.
- Voz 3: ruido con un LFSR de 15 bits (modo largo y corto, como el APU de la NES).
- Mezcla: Σ(onda × volumen) × maestro, saturada a 8 bits.
- Salida PWM de 8 bits a 100 MHz / 256 = **390.6 kHz**: el transistor y la
  bobina del buzzer promedian la portadora y se escucha la mezcla.
- Modo **directo**: OR de los pulsos a amplitud completa, como un buzzer clásico.
- Entrada `mute` desde el VIO.

| Offset | Registro |
|---|---|
| `0x00` CTRL | `[0]` ENABLE, `[1]` DIRECT, `[15:8]` MASTER |
| `0x04` STATUS | `[0]` MUTE, `[15:8]` nivel de mezcla |
| `0x08` ID | `0x52564155` ("RVAU") |
| `0x10 + 0x10n` | FREQ[n] |
| `0x14 + 0x10n` | VOL[n] |
| `0x18 + 0x10n` | SHAPE[n]: `[7:0]` duty, `[9:8]` onda; voz 3: `[0]` modo corto |
| `0x1C + 0x10n` | RESET[n] reinicia la fase (ataque limpio) |

## rv_rgb — LED RGB

Tres PWM de 8 bits a 24.4 kHz. `0x00` COLOR (`0x00RRGGBB`), `0x04` ID.

---

## Testbenches

`hw/sim/run_sim.sh` compila y corre con xsim. Las escrituras y lecturas AXI
se hacen con los procedimientos de [`tb_axil_pkg.vhd`](../hw/sim/tb_axil_pkg.vhd)
(el equivalente a `Xil_Out32`/`Xil_In32`).

| Testbench | Verifica |
|---|---|
| `tb_rv_lcd` | Un modelo de la ST7735 captura cada byte con su D/C: comando suelto, cabecera CASET/RASET/RAMWR con offsets, los 32 768 bytes de dos cuadros (doble buffer) e IRQ |
| `tb_rv_adc` | Un modelo del BH2715FV escrito desde su hoja de datos: valores de los 8 canales, filtro IIR, SCLK dentro de 0.8–3.52 MHz, pico a pico del micrófono |
| `tb_rv_audio` | Periodo de 1 kHz, ciclo de trabajo del PWM, modo directo, mute, ruido |

## Depuración en la placa (AC5)

- **ILA** (nativo, 4096 muestras a 100 MHz): `probe0` nivel de mezcla de audio
  (verlo como *analog* en el visor de ondas), `probe1` pin del buzzer,
  `probe2` SPI de la pantalla `{dc, cs, mosi, sck}`, `probe3` SPI del ADC
  `{sdout, sdin, cs, sclk}`, `probe4` pico a pico del micrófono.
  Con el ILA se encontró que el ADC no respondía cuando la booster estaba mal
  conectada (SDOUT siempre en 1).
- **VIO**: `probe_out0` silencia el buzzer; `probe_in0/1` muestran en vivo el
  micrófono y el nivel de audio.
- **Diferencia:** el ILA *captura* una ventana de muestras alrededor de un
  disparo (osciloscopio lógico); el VIO *lee y escribe* señales lentamente en
  tiempo real (perillas y luces virtuales).

## Pines (XDC)

| Pmod | Señal | Pin |
|---|---|---|
| JC | ADC SCLK / CS / SDIN / SDOUT | T12 / U12 / Y14 / W14 |
| JC | LED rojo / verde / azul | W15 / T11 / T10 |
| JD | Buzzer | T14 |
| JD | Botón S1 / S2 / joystick | T15 / P14 / R14 |
| JD | INT OPT3001 / DRDY TMP006 | U15 / U14 |
| JD | I2C SCL / SDA | V17 / V18 |
| JE | LCD SCK / MOSI / CS / D/C / RST | V13 / J15 / W16 / V12 / H15 |

## Recursos y timing (xc7z010)

WNS **+1.283 ns**, WHS +0.013 ns, 0 rutas fallando.

| Bloque | LUT | FF | BRAM36 | DSP |
|---|---|---|---|---|
| rv_lcd | 193 | 222 | 16 | 0 |
| rv_audio | 664 | 550 | 0 | 1 |
| rv_adc | 205 | 249 | 0 | 0 |
| rv_rgb | 41 | 123 | 0 | 0 |
| ILA + VIO | 958 | 1690 | 3.5 | 0 |
| **Total** | **4132 (23 %)** | **5163 (15 %)** | **19.5 (33 %)** | 1 |
