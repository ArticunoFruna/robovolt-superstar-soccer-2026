# Revisión del proyecto 2024 (Grupo 11)

El proyecto original cumplía las 10 actividades y su block design estaba
ordenado, pero tenía errores que vale la pena mostrar a los estudiantes: casi
todos "funcionaban de suerte". Estos fueron los hallazgos y cómo los resuelve
la versión 2026.

## Hardware

| # | Problema en 2024 | Evidencia | Solución 2026 |
|---|---|---|---|
| 1 | `pwm_period <= CLK_FREQ / frequency_val` en el IP del buzzer: **divisor combinacional** de 32 bits | Reporte de timing: **WNS −72.3 ns**, 94 rutas fallando, 272 niveles de lógica (82 ns) | La CPU calcula el incremento de fase; el IP solo suma (DDS). WNS +1.28 ns |
| 2 | `slv_reg3` asignado en dos procesos (en el `when others` del proceso de escritura) | Lectura del VHDL | Esclavo AXI genérico + registros de estado solo de lectura |
| 3 | ADC BH2715FV con SCLK de **50 MHz** (`C_SCK_RATIO=2`); el chip admite 0.8–3.52 MHz | `.xci` del Quad SPI + hoja de datos | IP `rv_adc` a 3.125 MHz, verificado con un modelo en simulación |
| 4 | XDC con un puerto inexistente (`BTN_JY`) | Critical warning `[Common 17-55]` | XDC solo con los pines usados |
| 5 | Proyecto entregado como `.rar` de 77 MB con todo lo generado | — | Scripts Tcl + git (el repositorio pesa ~1 MB de fuentes) |

**Moraleja:** un diseño que "anda" en la placa con timing negativo puede
fallar con otra temperatura, otra placa u otra síntesis. *Siempre* revisar el
reporte de timing.

## Software

| # | Problema en 2024 | Consecuencia | Solución 2026 |
|---|---|---|---|
| 1 | La melodía de Mii tiene 286 notas y el arreglo `melody[256]` | **Desborde de arreglo** (escribe 240 bytes fuera) con la canción por defecto | El MIDI se analiza a una lista con capacidad explícita y se valida |
| 2 | `GUI_INTRO()` dibuja 16 384 pixeles uno por uno, **en cada vuelta del loop** | ~1 s por redibujo; el botón casi no responde | Framebuffer + IP con DMA propio: un cuadro cuesta 2.4 ms de CPU |
| 3 | `button_pressed()` lee el nivel, sin flanco | Al entrar a apuntar con el botón aún apretado, se patea sin apuntar | `input.c` detecta flancos (`pressed`) y separa `held` |
| 4 | `"GOAL!"` se dibuja en la LCD y la línea siguiente lo tapa con el framebuffer | El texto casi no se ve; la barra de potencia parpadea | Todo se dibuja en el framebuffer |
| 5 | El ISR del sonido lee el potenciómetro por SPI (el mismo SPI que el programa principal), espera con `delay_ms` y usa `xil_printf` | Lecturas corruptas cuando coinciden; ISR lento | El ISR solo hace aritmética entera y escribe registros del IP; el ADC lo escanea el hardware |
| 6 | Nombres de más de 10 caracteres se cortaban al reescribir el ranking (`strncpy` de `"Jugador: NOMBRE"`) | Ranking con nombres truncados | CSV `INI,PUNTOS,GOLES` |
| 7 | Una sola muestra del micrófono para "medir ruido" | Es prácticamente un número aleatorio | Pico a pico por ventana, calculado en hardware |
| 8 | Semilla aleatoria = temperatura en °C enteros | Pocas semillas: el arquero repite secuencias | Contador del timer + micrófono + contador del ADC |
| 9 | Configuración del TMP006 escrita en tres transacciones I2C separadas | **Nunca se aplicaba** | Una transacción `[0x02, 0x75, 0x00]` + interrupción DRDY |
| 10 | Volumen = ciclo de trabajo 0–100 % | Sobre 50 % el buzzer suena *menos* (y al 100 % es continua) | Mezcla con PWM a 390 kHz: el nivel es la amplitud |
| 11 | ~25 variables globales, `extern` cruzados entre archivos, prototipos `f()` | Difícil de mantener y de razonar | Estado en `Game`/`Match` pasados por puntero, módulos con interfaz `.h` |
| 12 | Librería LCD configurada como pantalla de 1.8" (`LCD_1IN8`) | Orden de color RGB en vez de BGR | `MADCTL = 0xC8` (BGR) para el panel de 1.44" |

## Qué se conservó

- La idea del juego (penales con muerte súbita), el homenaje a RoboVolt United
  y al pateador.
- Los sprites del NES Asset Pack y las 5 melodías (ahora como MIDI).
- El uso de ILA/VIO, la SD para el ranking y el arranque desde la SD.
- La secuencia de inicialización de la ST7735 del Laboratorio 10.
