/*
 * sfx.c - Efectos de sonido como secuencias de "pasos".
 *
 * Cada paso dura 'ms' milisegundos e interpola linealmente frecuencia y
 * volumen. 'trill' agrega un trino (útil para el pito del árbitro).
 * Un efecto tiene dos pistas que suenan en paralelo: tonal (voz 2) y ruido
 * (voz 3; ahí 'f' es la frecuencia de avance del LFSR).
 */
#include "audio/sfx.h"

#include <stddef.h>

#include "audio/synth.h"
#include "hal/hal.h"

#define V_TONE  2
#define V_NOISE 3

typedef struct {
    uint16_t ms;
    uint32_t f0, f1;            /* Hz */
    uint8_t  v0, v1;            /* volumen 0..255 */
    uint8_t  duty;              /* tonal: ciclo de trabajo; ruido: 1 = modo corto */
    uint8_t  trill;             /* profundidad del trino en Hz/4 */
} Step;

typedef struct {
    const Step *tone;  uint8_t ntone;
    const Step *noise; uint8_t nnoise;
    uint8_t big;                /* baja la música mientras suena */
} Sfx;

#define N(a) (sizeof(a) / sizeof((a)[0]))

static const Step blip_t[]    = { { 35, 1760, 1760, 150, 0, 32, 0 } };
static const Step select_t[]  = { { 40, 1320, 1320, 160, 160, 64, 0 }, { 70, 1980, 1980, 170, 0, 64, 0 } };
static const Step back_t[]    = { { 90, 990, 520, 150, 0, 64, 0 } };
static const Step whistle_t[] = { { 320, 2950, 3050, 170, 170, 128, 30 }, { 70, 3000, 3000, 0, 0, 128, 0 },
                                  { 520, 2950, 3000, 180, 120, 128, 30 } };
static const Step kick_t[]    = { { 70, 180, 55, 220, 0, 128, 0 } };
static const Step kick_n[]    = { { 45, 22000, 9000, 230, 0, 0, 0 } };
static const Step goal_t[]    = { { 110, 1047, 1047, 190, 170, 64, 0 }, { 110, 1319, 1319, 190, 170, 64, 0 },
                                  { 110, 1568, 1568, 190, 170, 64, 0 }, { 600, 2093, 2093, 210, 0, 64, 12 } };
static const Step goal_n[]    = { { 350, 60000, 70000, 40, 190, 0, 0 }, { 1600, 70000, 50000, 190, 0, 0, 0 } };
static const Step save_t[]    = { { 280, 760, 240, 190, 0, 128, 0 } };
static const Step save_n[]    = { { 90, 9000, 4000, 160, 0, 0, 0 }, { 700, 30000, 20000, 60, 0, 0, 0 } };
static const Step post_t[]    = { { 15, 3100, 3100, 230, 230, 128, 0 }, { 420, 2650, 2500, 220, 0, 128, 40 } };
static const Step post_n[]    = { { 35, 40000, 30000, 200, 0, 1, 0 } };
static const Step miss_t[]    = { { 320, 440, 160, 170, 0, 128, 0 } };
static const Step miss_n[]    = { { 700, 6000, 4000, 110, 0, 0, 0 } };
static const Step over_t[]    = { { 160, 784, 784, 180, 150, 64, 0 }, { 160, 659, 659, 180, 150, 64, 0 },
                                  { 160, 523, 523, 180, 150, 64, 0 }, { 500, 262, 262, 200, 0, 128, 10 } };
static const Step lock_t[]    = { { 25, 2400, 2400, 170, 0, 32, 0 }, { 40, 3200, 3200, 160, 0, 32, 0 } };

static const Sfx table[SFX_COUNT] = {
    [SFX_BLIP]     = { blip_t, N(blip_t), NULL, 0, 0 },
    [SFX_SELECT]   = { select_t, N(select_t), NULL, 0, 0 },
    [SFX_BACK]     = { back_t, N(back_t), NULL, 0, 0 },
    [SFX_WHISTLE]  = { whistle_t, N(whistle_t), NULL, 0, 1 },
    [SFX_KICK]     = { kick_t, N(kick_t), kick_n, N(kick_n), 0 },
    [SFX_GOAL]     = { goal_t, N(goal_t), goal_n, N(goal_n), 1 },
    [SFX_SAVE]     = { save_t, N(save_t), save_n, N(save_n), 1 },
    [SFX_POST]     = { post_t, N(post_t), post_n, N(post_n), 1 },
    [SFX_MISS]     = { miss_t, N(miss_t), miss_n, N(miss_n), 1 },
    [SFX_GAMEOVER] = { over_t, N(over_t), NULL, 0, 1 },
    [SFX_LOCK]     = { lock_t, N(lock_t), NULL, 0, 0 },
};

typedef struct {
    const Step *steps;
    uint8_t n, idx;
    uint16_t t;                 /* ms dentro del paso */
    int voice;
} Track;

static Track tone  = { NULL, 0, 0, 0, V_TONE };
static Track noise = { NULL, 0, 0, 0, V_NOISE };
static volatile int pending = -1;
static volatile int big_active;
static uint32_t trill_t;

void sfx_play(SfxId id)
{
    if (id < SFX_COUNT)
        pending = id;
}

int sfx_active(void)
{
    return big_active;
}

static void track_start(Track *tr, const Step *s, uint8_t n)
{
    tr->steps = s;
    tr->n = n;
    tr->idx = 0;
    tr->t = 0;
    synth_reserve(tr->voice, s != NULL);
    if (s)
        hal_audio_restart(tr->voice);
}

/* avanza 1 ms; retorna 0 cuando la pista terminó */
static int track_step(Track *tr)
{
    if (!tr->steps)
        return 0;
    if (tr->idx >= tr->n) {
        hal_audio_voice(tr->voice, 0, 0, 128, WAVE_PULSE);
        tr->steps = NULL;
        synth_reserve(tr->voice, 0);
        return 0;
    }
    const Step *s = &tr->steps[tr->idx];
    int32_t k = ((int32_t)tr->t << 8) / s->ms;              /* 0..256 */
    uint32_t f = s->f0 + (uint32_t)(((int64_t)((int32_t)s->f1 - (int32_t)s->f0) * k) >> 8);
    uint8_t  v = (uint8_t)(s->v0 + ((((int)s->v1 - (int)s->v0) * k) >> 8));
    if (s->trill)                                            /* trino de ~28 Hz */
        f += ((trill_t / 18) & 1) ? s->trill * 4u : 0;
    hal_audio_voice(tr->voice, synth_hz_to_fw(f), v, s->duty, WAVE_PULSE);
    if (++tr->t >= s->ms) {
        tr->t = 0;
        tr->idx++;
    }
    return 1;
}

void sfx_tick_1ms(void)
{
    int id = pending;
    if (id >= 0) {
        pending = -1;
        const Sfx *s = &table[id];
        track_start(&tone, s->tone, s->ntone);
        if (s->noise || noise.steps)
            track_start(&noise, s->noise, s->nnoise);
        big_active = s->big;
    }
    trill_t++;
    int a = track_step(&tone);
    int b = track_step(&noise);
    if (!a && !b)
        big_active = 0;
}
