# Robovolt Superstar Soccer Penalty Challenge Deluxe 2026

Juego de penales para la **Zybo Z7-10** + **BoosterPack MKII** del curso
IEE2463 *Sistemas Electrónicos Programables* (PUC). Es la versión 2026 del
Proyecto 2 del Grupo 11 (2024), rehecha desde cero con lo aprendido: IP
propios en VHDL, 60 FPS, sintetizador de música estilo NES que lee archivos
MIDI desde la SD y un simulador de PC para probar el juego sin placa.

<p align="center">
  <img src="docs/img/titulo.png" width="256" alt="Pantalla de título">
  <img src="docs/img/partida.gif" width="256" alt="Partida">
</p>

> Este repositorio está pensado como **ejemplo para clases**: cada carpeta
> tiene una responsabilidad clara, el código está comentado en español y los
> documentos de `docs/` explican el *por qué* de cada decisión.

| Documento | Contenido |
|---|---|
| [docs/hardware.md](docs/hardware.md) | IP propios, mapas de registros, block design, pines, testbenches, timing |
| [docs/software.md](docs/software.md) | Capas del software, máquina de estados, física del penal, audio MIDI, simulador |
| [docs/revision-2024.md](docs/revision-2024.md) | Errores del proyecto original de 2024 y cómo se resolvieron |

---

## Qué hay de nuevo respecto a 2024

| | 2024 | 2026 |
|---|---|---|
| Pantalla | AXI Quad SPI a 6.25 MHz, 1 byte por llamada, sin frame rate fijo | IP `rv_lcd`: doble framebuffer en BRAM, SPI por hardware a 25 MHz, **60 FPS** con 2.4 ms de CPU por cuadro |
| Audio | Buzzer de 1 voz cuadrada; divisor combinacional que rompía el timing (**WNS −72 ns**) | IP `rv_audio`: 3 voces + ruido estilo NES, mezcla por PWM a 390 kHz, música MIDI desde la SD |
| ADC | AXI Quad SPI a **50 MHz** (el BH2715FV admite máx. 3.52 MHz): lecturas corridas | IP `rv_adc`: escaneo automático a 3.125 MHz + envolvente del micrófono en hardware |
| Timing | No cumplía (−72 ns) | Cumple: **WNS +1.28 ns**, y usa menos LUTs (4132 vs 5688) |
| Periféricos | Joystick, botones, luz, temperatura (solo semilla), micrófono (1 muestra) | Todos: joystick, 3 botones, acelerómetro (chanfle), micrófono (presión del público), luz (día/noche), temperatura (clima), LED RGB, 2 potenciómetros |
| Proyecto | `.xpr` de 2020.1 en un `.rar` de 77 MB | Scripts Tcl que regeneran todo en Vivado/Vitis **2023.1** + git |

## El juego

- **Apuntar** con el joystick y patear con **S1**; un medidor oscilante fija la potencia
  (si es demasiado fuerte, la pelota se va por arriba).
- **Inclinar la placa** antes de patear le da chanfle al balón (acelerómetro).
- **Gritar al micrófono** mete presión: la mira tiembla y el público salta.
- **Tapar el sensor de luz** convierte el estadio en partido nocturno (OPT3001 por interrupción).
- El arquero adivina o "lee" el tiro según la dificultad. La atajada se decide
  con una **colisión por pixel** entre el balón y su sprite: lo que se ve es lo que pasa.
- Muerte súbita: los goles seguidos suman puntos (bonus por el ángulo). Ranking
  top 10 con iniciales estilo arcade, guardado en la SD.
- Música en loop (himno original a 4 voces + las melodías de 2024) y efectos de sonido.

**Controles:** joystick = mover / menús · S1 = aceptar / patear · S2 = volver ·
botón del joystick = pausa · POT1 = volumen (si está en modo POT en Opciones).

## Arquitectura

```mermaid
flowchart LR
  subgraph PS["Zynq PS (ARM Cortex-A9, C)"]
    GAME["game/<br/>estados, física, dibujo"]
    AUDIO["audio/<br/>MIDI, sintetizador, efectos"]
    HAL["platform/zynq<br/>drivers + HAL"]
    GAME --> HAL
    AUDIO --> HAL
  end
  subgraph PL["Lógica programable (VHDL)"]
    LCD["rv_lcd<br/>framebuffer BRAM + SPI 25 MHz"]
    ADC["rv_adc<br/>BH2715FV 3.125 MHz"]
    AU["rv_audio<br/>3 voces + ruido → PWM"]
    RGB["rv_rgb<br/>PWM LED"]
    XIP["AXI IIC, GPIO x2,<br/>Timer x2, ILA, VIO"]
  end
  HAL -- "AXI GP0" --> LCD & ADC & AU & RGB & XIP
  LCD --> PANT["ST7735S 128x128"]
  ADC --> AN["joystick · acelerómetro<br/>micrófono · potenciómetros"]
  AU --> BUZ["buzzer"]
  XIP --> I2C["OPT3001 · TMP006<br/>botones"]
```

![Block design](docs/img/block_design.png)

## Actividades del enunciado

| Actividad | Dónde se cumple |
|---|---|
| **AO1** pantalla + ≥3 periféricos + registros | Pantalla a 60 FPS; luz, temperatura, acelerómetro y micrófono. Registros: OPT3001 `0x01/0x02/0x03` y TMP006 `0x02` ([sensors.c](sw/app/src/platform/zynq/sensors.c)) |
| **AO2** ≥2 interrupciones de timer + luz/temperatura | `timer_audio` 1 kHz (secuenciador) y `timer_game` 60 Hz (juego); interrupciones del OPT3001 y del DRDY del TMP006 por `gpio_sensors` ([board.c](sw/app/src/platform/zynq/board.c)) |
| **AO3** IP propio + función con punteros + configuración por UART | 4 IP propios; drivers `RvXxx_Init(RvXxx *dev, base, const RvXxxConfig *cfg)`; consola UART (`musica N`, `lcd N`, `audio directo`, `luz B A`...) |
| **AC1** máquina de estados | Tabla de estados `{nombre, al_entrar, actualizar}` en [game.c](sw/app/src/game/game.c) |
| **AC2** estructuras, arreglos, punteros, funciones, macros | En todo el código (p. ej. `Match`, `Sprite`, `MidiEvent`, tablas de instrumentos) |
| **AC3** 2 periféricos más | Joystick, botones (3), LED RGB, potenciómetros |
| **AC4** boot | `build/BOOT.BIN` (FSBL + bitstream + app) generado por script |
| **AC5** ILA y VIO | ILA: SPI de pantalla y ADC, nivel de audio, micrófono. VIO: mute del buzzer y vúmetros en vivo |
| **AC6** música con el buzzer | Sintetizador MIDI de 4 voces |
| **AC7** SD | Canciones `.MID`, ranking y configuración |

## Cómo construirlo

Requisitos: Vivado + Vitis **2023.1** (classic), board files de la Zybo Z7-10
(`digilentinc.com:zybo-z7-10:part0:1.2`), Python 3 con Pillow (solo para
regenerar assets) y `gcc` para el simulador de PC.

```bash
source /tools/Xilinx/Vivado/2023.1/settings64.sh

# 1. Hardware (≈10 min): empaqueta los IP, crea el block design, sintetiza y exporta el XSA
vivado -mode batch -source hw/scripts/package_ips.tcl
vivado -mode batch -source hw/scripts/create_project.tcl
vivado -mode batch -source hw/scripts/build.tcl            # -> build/robovolt.xsa, reportes en build/reports

# 2. Software (≈1 min): plataforma + app + BOOT.BIN
xsct sw/scripts/create_vitis.tcl                           # -> build/BOOT.BIN, build/robovolt.elf

# 3a. Probar por JTAG (no toca la SD)
xsct sw/scripts/run_jtag.tcl
# 3b. O copiar build/BOOT.BIN y la carpeta sd/MUSIC a la SD y poner JP5 en "SD"
```

Después de editar el C basta con `xsct sw/scripts/build_app.tcl`. El workspace
de Vitis (`build/vitis`) usa *enlaces* a `sw/app/src`, así que también se puede
abrir en la GUI de Vitis y editar ahí.

**Simulaciones de los IP** (xsim, sin GUI):

```bash
hw/sim/run_sim.sh            # rv_lcd, rv_adc y rv_audio: todos deben decir PASA
```

**El juego en el PC** (mismo código C, sin placa):

```bash
cd sw/host
make tour       # un bot juega una partida -> out/tour.mp4 (con audio), capturas PNG
make music      # canciones internas -> out/song_XX.wav, tal como suenan con el IP de audio
make balance    # miles de penales simulados para ajustar la dificultad
```

**Regenerar assets** (gráficos y canciones → C):

```bash
python3 assets/tools/build_assets.py   # PNG/logo -> sw/app/src/gen/assets.c
python3 assets/tools/build_songs.py    # melodías -> sd/MUSIC/*.MID y gen/songs.c
```

## Consola UART (115200 8N1)

| Comando | Efecto |
|---|---|
| `ayuda` | Lista de comandos |
| `musica` / `musica N` | Lista las canciones / carga la N en el sintetizador |
| `vol N` / `vol pot` | Volumen fijo (0–100 %) o controlado por el POT1 |
| `tempo N` | Velocidad de la música (50–150 %) |
| `audio mezcla` / `audio directo` | Mezcla PWM de 4 voces o cuadrada a toda amplitud |
| `lcd N` | SPI de la pantalla a 50/N MHz **en vivo** (prueben `lcd 8` y miren los FPS) |
| `bgr 0/1`, `offset X Y` | Orden de color y encuadre del panel |
| `sensores` | ADC (joystick, acelerómetro, micrófono, potenciómetros), botones, luz, temperatura |
| `luz BAJO ALTO` | Umbrales del OPT3001 en lux (escribe sus registros 0x02 y 0x03) |
| `estado` | Estado del juego, FPS y tiempo de CPU por cuadro |
| `ranking`, `dificultad N`, `fps` | Ranking, dificultad, contador de FPS en pantalla |

## Rendimiento medido en la placa

| Medida | Valor |
|---|---|
| Cuadros por segundo | 60 (límite del timer del juego; la pantalla permite ~95) |
| Lógica del juego por cuadro | ~0.05 ms |
| Dibujo en DDR por cuadro | ~0.7–0.8 ms |
| Copia del framebuffer al IP (32 KB por AXI GP0) | 1.6 ms |
| Envío SPI de un cuadro (por hardware, en paralelo) | 10.5 ms a 25 MHz |
| Muestreo del ADC | ~22 kS/s por canal (8 canales en ronda) |

## Estructura

```
hw/
  ip/common/        esclavo AXI4-Lite genérico (protocolo separado de la lógica)
  ip/rv_*/hdl/      IP propios (VHDL)
  sim/              testbenches + run_sim.sh
  constraints/      XDC de la Zybo + booster
  scripts/          package_ips.tcl, create_project.tcl, build.tcl
sw/
  app/src/hal/      hal.h: la interfaz entre el juego y el hardware
  app/src/game/     estados, física, dibujo, entradas, ranking, consola
  app/src/gfx/      framebuffer, sprites, texto
  app/src/audio/    lector MIDI, sintetizador, efectos, reproductor
  app/src/platform/zynq/  drivers de los IP, sensores I2C, interrupciones, SD, main
  app/src/gen/      gráficos y canciones convertidos a C (generados)
  host/             simulador de PC (HAL falsa + bot)
  scripts/          create_vitis.tcl, build_app.tcl, run_jtag.tcl
assets/
  raw/              PNG del pack NES, escudo ACR, melodías 2024
  tools/            conversores a C (fuente pixel, logo de título, canciones)
sd/                 contenido para la tarjeta SD
docs/               documentación e imágenes
```

## Créditos y licencias

- Proyecto original (2024): Pablo Uribe y Diego Villena, Grupo 11. Versión 2026: Pablo Uribe,
  ayudante del curso, con asistencia de Claude (Anthropic).
- Sprites basados en el **NES Asset Pack Soccer** de
  [chasersgaming](https://chasersgaming.itch.io/asset-pack-football-soccer), en parte
  modificados. Si quieres usarlos en tu proyecto, compra el pack.
- Escudo de **RoboVolt United (ACR 2023)**.
- Melodías de 2024 en el formato de [robsoncouto/arduino-songs](https://github.com/robsoncouto/arduino-songs)
  (partituras de MuseScore citadas en `assets/raw/legacy_2024/melody.c`).
- Logo de título dibujado con la fuente **Rubik** (SIL OFL). Fuente pixel 5x7 propia.
- Secuencia de inicialización de la ST7735 tomada de la librería del Laboratorio 10 del curso.
