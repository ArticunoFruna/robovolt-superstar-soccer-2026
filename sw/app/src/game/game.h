/*
 * game.h - Máquina de estados del juego (actividad AC1).
 *
 * Cada estado tiene tres funciones: al entrar, actualizar (60 veces por
 * segundo) y dibujar. La tabla 'states' en game.c las relaciona.
 */
#ifndef GAME_H
#define GAME_H

#include <stdint.h>

#include "game/fx.h"
#include "game/input.h"
#include "game/match.h"
#include "game/save.h"
#include "hal/hal.h"

#define GAME_HZ 60
#define DT      (1.0f / GAME_HZ)

typedef enum {
    ST_BOOT,        /* escudo del ACR */
    ST_TITLE,       /* pantalla de título */
    ST_MENU,        /* menú principal */
    ST_MUSIC,       /* elegir canción */
    ST_RANKING,     /* top 10 */
    ST_OPTIONS,     /* configuración */
    ST_READY,       /* el árbitro prepara el penal */
    ST_AIM,         /* apuntar con el joystick */
    ST_POWER,       /* medidor de potencia */
    ST_RUNUP,       /* carrera del pateador */
    ST_FLIGHT,      /* el balón vuela */
    ST_RESULT,      /* ¡GOL!, ¡ATAJADA!, ... */
    ST_GAMEOVER,
    ST_NAME,        /* iniciales para el ranking */
    ST_PAUSE,
    ST_COUNT
} StateId;

typedef struct Game {
    StateId  st;
    StateId  paused_from;
    uint32_t t;             /* cuadros dentro del estado actual */
    uint32_t frame;         /* cuadros desde el arranque */
    uint32_t rng;

    Input      in;
    InputState in_state;
    Sensors    sens;
    Settings   cfg;
    Ranking    rank;
    Match      m;
    Fx         fx;

    float night;            /* 0 = día, 1 = noche (transición suave) */
    int   crowd_hype;       /* cuadros de público saltando */
    int   menu_sel;
    int   menu_top;         /* scroll de listas */
    int   rank_new;         /* posición recién ingresada (-1 = ninguna) */
    char  initials[4];
    int   name_pos;

    /* volumen y tempo desde los potenciómetros */
    uint8_t volume;
    int     tempo;
    int     vol_overlay;

    char  toast[40];
    int   toast_t;

    uint32_t fps;           /* cuadros enviados en el último segundo */
    uint32_t us_update, us_draw, us_present;   /* tiempos por cuadro (promedio) */
} Game;

void game_init(Game *g, uint32_t seed);
void game_update(Game *g, const RawInput *raw);
void game_draw(Game *g);
void game_toast(Game *g, const char *msg);
void game_apply_settings(Game *g);
const char *game_state_name(StateId s);

/* dibujo (draw.c) */
void draw_state(Game *g);

#endif
