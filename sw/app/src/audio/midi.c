/*
 * midi.c - Lector de SMF (Standard MIDI File).
 *
 * Pasos:
 *  1. Se recorren todas las pistas guardando cada evento con su tiempo en
 *     "ticks" absolutos (temporalmente en el campo t_us).
 *  2. Se ordenan todos los eventos por tick (a igual tick, primero los
 *     note-off para no cortar notas repetidas).
 *  3. Con el mapa de tempo (meta-evento 0x51) se convierten ticks a µs.
 */
#include "audio/midi.h"

#include <stdlib.h>
#include <string.h>

#define MAX_TEMPOS 256

typedef struct {
    uint32_t tick;
    uint32_t us_per_qn;
} Tempo;

typedef struct {
    const uint8_t *p, *end;
    int err;
} Reader;

static Tempo    tempos[MAX_TEMPOS];
static int      ntempos;
static uint32_t seq_counter;            /* desempate estable al ordenar */
static uint32_t *seq_of;                /* orden de inserción por evento */

/* ------------------------------------------------------------------ lectura */
static uint32_t rd_u8(Reader *r)
{
    if (r->p >= r->end) { r->err = MIDI_ERR_TRUNC; return 0; }
    return *r->p++;
}

static uint32_t rd_be(Reader *r, int bytes)
{
    uint32_t v = 0;
    while (bytes--)
        v = (v << 8) | rd_u8(r);
    return v;
}

static uint32_t rd_vlq(Reader *r)       /* cantidad de largo variable */
{
    uint32_t v = 0;
    for (int i = 0; i < 4; i++) {
        uint32_t b = rd_u8(r);
        v = (v << 7) | (b & 0x7F);
        if (!(b & 0x80))
            return v;
    }
    r->err = MIDI_ERR_FORMAT;
    return v;
}

static int push(Song *s, uint32_t tick, uint8_t type, uint8_t ch, uint8_t a, uint8_t b)
{
    if (s->n >= s->max)
        return MIDI_ERR_FULL;
    MidiEvent *e = &s->ev[s->n];
    e->t_us = tick;
    e->type = type;
    e->ch = ch;
    e->a = a;
    e->b = b;
    seq_of[s->n] = seq_counter++;
    s->n++;
    return MIDI_OK;
}

/* ------------------------------------------------------------------ pista */
static int parse_track(Reader *r, Song *s, int first_track)
{
    uint32_t tick = 0;
    uint8_t status = 0;

    while (r->p < r->end && !r->err) {
        tick += rd_vlq(r);
        uint8_t b = (uint8_t)rd_u8(r);

        if (b == 0xFF) {                                /* meta-evento */
            uint8_t type = (uint8_t)rd_u8(r);
            uint32_t len = rd_vlq(r);
            if ((uint32_t)(r->end - r->p) < len)
                return MIDI_ERR_TRUNC;
            if (type == 0x51 && len == 3 && ntempos < MAX_TEMPOS) {
                tempos[ntempos].tick = tick;
                tempos[ntempos].us_per_qn = ((uint32_t)r->p[0] << 16) | (r->p[1] << 8) | r->p[2];
                ntempos++;
            } else if (type == 0x03 && first_track && s->title[0] == 0) {
                uint32_t n = len < sizeof(s->title) - 1 ? len : sizeof(s->title) - 1;
                memcpy(s->title, r->p, n);
                s->title[n] = 0;
            } else if (type == 0x2F) {
                r->p += len;
                return MIDI_OK;                         /* fin de pista */
            }
            r->p += len;
            continue;
        }
        if (b == 0xF0 || b == 0xF7) {                   /* sysex: se ignora */
            uint32_t len = rd_vlq(r);
            if ((uint32_t)(r->end - r->p) < len)
                return MIDI_ERR_TRUNC;
            r->p += len;
            continue;
        }

        uint8_t d1;
        if (b & 0x80) {                                 /* nuevo estado */
            status = b;
            d1 = (uint8_t)rd_u8(r);
        } else {                                        /* running status */
            if (!status)
                return MIDI_ERR_FORMAT;
            d1 = b;
        }
        uint8_t ch = status & 0x0F;
        int rc = MIDI_OK;
        switch (status & 0xF0) {
        case 0x80: rd_u8(r); rc = push(s, tick, EV_NOTE_OFF, ch, d1, 0); break;
        case 0x90: {
            uint8_t vel = (uint8_t)rd_u8(r);
            rc = push(s, tick, vel ? EV_NOTE_ON : EV_NOTE_OFF, ch, d1, vel);
            break;
        }
        case 0xA0: rd_u8(r); break;                     /* aftertouch: no se usa */
        case 0xB0: rc = push(s, tick, EV_CC, ch, d1, (uint8_t)rd_u8(r)); break;
        case 0xC0: rc = push(s, tick, EV_PROGRAM, ch, d1, 0); break;
        case 0xD0: break;                               /* presión de canal */
        case 0xE0: rc = push(s, tick, EV_BEND, ch, d1, (uint8_t)rd_u8(r)); break;
        default:   return MIDI_ERR_FORMAT;
        }
        if (rc != MIDI_OK)
            return rc;
    }
    return r->err ? r->err : MIDI_OK;
}

/* ------------------------------------------------------------------ orden */
static MidiEvent *sort_base;

static int ev_cmp(const void *pa, const void *pb)
{
    const MidiEvent *a = pa, *b = pb;
    if (a->t_us != b->t_us)
        return a->t_us < b->t_us ? -1 : 1;
    if (a->type != b->type) {                           /* note-off primero */
        if (a->type == EV_NOTE_OFF) return -1;
        if (b->type == EV_NOTE_OFF) return 1;
    }
    uint32_t sa = seq_of[a - sort_base], sb = seq_of[b - sort_base];
    return sa < sb ? -1 : (sa > sb ? 1 : 0);
}

static int tempo_cmp(const void *pa, const void *pb)
{
    const Tempo *a = pa, *b = pb;
    return a->tick < b->tick ? -1 : (a->tick > b->tick ? 1 : 0);
}

/* Para que qsort no pierda la relación evento <-> seq_of, se ordena un
 * arreglo de índices y luego se permutan los eventos. */
static uint32_t *perm;

static int idx_cmp(const void *pa, const void *pb)
{
    uint32_t ia = *(const uint32_t *)pa, ib = *(const uint32_t *)pb;
    return ev_cmp(&sort_base[ia], &sort_base[ib]);
}

/* ------------------------------------------------------------------ API */
int midi_parse(const uint8_t *data, uint32_t len, Song *s)
{
    Reader r = { data, data + len, 0 };
    s->n = 0;
    s->length_us = 0;
    s->title[0] = 0;
    ntempos = 0;
    seq_counter = 0;

    seq_of = malloc(s->max * sizeof(uint32_t));
    perm   = malloc(s->max * sizeof(uint32_t));
    if (!seq_of || !perm) {
        free(seq_of);
        free(perm);
        return MIDI_ERR_FULL;
    }

    int rc = MIDI_OK;
    if (rd_be(&r, 4) != 0x4D546864 /* "MThd" */ || rd_be(&r, 4) < 6) {
        rc = MIDI_ERR_HEADER;
        goto done;
    }
    uint32_t format = rd_be(&r, 2), ntracks = rd_be(&r, 2), division = rd_be(&r, 2);
    if (r.err || format > 1 || (division & 0x8000) || division == 0) {
        rc = MIDI_ERR_FORMAT;                          /* SMPTE o formato 2: no */
        goto done;
    }

    for (uint32_t t = 0; t < ntracks && r.p < r.end; t++) {
        uint32_t id = rd_be(&r, 4), tlen = rd_be(&r, 4);
        if (r.err || (uint32_t)(r.end - r.p) < tlen) {
            rc = MIDI_ERR_TRUNC;
            break;
        }
        if (id != 0x4D54726B /* "MTrk" */) {          /* bloque desconocido */
            r.p += tlen;
            continue;
        }
        Reader tr = { r.p, r.p + tlen, 0 };
        rc = parse_track(&tr, s, t == 0 || (format == 0));
        r.p += tlen;
        if (rc == MIDI_ERR_FULL)
            break;                                     /* se toca lo que alcanzó */
        if (rc != MIDI_OK && s->n == 0)
            goto done;
        rc = MIDI_OK;
    }

    /* 2. orden estable por tick */
    sort_base = s->ev;
    for (uint32_t i = 0; i < s->n; i++)
        perm[i] = i;
    qsort(perm, s->n, sizeof(uint32_t), idx_cmp);
    {
        MidiEvent *tmp = malloc(s->n * sizeof(MidiEvent) + 1);
        if (!tmp) { rc = MIDI_ERR_FULL; goto done; }
        for (uint32_t i = 0; i < s->n; i++)
            tmp[i] = s->ev[perm[i]];
        memcpy(s->ev, tmp, s->n * sizeof(MidiEvent));
        free(tmp);
    }

    /* 3. ticks -> microsegundos con el mapa de tempo (120 BPM por defecto) */
    qsort(tempos, ntempos, sizeof(Tempo), tempo_cmp);
    {
        uint64_t us = 0;
        uint32_t last_tick = 0, us_per_qn = 500000;
        int ti = 0;
        for (uint32_t i = 0; i < s->n; i++) {
            uint32_t tick = s->ev[i].t_us;
            while (ti < ntempos && tempos[ti].tick <= tick) {
                us += (uint64_t)(tempos[ti].tick - last_tick) * us_per_qn / division;
                last_tick = tempos[ti].tick;
                us_per_qn = tempos[ti].us_per_qn ? tempos[ti].us_per_qn : 500000;
                ti++;
            }
            s->ev[i].t_us = (uint32_t)(us + (uint64_t)(tick - last_tick) * us_per_qn / division);
        }
        s->length_us = s->n ? s->ev[s->n - 1].t_us : 0;
    }

done:
    free(seq_of);
    free(perm);
    seq_of = perm = 0;
    return rc;
}

const char *midi_strerror(int err)
{
    switch (err) {
    case MIDI_OK:         return "ok";
    case MIDI_ERR_HEADER: return "no es un archivo MIDI";
    case MIDI_ERR_FORMAT: return "formato MIDI no soportado";
    case MIDI_ERR_TRUNC:  return "archivo MIDI truncado";
    case MIDI_ERR_FULL:   return "demasiados eventos";
    default:              return "error desconocido";
    }
}
