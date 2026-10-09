/*
 * match.c - Física simple del penal e inteligencia del arquero.
 */
#include "game/match.h"

#include <math.h>
#include <string.h>

#include "game/layout.h"

#define PI 3.14159265f

static float clampf(float v, float lo, float hi)
{
    return v < lo ? lo : (v > hi ? hi : v);
}

/* ------------------------------------------------------------------ aleatorio */
uint32_t rng_next(uint32_t *s)          /* xorshift32 */
{
    uint32_t x = *s ? *s : 0x12345678u;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    return *s = x;
}

float rng_float(uint32_t *s)
{
    return (rng_next(s) >> 8) * (1.0f / 16777216.0f);
}

static float rng_sym(uint32_t *s)       /* -1..1 con forma de campana */
{
    return rng_float(s) + rng_float(s) - 1.0f;
}

/* ------------------------------------------------------------------ tanda */
void match_new_run(Match *m, int difficulty)
{
    memset(m, 0, sizeof(*m));
    m->difficulty = difficulty;
}

void match_new_round(Match *m)
{
    static const float base[3] = { 0.12f, 0.28f, 0.45f };
    m->round++;
    m->skill = clampf(base[m->difficulty % 3] + 0.06f * (float)(m->round - 1), 0, 0.92f);
    m->ax = SPOT_X;
    m->ay = 46;
    m->wx = m->wy = 0;
    m->meter = 0;
    m->meter_phase = 0;
    m->meter_speed = 2.0f * PI * clampf(0.85f + 0.08f * (float)(m->round - 1), 0.85f, 2.2f);
    m->power = 0;
    m->curve = 0;
    m->t = 0;
    m->outcome = OUT_NONE;
    m->corner = 0;
    m->gained = 0;
    m->ball_visible = 1;
}

/* ------------------------------------------------------------------ puntería */
void match_aim(Match *m, float jx, float jy, float pressure, float time_s, float dt)
{
    /* velocidad proporcional a cuánto se inclina el joystick (con curva) */
    const float speed = 70.0f;                     /* px/s a fondo */
    m->ax += jx * fabsf(jx) * speed * dt;
    m->ay -= jy * fabsf(jy) * speed * dt;
    m->ax = clampf(m->ax, 16, 112);
    m->ay = clampf(m->ay, 22, 61);

    /* temblor: suma de dos senos, amplitud según el ruido del público */
    float amp = 1.0f + 9.0f * pressure;
    m->wx = amp * (0.6f * sinf(time_s * 7.3f) + 0.4f * sinf(time_s * 12.9f + 1.0f));
    m->wy = amp * (0.6f * sinf(time_s * 6.1f + 2.0f) + 0.4f * sinf(time_s * 15.7f));
    m->k_sway = 3.0f * sinf(time_s * 2.4f);        /* el arquero se mueve en la línea */
}

void match_meter(Match *m, float dt)
{
    m->meter_phase += m->meter_speed * dt;
    m->meter = 0.5f - 0.5f * cosf(m->meter_phase);
}

void match_lock_power(Match *m)
{
    m->power = m->meter;
}

/* ------------------------------------------------------------------ arquero */
static void keeper_frame(const Sprite *s, int *l, int *r, int *b)
{
    /* caja de los pixeles opacos (se calcula una vez por sprite) */
    static const Sprite *cache_s[16];
    static int cache_v[16][3];
    for (int i = 0; i < 16; i++) {
        if (cache_s[i] == s) { *l = cache_v[i][0]; *r = cache_v[i][1]; *b = cache_v[i][2]; return; }
        if (!cache_s[i]) {
            int L = s->w, R = 0, B = 0;
            for (int y = 0; y < s->h; y++)
                for (int x = 0; x < s->w; x++)
                    if (s->px[y * s->w + x] != SPRITE_KEY) {
                        if (x < L) L = x;
                        if (x > R) R = x;
                        if (y > B) B = y;
                    }
            cache_s[i] = s;
            cache_v[i][0] = L; cache_v[i][1] = R; cache_v[i][2] = B;
            *l = L; *r = R; *b = B;
            return;
        }
    }
    *l = 0; *r = s->w - 1; *b = s->h - 1;
}

void match_keeper_pose(const Match *m, float t, float idle_time, KeeperPose *p)
{
    const Sprite *set = m->k_dir < 0 ? spr_keeper_west : spr_keeper_east;
    float cx, lift = 0;
    int frame;

    if (m->outcome == OUT_NONE && t <= 0) {
        /* antes de la patada: listo, con los brazos que suben y bajan */
        cx = SPOT_X + m->k_sway;
        frame = ((int)(idle_time * 2.5f)) & 1;
        set = spr_keeper_east;
    } else {
        float s = clampf((t - m->k_react) / m->k_dive, 0, 1);
        float e = 1.0f - (1.0f - s) * (1.0f - s);      /* sale rápido, frena al final */
        cx = m->k_x0 + (m->k_gx - m->k_x0) * e;
        if (m->k_dir == 0) {                           /* se queda al centro y salta */
            frame = 1;
            lift = (m->k_high ? 7.0f : 3.0f) * sinf(PI * s);
            set = spr_keeper_east;
        } else {
            frame = e < 0.02f ? 1 : e < 0.35f ? 2 : e < 0.7f ? 3 : 4;
            if (m->k_high)
                frame = frame > 3 ? 3 : frame;         /* estirada alta: en diagonal */
            lift = m->k_high ? 11.0f * sinf(PI * 0.5f * e) : 0.0f;
        }
    }
    const Sprite *spr = &set[frame];
    int l, r, b;
    keeper_frame(spr, &l, &r, &b);
    p->spr = spr;
    p->x = (int)lroundf(cx - (float)(l + r) * 0.5f);
    p->y = (int)lroundf(KEEPER_FOOT_Y - (float)b - lift);
}

/* ¿algún pixel del arquero está a menos de 'rad' del balón? */
static int keeper_touches(const KeeperPose *p, float bx, float by, float rad)
{
    int x0 = (int)floorf(bx - rad), x1 = (int)ceilf(bx + rad);
    int y0 = (int)floorf(by - rad), y1 = (int)ceilf(by + rad);
    for (int y = y0; y <= y1; y++)
        for (int x = x0; x <= x1; x++) {
            float dx = x - bx, dy = y - by;
            if (dx * dx + dy * dy > rad * rad)
                continue;
            int sx = x - p->x, sy = y - p->y;
            if (sx < 0 || sy < 0 || sx >= p->spr->w || sy >= p->spr->h)
                continue;
            if (p->spr->px[sy * p->spr->w + sx] != SPRITE_KEY)
                return 1;
        }
    return 0;
}

/* ------------------------------------------------------------------ patada */
void match_kick(Match *m, const KickContext *ctx, uint32_t *rng)
{
    float p = m->power;
    m->curve = clampf(ctx->tilt, -1, 1);

    /* punto final: mira + temblor + error (crece con la potencia) + chanfle */
    float err = 0.8f + 5.0f * p * p * p;
    m->sx = m->ax + m->wx + rng_sym(rng) * err + m->curve * 10.0f;
    m->sy = m->ay + m->wy + rng_sym(rng) * err;
    if (p > 0.82f)
        m->sy -= (p - 0.82f) / 0.18f * 16.0f;        /* demasiado fuerte: se eleva */
    if (p < 0.30f)
        m->sy += (0.30f - p) * 40.0f;                /* muy suave: va bajo */
    m->sy = clampf(m->sy, 8, 60);

    m->T = 0.80f - 0.45f * p;
    if (ctx->temp_c < 15.0f)
        m->T += 0.05f;                               /* frío: balón pesado */

    /* el arquero adivina o lee el tiro */
    float react_extra = ctx->temp_c > 28.0f ? 0.04f : 0.0f;   /* calor: más lento */
    m->k_x0 = SPOT_X + m->k_sway;
    if (rng_float(rng) < 0.08f + 0.50f * m->skill) {
        m->k_gx = m->sx + rng_sym(rng) * 6.0f;          /* lo leyó */
        m->k_high = m->sy < 47;
    } else {
        float r = rng_float(rng);
        int dir = r < 0.15f ? 0 : (r < 0.575f ? -1 : 1);
        m->k_gx = SPOT_X + (float)dir * (14.0f + 22.0f * rng_float(rng));
        m->k_high = rng_float(rng) < 0.4f;
    }
    m->k_gx = clampf(m->k_gx, SPOT_X - 36, SPOT_X + 36);
    m->k_dir = fabsf(m->k_gx - SPOT_X) < 7 ? 0 : (m->k_gx < SPOT_X ? -1 : 1);
    m->k_react = 0.16f + 0.18f * (1.0f - m->skill) + react_extra;
    m->k_dive = 0.50f - 0.14f * m->skill;

    /* resultado: se evalúa el instante de llegada */
    float bx = m->sx, by = m->sy;
    m->outcome = OUT_MISS;
    int in_frame = bx > POST_L0 - 2 && bx < POST_R0 + 6 && by > BAR_Y0 - 2;
    int on_post  = in_frame && ((bx >= POST_L0 - 2 && bx <= POST_L0 + 5) ||
                                (bx >= POST_R0 - 2 && bx <= POST_R0 + 5) ||
                                (by >= BAR_Y0 - 2 && by <= BAR_Y0 + 5));
    if (on_post) {
        m->outcome = OUT_POST;
    } else if (bx > MOUTH_X0 && bx < MOUTH_X1 && by > MOUTH_Y0 && by <= MOUTH_Y1) {
        KeeperPose kp;
        m->outcome = OUT_GOAL;                       /* provisorio para la pose */
        match_keeper_pose(m, m->T, 0, &kp);
        m->outcome = keeper_touches(&kp, bx, by, 3.0f) ? OUT_SAVE : OUT_GOAL;
    }

    m->corner = m->outcome == OUT_GOAL && fabsf(bx - SPOT_X) > 22 && by < 45;
    m->t = 0;
    m->ball_visible = 1;
}

/* ------------------------------------------------------------------ vuelo */
void match_ball(const Match *m, float t, float *x, float *y, float *gy, float *u_out)
{
    float u = clampf(t / m->T, 0, 1);
    /* "banana": sale hacia afuera y se cierra con el chanfle */
    *x = SPOT_X + (m->sx - SPOT_X) * u - m->curve * 7.0f * sinf(PI * u);
    *y = SPOT_Y + (m->sy - SPOT_Y) * u;
    *gy = SPOT_Y + (GOAL_LINE_Y - SPOT_Y) * u;        /* sombra sobre el pasto */
    if (u_out)
        *u_out = u;
}

void match_flight(Match *m, float dt)
{
    float prev = m->t;
    m->t += dt;
    if (m->t < m->T)
        return;

    if (prev < m->T) {
        /* recién llegó: velocidades según el resultado */
        m->bx = m->sx;
        m->by = m->sy;
        m->bh = GOAL_LINE_Y - m->sy;
        switch (m->outcome) {
        case OUT_GOAL:  m->vx = (m->sx - SPOT_X) * 0.4f; m->vy = -14; m->vh = 0; break;
        case OUT_SAVE:  m->vx = (m->sx < SPOT_X ? -1 : 1) * 38.0f; m->vy = 46; m->vh = 30; break;
        case OUT_POST:  m->vx = (m->sx < SPOT_X ? 1 : -1) * 30.0f; m->vy = 60; m->vh = 25; break;
        default:        m->vx = (m->sx - SPOT_X) * 2.2f; m->vy = (m->sy - SPOT_Y) * 2.2f; m->vh = 0; break;
        }
        return;
    }

    /* después de llegar: movimiento simple con gravedad sobre la "altura" */
    float since = m->t - m->T;
    switch (m->outcome) {
    case OUT_GOAL:
        if (since < 0.12f) {                         /* entra a la red */
            m->bx += m->vx * dt;
            m->by += m->vy * dt;
        } else if (m->by < GOAL_LINE_Y - 4) {        /* cae al pasto dentro del arco */
            m->vh -= 220 * dt;
            m->by -= m->vh * dt;
            if (m->by > GOAL_LINE_Y - 4) m->by = GOAL_LINE_Y - 4;
        }
        break;
    case OUT_MISS:
        m->bx += m->vx * dt;
        m->by += m->vy * dt;
        if (since > 0.5f)
            m->ball_visible = 0;
        break;
    default:                                         /* rebota hacia la cámara */
        m->bx += m->vx * dt;
        m->by += m->vy * dt;
        m->vx *= 0.985f;
        m->vy *= 0.97f;
        if (m->by > 132)                             /* salió por abajo de la pantalla */
            m->ball_visible = 0;
        break;
    }
}
