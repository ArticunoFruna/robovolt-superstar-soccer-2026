/*
 * music.h - Catálogo de canciones (internas + archivos .MID de la SD) y
 *           secuenciador que avanza la canción cada 1 ms.
 */
#ifndef MUSIC_H
#define MUSIC_H

#include <stdint.h>

#define MUSIC_MAX_SONGS 32

void        music_init(void);             /* tablas, catálogo y tick de 1 ms */
int         music_count(void);
const char *music_name(int i);
int         music_is_sd(int i);
int         music_play(int i);            /* 0 si ok; lee la SD (no llamar en ISR) */
void        music_stop(void);
int         music_current(void);
uint32_t    music_position_ms(void);
uint32_t    music_length_ms(void);

/* volumen maestro (0..255), tempo en % (50..150) y modo directo del IP */
void music_set_master(uint8_t vol);
void music_set_tempo(int percent);
void music_set_direct(int on);
int  music_get_direct(void);

/* tick de 1 ms: secuenciador + sintetizador + efectos (lo llama el timer) */
void music_tick_1ms(void);

#endif
