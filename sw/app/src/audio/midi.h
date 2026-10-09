/*
 * midi.h - Lector de archivos MIDI estándar (SMF formato 0 y 1).
 *
 * Convierte el archivo en una lista de eventos ordenados por tiempo en
 * microsegundos, lista para que el secuenciador la recorra cada 1 ms.
 */
#ifndef MIDI_H
#define MIDI_H

#include <stdint.h>

typedef enum {
    EV_NOTE_OFF = 0,    /* a = nota, b = velocidad */
    EV_NOTE_ON,         /* a = nota, b = velocidad (> 0) */
    EV_CC,              /* a = controlador, b = valor */
    EV_PROGRAM,         /* a = programa (instrumento GM) */
    EV_BEND,            /* a | b << 7 = pitch bend (8192 = centro) */
} MidiEvType;

typedef struct {
    uint32_t t_us;      /* tiempo absoluto desde el inicio */
    uint8_t  type;      /* MidiEvType */
    uint8_t  ch;        /* canal 0..15 (9 = percusión) */
    uint8_t  a, b;
} MidiEvent;

typedef struct {
    MidiEvent *ev;      /* arreglo de salida (lo entrega quien llama) */
    uint32_t   max;     /* capacidad de ev */
    uint32_t   n;       /* eventos leídos */
    uint32_t   length_us;
    char       title[40];
} Song;

/* Códigos de retorno */
#define MIDI_OK          0
#define MIDI_ERR_HEADER -1
#define MIDI_ERR_FORMAT -2
#define MIDI_ERR_TRUNC  -3
#define MIDI_ERR_FULL   -4

int midi_parse(const uint8_t *data, uint32_t len, Song *song);
const char *midi_strerror(int err);

#endif
