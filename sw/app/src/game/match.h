/*
 * match.h - Un penal: puntería, potencia, trayectoria del balón y arquero.
 *
 * El resultado se calcula al patear simulando la misma pose del arquero que
 * después se dibuja: si en el instante en que el balón llega al arco algún
 * pixel del sprite del arquero lo toca, es atajada. Lo que se ve es lo que pasa.
 */
#ifndef MATCH_H
#define MATCH_H

#include <stdint.h>
#include "gen/assets.h"

typedef enum { OUT_NONE, OUT_GOAL, OUT_SAVE, OUT_POST, OUT_MISS } Outcome;

typedef struct {
    const Sprite *spr;
    int x, y;                 /* esquina superior izquierda en pantalla */
} KeeperPose;

typedef struct {
    /* tanda */
    int      round;           /* número de penal (1, 2, ...) */
    int      goals;           /* goles seguidos */
    uint32_t points;
    int      difficulty;
    float    skill;           /* habilidad del arquero en este penal (0..1) */

    /* puntería y potencia */
    float ax, ay;             /* mira (sin temblor) */
    float wx, wy;             /* temblor por la presión del público */
    float meter, meter_phase, meter_speed;
    float power;              /* potencia fijada (0..1) */
    float curve;              /* chanfle fijado (-1..1) */

    /* tiro */
    float sx, sy;             /* punto final del balón */
    float T;                  /* duración del vuelo [s] */
    float t;                  /* tiempo desde la patada [s] */
    Outcome outcome;
    int   corner;             /* fue al ángulo */
    int   gained;             /* puntos de este penal */

    /* arquero */
    float k_x0;               /* posición al patear */
    float k_gx;               /* hacia dónde se tira */
    int   k_dir;              /* -1 izquierda, 0 se queda, +1 derecha */
    int   k_high;             /* salta alto */
    float k_react, k_dive;    /* reacción y duración de la estirada [s] */
    float k_sway;             /* balanceo antes de la patada */

    /* balón (pantalla) después de llegar al arco */
    float bx, by, bh;         /* posición y altura (para la sombra) */
    float vx, vy, vh;
    int   ball_visible;
} Match;

typedef struct {
    float tilt;               /* chanfle -1..1 */
    float pressure;           /* micrófono 0..1 */
    float temp_c;             /* temperatura ambiente */
} KickContext;

void match_new_run(Match *m, int difficulty);
void match_new_round(Match *m);
void match_aim(Match *m, float jx, float jy, float pressure, float time_s, float dt);
void match_meter(Match *m, float dt);
void match_lock_power(Match *m);
void match_kick(Match *m, const KickContext *ctx, uint32_t *rng);
void match_flight(Match *m, float dt);

/* posición del balón durante el vuelo (antes de llegar al arco) */
void match_ball(const Match *m, float t, float *x, float *y, float *ground_y, float *u);
void match_keeper_pose(const Match *m, float t, float idle_time, KeeperPose *p);

uint32_t rng_next(uint32_t *s);
float    rng_float(uint32_t *s);      /* 0..1 */

#endif
