/*
 * hal.h - Capa de abstracción de hardware (HAL) de RoboVolt 2026.
 *
 * El juego (game/, gfx/, audio/) solo conoce estas funciones. Hay dos
 * implementaciones:
 *   - platform/zynq/  : la Zybo Z7 real (IP propios, IIC, GPIO, timers, SD).
 *   - sw/host/        : el PC, para probar el juego sin placa (guarda los
 *                       cuadros como imágenes y el audio como WAV).
 */
#ifndef HAL_H
#define HAL_H

#include <stdint.h>

/* ---------------------------------------------------------------- tiempo */
uint32_t hal_millis(void);              /* ms desde el arranque */
uint32_t hal_micros(void);              /* µs (para medir rendimiento) */

/* ---------------------------------------------------------------- pantalla */
/* Envía un frame de 128x128 RGB565 a la pantalla. Si el IP todavía tiene un
 * frame pendiente, espera a que lo tome. Retorna los frames enviados. */
uint32_t hal_present(const uint16_t *fb);
void     hal_lcd_set_speed(int sck_half);   /* SCK = 50 MHz / sck_half */
int      hal_lcd_get_speed(void);
void     hal_lcd_set_bgr(int bgr);          /* orden de color del panel (MADCTL bit 3) */
void     hal_lcd_set_offset(int x, int y);  /* desfase del panel dentro de la GRAM */

/* ---------------------------------------------------------------- entradas */
#define BTN_A   0x01    /* botón S1 de la booster */
#define BTN_B   0x02    /* botón S2 */
#define BTN_J   0x04    /* botón del joystick */

typedef struct {
    uint16_t adc[8];    /* canales del ADC filtrados (0..1023):
                           0 joy X, 1 joy Y, 2 acc X, 3 acc Y, 4 acc Z,
                           5 micrófono, 6 pot 1, 7 pot 2 */
    uint16_t mic_p2p;   /* pico a pico del micrófono en la última ventana */
    uint8_t  buttons;   /* BTN_* presionados (ya invertidos: 1 = apretado) */
} RawInput;

void hal_read_raw(RawInput *raw);

/* ---------------------------------------------------------------- sensores I2C */
typedef struct {
    int dark;           /* 1 si el OPT3001 indica poca luz (interrupción) */
    int lux;            /* última lectura de luz [lux] */
    int temp_c10;       /* temperatura del TMP006 [0.1 °C] */
} Sensors;

void hal_sensors_poll(Sensors *s);      /* atiende flags de interrupción */
void hal_light_thresholds(int low_lux, int high_lux);

/* ---------------------------------------------------------------- audio */
#define AUDIO_VOICES 4  /* 0..2 tonales, 3 ruido */
#define WAVE_PULSE    0
#define WAVE_TRIANGLE 1
#define WAVE_SAW      2

void hal_audio_voice(int v, uint32_t freq_word, uint8_t vol, uint8_t duty, uint8_t wave);
void hal_audio_restart(int v);          /* reinicia la fase (ataque limpio) */
void hal_audio_master(uint8_t master, int direct);

/* Llama a la función cada 1 ms (interrupción del timer de audio) */
void hal_audio_set_tick(void (*tick)(void));

/* ---------------------------------------------------------------- LED RGB */
void hal_rgb(uint8_t r, uint8_t g, uint8_t b);

/* ---------------------------------------------------------------- tarjeta SD */
int hal_fs_ok(void);
int hal_file_read(const char *path, void *buf, uint32_t max, uint32_t *len);
int hal_file_write(const char *path, const void *buf, uint32_t len);
/* Lista archivos de 'dir' con extensión 'ext' (sin punto, mayúsc./minúsc.) */
int hal_dir_list(const char *dir, const char *ext, char names[][40], int max);

/* ---------------------------------------------------------------- consola UART */
int  hal_uart_getc(void);               /* -1 si no hay carácter */
void hal_log(const char *fmt, ...);

/* ---------------------------------------------------------------- secciones críticas */
void hal_irq_disable(void);
void hal_irq_enable(void);

#endif
