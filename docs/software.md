# Software (Vitis 2023.1, standalone, C)

## Capas

```mermaid
flowchart TB
  subgraph COMUN["Código portable (corre en la Zybo y en el PC)"]
    GAME["game/<br/>game.c estados · match.c física/arquero<br/>draw.c dibujo · input.c entradas<br/>save.c SD · console.c UART · fx.c efectos"]
    GFX["gfx/<br/>framebuffer, sprites, texto UTF-8"]
    AUD["audio/<br/>midi.c · synth.c · sfx.c · music.c"]
    GEN["gen/<br/>assets.c · songs.c (generados)"]
  end
  HALH["hal/hal.h<br/>(la única puerta al hardware)"]
  ZYNQ["platform/zynq/<br/>board.c · rv_drivers.c · sensors.c · main.c"]
  HOST["sw/host/<br/>hal_host.c · main_host.c (bot)"]
  GAME --> GFX & AUD & HALH
  AUD --> HALH
  GFX --> GEN
  HALH --> ZYNQ
  HALH --> HOST
```

La regla: **nada en `game/`, `gfx/` ni `audio/` incluye un header de Xilinx.**
Todo pasa por [`hal.h`](../sw/app/src/hal/hal.h). Gracias a eso el mismo juego
compila en el PC (`sw/host`) y se puede probar con un bot, generar video y
escuchar la música sin la placa.

## Bucle principal (60 Hz)

[`main.c`](../sw/app/src/platform/zynq/main.c):

```c
for (;;) {
    while ((ticks = board_take_ticks()) == 0)   // espera el tick de 60 Hz (timer_game)
        console_poll(&game, &raw);              // mientras, atiende la UART
    while (ticks--) game_update(&game, &raw);   // lógica (si hubo atraso, se pone al día)
    game_draw(&game);                           // dibuja en DDR (~0.8 ms)
    hal_present(fb);                            // copia al IP rv_lcd (~1.6 ms) y PRESENT
}
```

El envío SPI (10.5 ms) ocurre en hardware mientras la CPU ya prepara el
siguiente cuadro. El comando `estado` de la consola muestra los tiempos medidos.

## Interrupciones

| Fuente | Frecuencia | Qué hace |
|---|---|---|
| `timer_audio` | 1 kHz | `music_tick_1ms()`: avanza la canción, envolventes, efectos. Solo aritmética entera. |
| `timer_game` | 60 Hz | Cuenta un tick para el bucle principal |
| `gpio_sensors` | al cambiar | INT del OPT3001 (cruzó un umbral de luz) o DRDY del TMP006 (temperatura lista). Solo levanta *flags*; las lecturas I2C se hacen en el bucle principal. |
| `rv_lcd` | por cuadro | Fin de envío: cuenta FPS |

Regla que se aplica: **las interrupciones no hacen I2C, SPI bloqueante ni
`printf`**. En 2024 la interrupción del sonido leía el potenciómetro por SPI
(compartido con el programa principal) y esperaba con `delay_ms`.

## Máquina de estados (AC1)

[`game.c`](../sw/app/src/game/game.c) define una tabla:

```c
static const StateDef states[ST_COUNT] = {
    [ST_TITLE]  = { "TITULO",   NULL,        title_update },
    [ST_READY]  = { "PREPARAR", ready_enter, ready_update },
    [ST_AIM]    = { "APUNTAR",  NULL,        aim_update },
    ...
};
static void go(Game *g, StateId next) { g->st = next; g->t = 0; if (states[next].enter) states[next].enter(g); }
```

```mermaid
stateDiagram-v2
  [*] --> BOOT
  BOOT --> TITULO
  TITULO --> MENU
  MENU --> MUSICA
  MENU --> RANKING
  MENU --> OPCIONES
  MENU --> PREPARAR: JUGAR
  PREPARAR --> APUNTAR: pitazo
  APUNTAR --> POTENCIA: S1
  APUNTAR --> PAUSA: botón joystick
  POTENCIA --> CARRERA: S1
  CARRERA --> VUELO: patada
  VUELO --> RESULTADO
  RESULTADO --> PREPARAR: gol
  RESULTADO --> FIN: atajada / palo / afuera
  FIN --> NOMBRE: entra al top 10
  FIN --> RANKING
  NOMBRE --> RANKING
```

Todo el estado vive en una estructura `Game` que se pasa por puntero; no hay
variables globales del juego (en 2024 había ~25).

## El penal ([`match.c`](../sw/app/src/game/match.c))

1. **Mira:** se mueve con velocidad proporcional al joystick (curva cuadrática
   para precisión). El micrófono agrega un temblor (suma de dos senos).
2. **Potencia:** medidor que oscila cada vez más rápido. Sobre 82 % la pelota
   sube (puede irse por arriba); bajo 30 % va rasante.
3. **Patada:** el punto final = mira + temblor + error (crece con la
   potencia³) + chanfle (inclinación de la placa). La trayectoria hace una
   "banana" con `sin(πu)`.
4. **Arquero:** con probabilidad `0.08 + 0.5·habilidad` "lee" el tiro; si no,
   adivina un lado. Reacción y duración de la estirada dependen de la habilidad,
   que sube penal a penal. El calor (TMP006 > 28 °C) lo hace más lento.
5. **Resultado:** se calcula al patear simulando la pose del arquero en el
   instante de llegada y revisando si **algún pixel de su sprite** toca el balón.
   La animación usa la misma función, así que siempre coincide con el resultado.

La dificultad se ajustó con `make balance` (4000 penales por caso):

| | 1er penal | 5° | 9° | tiros al costado (1er penal) |
|---|---|---|---|---|
| Fácil | 73 % gol | 62 % | 53 % | 87 % |
| Normal | 66 % | 56 % | 46 % | 75 % |
| Difícil | 58 % | 48 % | 39 % | 67 % |

## Audio: de un archivo MIDI al buzzer

```mermaid
flowchart LR
  SD[".MID en la SD<br/>o gen/songs.c"] --> P["midi.c<br/>SMF 0/1 → eventos<br/>ordenados en µs"]
  P --> SEQ["music.c<br/>secuenciador (ISR 1 kHz)"]
  SEQ --> SY["synth.c<br/>asignación de voces<br/>ADSR · vibrato"]
  FX["sfx.c<br/>efectos (voz 2 y ruido)"] --> HW
  SY --> HW["rv_audio<br/>4 voces → PWM 390 kHz"]
  HW --> B["buzzer"]
```

- **midi.c** lee formato 0 y 1, *running status*, mapa de tempo y convierte todo
  a microsegundos antes de tocar (el ISR solo compara tiempos).
- **synth.c** asigna 3 voces tonales; si hay más notas roba la más vieja pero
  **nunca la más aguda** (la melodía). El canal 10 (percusión) va a la voz de
  ruido con una envolvente por tipo de tambor. Las notas bajo Mi3 se suben una
  octava porque el buzzer (resonancia ~2 kHz) casi no las reproduce.
- **sfx.c**: efectos como pasos `{ms, f0→f1, v0→v1, duty, trino}`. Mientras
  suena un efecto, reserva la voz 2 o la de ruido y baja la música a la mitad.
- Agregar música: copiar archivos `.MID` a `MUSIC/` en la SD. Aparecen en el menú MÚSICA.

## Gráficos

- `assets/tools/build_assets.py` arma el estadio de día y de noche, recolorea
  los sprites con la camiseta del ACR, convierte el escudo y genera la fuente.
  Todo sale como arreglos RGB565 con `0xF81F` como color transparente.
- `title_logo.py` dibuja el logo estilo *International Superstar Soccer Deluxe*.
- La noche se mezcla por pixel (`gfx_blend_bg`) para una transición suave, y
  los sprites se oscurecen con `gfx_set_shade`.
- Texto UTF-8 con tildes, Ñ, ¡ y ¿ dibujados por el renderizador.

## Simulador de PC (`sw/host`)

`hal_host.c` implementa `hal.h` con:

- `hal_present` → guarda cuadros PPM (después `ffmpeg` arma el video).
- `hal_audio_*` → un **modelo bit a bit** del IP `rv_audio` (mismas fórmulas
  que el VHDL) que escribe un WAV de 48 kHz.
- La "SD" es la carpeta `sd/` del repositorio.

`main_host.c` tiene un bot que juega solo (apunta a puntos fijos, suelta la
potencia en un valor objetivo, simula gritos al micrófono y tapa el sensor de
luz a mitad de la partida).

## Drivers de los IP (estilo Xilinx, AO3)

```c
RvLcdConfig lcfg = { .sck_half = 2, .x_off = 2, .y_off = 1, .madctl = 0xC8 };
RvLcd_Init(&lcd, RV_LCD_BASE, &lcfg);          // instancia + configuración por puntero
RvAudioConfig acfg = { .master = 160, .direct = 0 };
RvAudio_Init(&audio, RV_AUDIO_BASE, &acfg);
RvAudio_Configure(&audio, &acfg);              // se reconfigura en vivo (UART / menú)
```

Cada `Init` verifica el registro `ID` del IP antes de usarlo. Así, si el
bitstream no corresponde, el programa lo dice por la UART en vez de colgarse.
