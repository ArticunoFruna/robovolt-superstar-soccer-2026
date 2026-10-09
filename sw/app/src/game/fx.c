/*
 * fx.c - Partículas y efectos de pantalla.
 */
#include "game/fx.h"

#include <stdio.h>
#include <string.h>

#include "game/match.h"
#include "gfx/gfx.h"

void fx_clear(Fx *fx)
{
    memset(fx, 0, sizeof(*fx));
}

void fx_confetti(Fx *fx, uint32_t *rng, int n)
{
    static const uint16_t colors[] = { C_RED, C_NAVY, C_WHITE, C_YELLOW, C_BLUE };
    for (int i = 0; i < FX_PARTICLES && n > 0; i++) {
        Particle *p = &fx->p[i];
        if (p->life)
            continue;
        p->x = rng_float(rng) * SCR_W;
        p->y = -rng_float(rng) * 30.0f;
        p->vx = (rng_float(rng) - 0.5f) * 0.8f;
        p->vy = 0.4f + rng_float(rng) * 0.9f;
        p->color = colors[rng_next(rng) % 5];
        p->life = (uint8_t)(90 + rng_next(rng) % 60);
        n--;
    }
}

void fx_pop(Fx *fx, const char *text, float y)
{
    snprintf(fx->pop, sizeof(fx->pop), "%s", text);
    fx->pop_y = y;
    fx->pop_t = 70;
}

void fx_update(Fx *fx)
{
    for (int i = 0; i < FX_PARTICLES; i++) {
        Particle *p = &fx->p[i];
        if (!p->life)
            continue;
        p->x += p->vx;
        p->y += p->vy;
        p->vx *= 0.99f;
        p->vy += 0.012f;                       /* caen lento, como papel */
        p->life--;
    }
    if (fx->shake)
        fx->shake--;
    if (fx->flash)
        fx->flash--;
    if (fx->pop_t) {
        fx->pop_t--;
        fx->pop_y -= 0.35f;
    }
}

void fx_draw(const Fx *fx)
{
    for (int i = 0; i < FX_PARTICLES; i++) {
        const Particle *p = &fx->p[i];
        if (!p->life)
            continue;
        int x = (int)p->x, y = (int)p->y;
        gfx_pixel(x, y, p->color);
        if ((p->life >> 3) & 1)                /* papelitos que giran */
            gfx_pixel(x + 1, y, p->color);
        else
            gfx_pixel(x, y + 1, p->color);
    }
    if (fx->pop_t)
        gfx_text(SCR_W / 2, (int)fx->pop_y, fx->pop, C_YELLOW, 1, TXT_CENTER | TXT_OUTLINE | TXT_BOLD);
    if (fx->flash) {                           /* destello blanco que se apaga */
        for (int i = 0; i < SCR_W * SCR_H; i++)
            fb[i] = gfx_mix(fb[i], C_WHITE, fx->flash * 30);
    }
}

void fx_apply_shake(const Fx *fx, uint32_t frame)
{
    if (!fx->shake)
        return;
    int dy = ((frame >> 1) & 1) ? 2 : -2;
    int dx = ((frame >> 2) & 1) ? 1 : -1;
    if (dy > 0) {
        memmove(&fb[dy * SCR_W], fb, (size_t)(SCR_H - dy) * SCR_W * 2);
    } else {
        memmove(fb, &fb[-dy * SCR_W], (size_t)(SCR_H + dy) * SCR_W * 2);
    }
    for (int y = 0; y < SCR_H; y++) {
        uint16_t *row = &fb[y * SCR_W];
        if (dx > 0)
            memmove(row + dx, row, (size_t)(SCR_W - dx) * 2);
        else
            memmove(row, row - dx, (size_t)(SCR_W + dx) * 2);
    }
}
