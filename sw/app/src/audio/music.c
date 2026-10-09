/*
 * music.c - Reproductor de canciones MIDI.
 *
 * Las canciones internas vienen en gen/songs.c (archivos .mid convertidos a
 * arreglos de C), así el juego tiene música aunque no haya SD. Las de la SD se
 * buscan en 0:/MUSIC (archivos .MID) al arrancar.
 *
 * Concurrencia: music_play() corre en el programa principal (lee la SD y
 * analiza el MIDI) y music_tick_1ms() en la interrupción del timer. Mientras se
 * carga una canción, 'playing' = 0 y la interrupción no toca los eventos.
 */
#include "audio/music.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "audio/midi.h"
#include "audio/sfx.h"
#include "audio/synth.h"
#include "gen/songs.h"
#include "hal/hal.h"

#define MAX_EVENTS   16384
#define MAX_FILE     (256 * 1024)
#define LOOP_GAP_US  800000          /* silencio antes de repetir la canción */

typedef struct {
    char name[40];
    int  builtin;                    /* índice en gen/songs.c o -1 si es de la SD */
    char path[64];
} Entry;

static Entry     catalog[MUSIC_MAX_SONGS];
static int       ncatalog;
static MidiEvent events[MAX_EVENTS];
static uint8_t   filebuf[MAX_FILE];
static Song      song = { events, MAX_EVENTS, 0, 0, "" };

static volatile int      playing;
static volatile int      current = -1;
static volatile uint32_t t_us;       /* posición en la canción */
static volatile uint32_t ev_idx;
static volatile uint32_t tempo_q8 = 256;   /* 256 = 100 % */
static volatile uint8_t  master = 160;
static volatile int      direct;
static uint8_t           hw_master = 0xFF;
static int               hw_direct = -1;

/* ------------------------------------------------------------------ catálogo */
static void add_entry(const char *name, int builtin, const char *path)
{
    if (ncatalog >= MUSIC_MAX_SONGS)
        return;
    Entry *e = &catalog[ncatalog++];
    snprintf(e->name, sizeof(e->name), "%s", name);
    e->builtin = builtin;
    snprintf(e->path, sizeof(e->path), "%s", path ? path : "");
}

static void pretty_name(const char *file, char *out, int n)
{
    /* "SONG_OF_STORMS.MID" -> "SONG OF STORMS" */
    int k = 0;
    for (const char *p = file; *p && *p != '.' && k < n - 1; p++)
        out[k++] = (*p == '_' || *p == '-') ? ' ' : *p;
    out[k] = 0;
}

void music_init(void)
{
    synth_init();
    ncatalog = 0;
    for (int i = 0; i < songs_builtin_count; i++)
        add_entry(songs_builtin[i].name, i, NULL);

    if (hal_fs_ok()) {
        static char names[MUSIC_MAX_SONGS][40];
        int n = hal_dir_list("0:/MUSIC", "MID", names, MUSIC_MAX_SONGS - ncatalog);
        for (int i = 0; i < n; i++) {
            char path[64], pretty[40];
            snprintf(path, sizeof(path), "0:/MUSIC/%s", names[i]);
            pretty_name(names[i], pretty, sizeof(pretty));
            add_entry(pretty, -1, path);
        }
        hal_log("Música: %d internas + %d en la SD\r\n", songs_builtin_count, n);
    } else {
        hal_log("Música: %d internas (sin SD)\r\n", songs_builtin_count);
    }
    hal_audio_set_tick(music_tick_1ms);
}

int music_count(void)            { return ncatalog; }
const char *music_name(int i)    { return (i >= 0 && i < ncatalog) ? catalog[i].name : ""; }
int music_is_sd(int i)           { return (i >= 0 && i < ncatalog) ? catalog[i].builtin < 0 : 0; }
int music_current(void)          { return current; }
uint32_t music_position_ms(void) { return t_us / 1000; }
uint32_t music_length_ms(void)   { return song.length_us / 1000; }

/* ------------------------------------------------------------------ control */
void music_stop(void)
{
    hal_irq_disable();
    playing = 0;
    synth_reset();
    hal_irq_enable();
}

int music_play(int i)
{
    if (i < 0 || i >= ncatalog)
        return -1;
    music_stop();

    const uint8_t *data;
    uint32_t len;
    Entry *e = &catalog[i];
    if (e->builtin >= 0) {
        data = songs_builtin[e->builtin].data;
        len = songs_builtin[e->builtin].len;
    } else {
        if (hal_file_read(e->path, filebuf, sizeof(filebuf), &len) != 0) {
            hal_log("No se pudo leer %s\r\n", e->path);
            return -2;
        }
        data = filebuf;
    }

    int rc = midi_parse(data, len, &song);
    if (rc != MIDI_OK || song.n == 0) {
        hal_log("MIDI %s: %s\r\n", e->name, midi_strerror(rc));
        return -3;
    }
    hal_log("Tocando \"%s\": %lu eventos, %lu s\r\n", e->name,
            (unsigned long)song.n, (unsigned long)(song.length_us / 1000000));

    hal_irq_disable();
    t_us = 0;
    ev_idx = 0;
    current = i;
    synth_reset();
    playing = 1;
    hal_irq_enable();
    return 0;
}

void music_set_master(uint8_t vol) { master = vol; }
void music_set_direct(int on)      { direct = on; }
int  music_get_direct(void)        { return direct; }

void music_set_tempo(int percent)
{
    if (percent < 50)  percent = 50;
    if (percent > 150) percent = 150;
    tempo_q8 = (uint32_t)percent * 256 / 100;
}

/* ------------------------------------------------------------------ tick (ISR) */
void music_tick_1ms(void)
{
    if (playing) {
        t_us += (1000u * tempo_q8) >> 8;
        while (ev_idx < song.n && song.ev[ev_idx].t_us <= t_us)
            synth_event(&song.ev[ev_idx++]);
        if (ev_idx >= song.n && t_us >= song.length_us + LOOP_GAP_US) {
            t_us = 0;                                   /* la canción se repite */
            ev_idx = 0;
            synth_reset();
        }
    }
    synth_tick_1ms();
    sfx_tick_1ms();

    /* durante los efectos grandes la música baja a la mitad (ducking) */
    synth_set_duck(sfx_active());
    if (master != hw_master || direct != hw_direct) {
        hal_audio_master(master, direct);
        hw_master = master;
        hw_direct = direct;
    }
}
