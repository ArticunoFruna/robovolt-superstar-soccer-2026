/*
 * synth.h - Asigna los eventos MIDI a las 4 voces del IP rv_audio.
 *
 * Voces 0..2: tonales (pulso). Voz 3: ruido (percusión, canal MIDI 10).
 * Cada voz tiene una envolvente ADSR por software que se actualiza cada 1 ms
 * desde la interrupción del timer de audio (solo aritmética entera).
 */
#ifndef SYNTH_H
#define SYNTH_H

#include <stdint.h>
#include "audio/midi.h"

void synth_init(void);                     /* tablas de frecuencia (usa float) */
void synth_reset(void);                    /* silencia todo y reinicia canales */
void synth_event(const MidiEvent *e);      /* evento MIDI de la canción */
void synth_tick_1ms(void);                 /* envolventes, vibrato y registros */

/* Las voces reservadas por un efecto de sonido no las usa la música */
void synth_reserve(int voice, int reserved);

/* Atenúa la música a la mitad mientras suena un efecto grande */
void synth_set_duck(int on);

/* Incremento de fase del IP para una frecuencia en Hz (entero) */
uint32_t synth_hz_to_fw(uint32_t hz);

#endif
