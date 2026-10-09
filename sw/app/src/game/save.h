/*
 * save.h - Configuración y ranking guardados en la tarjeta SD.
 *   0:/RV_CFG.TXT   líneas "clave=valor"
 *   0:/RV_RANK.CSV  líneas "INI,PUNTOS,GOLES" (top 10)
 */
#ifndef SAVE_H
#define SAVE_H

#include <stdint.h>

typedef struct {
    int difficulty;     /* 0 fácil, 1 normal, 2 difícil */
    int audio_direct;   /* 1 = modo directo del IP de audio */
    int show_fps;
    int lcd_speed;      /* SCK_HALF del IP rv_lcd: 2 = 25 MHz */
    int invert_y;
    int invert_tilt;
    int song;           /* última canción elegida */
    int light_low;      /* umbrales del OPT3001 [lux] */
    int light_high;
    int volume;         /* -1 = potenciómetro 1; 0..100 = volumen fijo en % */
    int tempo;          /* tempo de la música en % (50..150) */
} Settings;

#define RANK_N 10

typedef struct {
    char     name[4];
    uint32_t points;
    uint16_t goals;
} RankEntry;

typedef struct {
    RankEntry e[RANK_N];
    int n;
} Ranking;

void settings_default(Settings *s);
int  settings_load(Settings *s);
int  settings_save(const Settings *s);

void ranking_default(Ranking *r);
int  ranking_load(Ranking *r);
int  ranking_save(const Ranking *r);
int  ranking_position(const Ranking *r, uint32_t points);   /* 0..9 o -1 */
int  ranking_insert(Ranking *r, const char *name, uint32_t points, uint16_t goals);

#endif
