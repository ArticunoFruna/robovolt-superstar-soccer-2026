/*
 * synth.c - Sintetizador de 3 voces + ruido para el buzzer.
 *
 * Decisiones pensadas para un buzzer (CEM-1203, resonancia ~2 kHz):
 *  - Las notas muy graves casi no se escuchan: se suben una octava.
 *  - Cada familia de instrumentos General MIDI tiene su ciclo de trabajo y su
 *    envolvente, para que melodía, bajo y acompañamiento se distingan.
 *  - Con más de 3 notas simultáneas se roba la voz más vieja, pero nunca la
 *    que lleva la nota más aguda (normalmente la melodía).
 */
#include "audio/synth.h"

#include <math.h>
#include <string.h>

#include "hal/hal.h"

#define TONAL      3
#define NOISE_V    3
#define ENV_MAX    65535u
#define LOW_NOTE   52           /* bajo E3 se transpone una octava arriba */

enum { ST_OFF, ST_ATTACK, ST_DECAY, ST_SUSTAIN, ST_RELEASE };

typedef struct {
    uint8_t  duty;              /* ciclo de trabajo del pulso (0..255) */
    uint16_t attack_ms, decay_ms, release_ms;
    uint8_t  sustain;           /* nivel 0..255 */
    uint8_t  gain;              /* volumen relativo de la familia */
} Instrument;

typedef struct {
    uint8_t  stage;
    uint8_t  ch, note, vel;
    uint8_t  reserved;          /* la usa un efecto de sonido */
    uint32_t env;               /* 0..ENV_MAX */
    uint32_t age_ms;
    uint32_t fw;                /* incremento de fase sin vibrato */
    const Instrument *ins;
    /* último valor escrito al hardware (evita escrituras AXI repetidas) */
    uint32_t hw_fw;
    uint8_t  hw_vol, hw_duty;
} Voice;

typedef struct {
    uint8_t volume, expression, program;
    int16_t bend;               /* -8192..8191 */
} Channel;

/* familias GM (programa / 8) -> instrumento */
static const Instrument instruments[] = {
    /* duty atk  dec  rel sus gain */
    { 64,   2, 180,  90, 150, 200 },   /* 0 piano       25 % */
    { 64,   2,  80,  60, 120, 190 },   /* 1 percusión cromática */
    { 128,  6,  60,  80, 220, 190 },   /* 2 órgano      50 % */
    { 64,   2, 220,  70, 110, 200 },   /* 3 guitarra */
    { 128,  2,  60,  50, 200, 210 },   /* 4 bajo */
    { 128, 40,  80, 160, 220, 170 },   /* 5 cuerdas */
    { 128, 30,  80, 160, 220, 170 },   /* 6 ensamble */
    { 32,  10,  60,  90, 210, 200 },   /* 7 bronces     12.5 % */
    { 32,  10,  60,  90, 210, 190 },   /* 8 lengüetas */
    { 64,  12,  60, 100, 210, 190 },   /* 9 vientos */
    { 64,   2,  40,  60, 230, 210 },   /* 10 lead sintetizador */
    { 128, 60, 100, 200, 200, 160 },   /* 11 pad */
    { 32,   2, 100,  80, 160, 180 },   /* 12 efectos */
    { 64,   2, 150,  70, 120, 190 },   /* 13 étnicos */
    { 128,  1,  80,  40,  60, 190 },   /* 14 percusivos */
    { 32,   1,  60,  40,  80, 160 },   /* 15 efectos de sonido */
};

static Voice    voices[AUDIO_VOICES];
static Channel  chans[16];
static uint32_t note_fw[128];          /* incremento de fase por nota MIDI */
static int32_t  bend_q16[129];         /* razón de frecuencia para pitch bend (Q16) */
static int16_t  vib_sin[64];           /* seno para el vibrato (Q15) */
static uint32_t vib_phase;
static int      duck;

/* ------------------------------------------------------------------ tablas */
uint32_t synth_hz_to_fw(uint32_t hz)
{
    /* fw = hz * 2^32 / 100 MHz = hz * 42.94967296  (Q16: 2814750) */
    return (uint32_t)(((uint64_t)hz * 2814750u) >> 16);
}

void synth_init(void)
{
    for (int n = 0; n < 128; n++) {
        double f = 440.0 * pow(2.0, (n - 69) / 12.0);
        note_fw[n] = (uint32_t)(f * 42.94967296 + 0.5);
    }
    /* pitch bend de ±2 semitonos en 129 pasos */
    for (int i = 0; i <= 128; i++)
        bend_q16[i] = (int32_t)(65536.0 * pow(2.0, ((i - 64) / 64.0) * 2.0 / 12.0));
    for (int i = 0; i < 64; i++)
        vib_sin[i] = (int16_t)(32767.0 * sin(2.0 * M_PI * i / 64.0));
    synth_reset();
}

void synth_reset(void)
{
    for (int v = 0; v < AUDIO_VOICES; v++) {
        uint8_t res = voices[v].reserved;
        memset(&voices[v], 0, sizeof(Voice));
        voices[v].reserved = res;
        voices[v].hw_vol = 0xFF;                 /* fuerza la primera escritura */
        if (!res)
            hal_audio_voice(v, 0, 0, 128, WAVE_PULSE);
    }
    for (int c = 0; c < 16; c++) {
        chans[c].volume = 100;
        chans[c].expression = 127;
        chans[c].program = 0;
        chans[c].bend = 0;
    }
}

void synth_set_duck(int on)
{
    duck = on;
}

void synth_reserve(int v, int reserved)
{
    if (v < 0 || v >= AUDIO_VOICES)
        return;
    voices[v].reserved = (uint8_t)reserved;
    if (reserved) {
        voices[v].stage = ST_OFF;
        voices[v].env = 0;
    } else {
        voices[v].hw_vol = 0xFF;                 /* la música vuelve a escribir */
    }
}

/* ------------------------------------------------------------------ voces */
static uint32_t voice_fw(const Voice *v)
{
    uint32_t fw = v->fw;
    int b = chans[v->ch].bend;
    if (b) {
        int idx = (b + 8192) >> 7;                /* 0..127 */
        fw = (uint32_t)(((uint64_t)fw * (uint32_t)bend_q16[idx]) >> 16);
    }
    return fw;
}

static int pick_voice(uint8_t note)
{
    int best = -1;
    /* 1. voz libre */
    for (int i = 0; i < TONAL; i++)
        if (!voices[i].reserved && voices[i].stage == ST_OFF)
            return i;
    /* 2. voz en release con menor nivel */
    uint32_t lowest = ENV_MAX + 1;
    for (int i = 0; i < TONAL; i++)
        if (!voices[i].reserved && voices[i].stage == ST_RELEASE && voices[i].env < lowest) {
            lowest = voices[i].env;
            best = i;
        }
    if (best >= 0)
        return best;
    /* 3. robar la más vieja, protegiendo la nota más aguda */
    int top = -1;
    for (int i = 0; i < TONAL; i++)
        if (!voices[i].reserved && (top < 0 || voices[i].note > voices[top].note))
            top = i;
    uint32_t oldest = 0;
    for (int i = 0; i < TONAL; i++) {
        if (voices[i].reserved || (i == top && note < voices[top].note))
            continue;
        if (best < 0 || voices[i].age_ms > oldest) {
            oldest = voices[i].age_ms;
            best = i;
        }
    }
    return best;
}

static void note_on(uint8_t ch, uint8_t note, uint8_t vel)
{
    if (ch == 9) {                                /* percusión -> voz de ruido */
        Voice *v = &voices[NOISE_V];
        if (v->reserved)
            return;
        static Instrument drum;
        uint32_t rate;
        if (note == 35 || note == 36) {           /* bombo */
            rate = 3000;  drum = (Instrument){ 0, 1, 70, 20, 0, 230 };
        } else if (note == 38 || note == 40 || note == 39) {  /* caja, aplauso */
            rate = 25000; drum = (Instrument){ 0, 1, 110, 30, 0, 200 };
        } else if (note == 42 || note == 44) {    /* hi-hat cerrado */
            rate = 120000; drum = (Instrument){ 0, 1, 35, 15, 0, 120 };
        } else if (note == 46 || note == 49 || note == 57 || note == 51) { /* abierto, platillos */
            rate = 90000; drum = (Instrument){ 0, 1, 300, 80, 0, 140 };
        } else {                                  /* toms y demás */
            rate = 9000;  drum = (Instrument){ 0, 1, 120, 40, 0, 190 };
        }
        v->ins = &drum;
        v->fw = synth_hz_to_fw(rate);
        v->ch = ch; v->note = note; v->vel = vel;
        v->stage = ST_ATTACK; v->env = 0; v->age_ms = 0;
        return;
    }

    uint8_t n = note;
    while (n < LOW_NOTE)
        n += 12;                                  /* el buzzer no da graves */
    int i = pick_voice(n);
    if (i < 0)
        return;
    Voice *v = &voices[i];
    int was_silent = (v->stage == ST_OFF);
    v->ins = &instruments[(chans[ch].program >> 3) & 15];
    v->ch = ch;
    v->note = note;                               /* nota original (para note-off) */
    v->vel = vel;
    v->fw = note_fw[n];
    v->stage = ST_ATTACK;
    v->env = was_silent ? 0 : v->env;             /* legato si estaba sonando */
    v->age_ms = 0;
    if (was_silent)
        hal_audio_restart(i);
}

static void note_off(uint8_t ch, uint8_t note)
{
    for (int i = 0; i < AUDIO_VOICES; i++) {
        Voice *v = &voices[i];
        if (!v->reserved && v->stage != ST_OFF && v->stage != ST_RELEASE &&
            v->ch == ch && v->note == note) {
            v->stage = ST_RELEASE;
            if (ch != 9)
                return;
        }
    }
}

static void all_off(uint8_t ch)
{
    for (int i = 0; i < AUDIO_VOICES; i++)
        if (!voices[i].reserved && voices[i].ch == ch && voices[i].stage != ST_OFF)
            voices[i].stage = ST_RELEASE;
}

void synth_event(const MidiEvent *e)
{
    Channel *c = &chans[e->ch & 15];
    switch (e->type) {
    case EV_NOTE_ON:  note_on(e->ch, e->a, e->b); break;
    case EV_NOTE_OFF: note_off(e->ch, e->a);      break;
    case EV_PROGRAM:  c->program = e->a;          break;
    case EV_BEND:     c->bend = (int16_t)((e->a | (e->b << 7)) - 8192); break;
    case EV_CC:
        if (e->a == 7)
            c->volume = e->b;
        else if (e->a == 11)
            c->expression = e->b;
        else if (e->a == 120 || e->a == 123)
            all_off(e->ch);
        else if (e->a == 121) {
            c->volume = 100; c->expression = 127; c->bend = 0;
        }
        break;
    default: break;
    }
}

/* ------------------------------------------------------------------ envolventes */
static void env_step(Voice *v)
{
    const Instrument *in = v->ins;
    uint32_t sus = (uint32_t)in->sustain * 257u;
    switch (v->stage) {
    case ST_ATTACK: {
        uint32_t inc = ENV_MAX / (in->attack_ms ? in->attack_ms : 1);
        if (v->env + inc >= ENV_MAX) { v->env = ENV_MAX; v->stage = ST_DECAY; }
        else v->env += inc;
        break;
    }
    case ST_DECAY: {
        uint32_t dec = (ENV_MAX - sus) / (in->decay_ms ? in->decay_ms : 1) + 1;
        if (v->env <= sus + dec) {
            v->env = sus;
            v->stage = sus ? ST_SUSTAIN : ST_OFF;
        } else {
            v->env -= dec;
        }
        break;
    }
    case ST_SUSTAIN:
        break;
    case ST_RELEASE: {
        uint32_t dec = ENV_MAX / (in->release_ms ? in->release_ms : 1) + 1;
        if (v->env <= dec) { v->env = 0; v->stage = ST_OFF; }
        else v->env -= dec;
        break;
    }
    default:
        v->env = 0;
        break;
    }
}

void synth_tick_1ms(void)
{
    vib_phase += 6 * 64;                          /* 6 Hz con tabla de 64 y paso de 1 ms */
    int16_t vib = vib_sin[(vib_phase / 1000) & 63];

    for (int i = 0; i < AUDIO_VOICES; i++) {
        Voice *v = &voices[i];
        if (v->reserved)
            continue;
        if (v->stage != ST_OFF) {
            env_step(v);
            v->age_ms++;
        }
        uint32_t vol = 0, fw = 0;
        uint8_t duty = 128;
        if (v->stage != ST_OFF && v->ins) {
            const Channel *c = &chans[v->ch];
            /* nivel = envolvente * velocidad * volumen * expresión * ganancia */
            uint32_t lvl = v->env >> 8;                                   /* 0..255 */
            lvl = lvl * v->vel / 127;
            lvl = lvl * c->volume / 127;
            lvl = lvl * c->expression / 127;
            vol = lvl * v->ins->gain / 255;
            if (duck)
                vol >>= 1;
            fw = voice_fw(v);
            duty = v->ins->duty;
            /* vibrato suave (~12 cents) en notas largas */
            if (i < TONAL && v->age_ms > 180) {
                int32_t d = (int32_t)((int64_t)fw * vib / (32767 * 140));
                fw = (uint32_t)((int32_t)fw + d);
            }
        }
        if (vol != v->hw_vol || fw != v->hw_fw || duty != v->hw_duty) {
            hal_audio_voice(i, fw, (uint8_t)vol, duty, WAVE_PULSE);
            v->hw_vol = (uint8_t)vol;
            v->hw_fw = fw;
            v->hw_duty = duty;
        }
    }
}
