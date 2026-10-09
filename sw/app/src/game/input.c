/*
 * input.c - Procesamiento de entradas.
 *
 * Calibración automática: durante los primeros cuadros se promedia el centro
 * del joystick y la posición del acelerómetro (se asume la placa quieta).
 * El micrófono sigue el ruido de fondo de la sala con un mínimo que sube lento.
 */
#include "game/input.h"

#include <string.h>

#define CAL_FRAMES   24          /* ~0.4 s a 60 Hz */
#define JOY_RANGE    420.0f      /* cuentas de ADC para llegar al tope */
#define JOY_DEAD     0.14f
#define TILT_RANGE   95.0f       /* ~0.45 g (205 cuentas por g a 3.3 V) */
#define REPEAT_FIRST 16
#define REPEAT_NEXT  6

static float clampf(float v, float lo, float hi)
{
    return v < lo ? lo : (v > hi ? hi : v);
}

static float deadzone(float v, float dz)
{
    if (v > dz)  return (v - dz) / (1.0f - dz);
    if (v < -dz) return (v + dz) / (1.0f - dz);
    return 0.0f;
}

void input_init(InputState *st)
{
    memset(st, 0, sizeof(*st));
    st->joy_cx = st->joy_cy = 512.0f;
    st->acc_x0 = 512.0f;
    st->mic_base = 20.0f;
}

void input_recalibrate(InputState *st)
{
    st->samples = 0;
}

/* auto-repetición: un pulso al inclinar, luego cada REPEAT_NEXT cuadros */
static int8_t nav_axis(float v, int *rep)
{
    if (v > -0.5f && v < 0.5f) {
        *rep = 0;
        return 0;
    }
    int8_t dir = v > 0 ? 1 : -1;
    int fire = (*rep == 0) || (*rep >= REPEAT_FIRST && (*rep - REPEAT_FIRST) % REPEAT_NEXT == 0);
    (*rep)++;
    return fire ? dir : 0;
}

void input_update(Input *in, InputState *st, const RawInput *raw)
{
    /* calibración inicial (promedio móvil de los primeros cuadros) */
    if (st->samples < CAL_FRAMES) {
        float k = 1.0f / (float)(st->samples + 1);
        st->joy_cx += (raw->adc[0] - st->joy_cx) * k;
        st->joy_cy += (raw->adc[1] - st->joy_cy) * k;
        st->acc_x0 += (raw->adc[2] - st->acc_x0) * k;
        st->samples++;
    }

    in->jx = deadzone(clampf((raw->adc[0] - st->joy_cx) / JOY_RANGE, -1, 1), JOY_DEAD);
    in->jy = deadzone(clampf((raw->adc[1] - st->joy_cy) / JOY_RANGE, -1, 1), JOY_DEAD);
    if (st->invert_y)
        in->jy = -in->jy;

    in->tilt = clampf((raw->adc[2] - st->acc_x0) / TILT_RANGE, -1, 1);
    if (st->invert_tilt)
        in->tilt = -in->tilt;

    /* micrófono: el piso sigue el ruido de la sala, la señal es lo que sobra */
    float p2p = raw->mic_p2p;
    if (p2p < st->mic_base)
        st->mic_base += (p2p - st->mic_base) * 0.2f;
    else
        st->mic_base += (p2p - st->mic_base) * 0.002f;
    float level = clampf((p2p - st->mic_base - 10.0f) / 260.0f, 0, 1);
    /* sube rápido y baja lento, como un vúmetro */
    st->mic_smooth += (level - st->mic_smooth) * (level > st->mic_smooth ? 0.5f : 0.05f);
    in->mic = st->mic_smooth;
    in->mic_raw = raw->mic_p2p;

    /* en la tarjeta adaptadora los potenciómetros crecen de derecha a izquierda */
    in->pot1 = 1.0f - raw->adc[6] / 1023.0f;
    in->pot2 = 1.0f - raw->adc[7] / 1023.0f;

    /* botones: el muestreo cada 16 ms ya filtra el rebote; se detectan flancos */
    in->held = raw->buttons;
    in->pressed = raw->buttons & (uint8_t)~st->prev_buttons;
    st->prev_buttons = raw->buttons;

    in->nav_x = nav_axis(in->jx, &st->rep_x);
    in->nav_y = (int8_t)-nav_axis(in->jy, &st->rep_y);       /* arriba = -1 en menús */
}
