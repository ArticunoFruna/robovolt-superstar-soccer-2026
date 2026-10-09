/*
 * sfx.h - Efectos de sonido del juego.
 *
 * Un efecto usa la voz tonal 2 y/o la voz de ruido 3 mientras suena; la
 * música sigue con las otras voces y las recupera al terminar.
 */
#ifndef SFX_H
#define SFX_H

typedef enum {
    SFX_BLIP,       /* moverse en un menú */
    SFX_SELECT,     /* aceptar */
    SFX_BACK,       /* volver */
    SFX_WHISTLE,    /* pitazo del árbitro */
    SFX_KICK,       /* patada al balón */
    SFX_GOAL,       /* gol: estadio + fanfarria */
    SFX_SAVE,       /* atajada */
    SFX_POST,       /* palo */
    SFX_MISS,       /* afuera */
    SFX_GAMEOVER,
    SFX_LOCK,       /* fija la potencia */
    SFX_COUNT
} SfxId;

void sfx_play(SfxId id);        /* desde el juego (se atiende en el tick) */
void sfx_tick_1ms(void);        /* desde la interrupción de audio */
int  sfx_active(void);          /* 1 mientras suena un efecto "grande" */

#endif
