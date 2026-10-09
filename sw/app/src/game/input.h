/*
 * input.h - Convierte las lecturas crudas (ADC, botones) en entradas del juego:
 * joystick normalizado con zona muerta, inclinación de la placa, "presión"
 * del público (micrófono) y flancos de los botones.
 */
#ifndef INPUT_H
#define INPUT_H

#include <stdint.h>
#include "hal/hal.h"

typedef struct {
    float jx, jy;           /* joystick -1..1 (jy > 0 = arriba) */
    float tilt;             /* inclinación izquierda/derecha -1..1 */
    float mic;              /* presión del público 0..1 */
    uint16_t mic_raw;       /* pico a pico del micrófono */
    float pot1, pot2;       /* potenciómetros 0..1 */
    uint8_t held;           /* BTN_* mantenidos */
    uint8_t pressed;        /* BTN_* que se apretaron en este cuadro */
    int8_t nav_x, nav_y;    /* navegación de menús con auto-repetición (y > 0 = abajo) */
} Input;

typedef struct {
    float joy_cx, joy_cy;   /* centro del joystick */
    float acc_x0;           /* inclinación de referencia */
    float mic_base;         /* ruido de fondo del micrófono */
    float mic_smooth;
    int   samples;          /* cuadros usados para calibrar */
    uint8_t prev_buttons;
    int   rep_x, rep_y;     /* contadores de auto-repetición */
    int   invert_y, invert_tilt;
} InputState;

void input_init(InputState *st);
void input_recalibrate(InputState *st);
void input_update(Input *in, InputState *st, const RawInput *raw);

#endif
