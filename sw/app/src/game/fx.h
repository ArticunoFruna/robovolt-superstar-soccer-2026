/*
 * fx.h - Efectos visuales: confeti, sacudida de cámara, destello y textos que
 * suben (puntos ganados).
 */
#ifndef FX_H
#define FX_H

#include <stdint.h>

#define FX_PARTICLES 72

typedef struct {
    float x, y, vx, vy;
    uint16_t color;
    uint8_t life;
} Particle;

typedef struct {
    Particle p[FX_PARTICLES];
    int shake;                 /* cuadros restantes de sacudida */
    int flash;                 /* cuadros restantes de destello */
    char pop[16];              /* texto flotante ("+150") */
    float pop_y;
    int pop_t;
} Fx;

void fx_clear(Fx *fx);
void fx_confetti(Fx *fx, uint32_t *rng, int n);
void fx_pop(Fx *fx, const char *text, float y);
void fx_update(Fx *fx);
void fx_draw(const Fx *fx);
void fx_apply_shake(const Fx *fx, uint32_t frame);   /* mueve el cuadro ya dibujado */

#endif
