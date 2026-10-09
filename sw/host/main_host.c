/*
 * main_host.c - Corre el juego en el PC con un "bot" que juega solo.
 *
 * Escenarios:
 *   tour     partida completa: guarda cuadros (video), capturas y el audio WAV
 *   music    renderiza 40 s de cada canción interna a WAV
 *   balance  simula miles de penales para ajustar la dificultad
 *
 * Uso: robovolt_host <escenario> <carpeta_salida> [carpeta_sd]
 */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "audio/music.h"
#include "game/game.h"
#include "game/layout.h"
#include "gfx/gfx.h"
#include "host.h"

static Game game;

/* ------------------------------------------------------------------ bot */
typedef struct {
    float tx, ty;           /* dónde apuntar */
    float power;            /* potencia deseada */
    float tilt;             /* chanfle */
    float mic;              /* ruido del público simulado */
} Shot;

static const Shot plan[] = {
    {  36, 40, 0.70f,  0.0f, 0.0f },   /* ángulo superior izquierdo */
    {  92, 56, 0.62f,  0.0f, 0.6f },   /* abajo a la derecha, con público gritando */
    {  70, 44, 0.75f, -0.8f, 0.0f },   /* con chanfle */
    {  33, 55, 0.95f,  0.0f, 0.0f },   /* muy fuerte: se va arriba */
};

static int  btn_hold;               /* cuadros que queda apretado el botón */
static uint8_t btn_mask;
static int  shots_done;
static int  last_state = -1;
static uint32_t state_since;

static void press(uint8_t mask)
{
    if (!btn_hold) {
        btn_mask = mask;
        btn_hold = 3;
    }
}

static int clampi(int v, int lo, int hi)
{
    return v < lo ? lo : (v > hi ? hi : v);
}

static void bot(Game *g, RawInput *raw)
{
    const Shot *s = &plan[shots_done % (int)(sizeof(plan) / sizeof(plan[0]))];
    float jx = 0, jy = 0, tilt = 0, mic = 0;

    if ((int)g->st != last_state) {
        last_state = g->st;
        state_since = g->frame;
    }
    uint32_t in_state = g->frame - state_since;

    switch (g->st) {
    case ST_TITLE:
        if (in_state == 100) press(BTN_A);
        break;
    case ST_MENU:
        if (in_state == 40) press(BTN_A);
        break;
    case ST_AIM: {
        float dx = s->tx - g->m.ax, dy = s->ty - g->m.ay;
        if (in_state > 20) {
            jx = dx / 8.0f;
            jy = -dy / 8.0f;
            jx = jx > 1 ? 1 : jx < -1 ? -1 : jx;
            jy = jy > 1 ? 1 : jy < -1 ? -1 : jy;
            /* fuera de la zona muerta aunque falte poco */
            if (fabsf(dx) > 0.8f && fabsf(jx) < 0.3f) jx = dx > 0 ? 0.3f : -0.3f;
            if (fabsf(dy) > 0.8f && fabsf(jy) < 0.3f) jy = dy > 0 ? -0.3f : 0.3f;
            if (fabsf(dx) < 1.0f && fabsf(dy) < 1.0f && in_state > 50)
                press(BTN_A);
        }
        mic = s->mic;
        tilt = s->tilt;
        break;
    }
    case ST_POWER:
        mic = s->mic;
        tilt = s->tilt;
        if (in_state > 20 && fabsf(g->m.meter - s->power) < 0.03f)
            press(BTN_A);
        break;
    case ST_RUNUP:
        tilt = s->tilt;
        break;
    case ST_RESULT:
        if (in_state == 0)
            shots_done++;
        break;
    case ST_NAME:
        if (in_state > 30 && in_state % 25 == 0)
            press(BTN_A);
        break;
    default:
        break;
    }

    raw->adc[0] = (uint16_t)clampi(512 + (int)(jx * 450), 0, 1023);
    raw->adc[1] = (uint16_t)clampi(512 + (int)(jy * 450), 0, 1023);
    raw->adc[2] = (uint16_t)clampi(512 + (int)(tilt * 95), 0, 1023);
    raw->adc[3] = raw->adc[4] = 512;
    raw->adc[6] = 760;                 /* volumen ~55 % */
    raw->adc[7] = 512;                 /* tempo 100 % */
    raw->mic_p2p = (uint16_t)(18 + mic * 300 + (g->frame * 7 % 5));
    raw->buttons = btn_hold ? btn_mask : 0;
    if (btn_hold)
        btn_hold--;
}

/* ------------------------------------------------------------------ bucle */
static void step(Game *g, int with_audio)
{
    bot(g, &host.raw);
    game_update(g, &host.raw);
    game_draw(g);
    hal_present(fb);
    /* 60 Hz: 16 o 17 ms de audio por cuadro */
    uint32_t target = (host.frame + 1) * 1000 / GAME_HZ;
    while (host.ms < target) {
        if (with_audio)
            host_audio_ms();
        else
            host.ms++;
    }
    g->fps = 60;
    host.frame++;
}

static void tour(const char *out)
{
    char path[512];
    snprintf(path, sizeof(path), "%s/tour.wav", out);
    host_audio_open(path);
    host.dump_every = 2;                   /* 30 cuadros por segundo de video */
    host.sens.temp_c10 = 235;

    music_init();
    game_init(&game, 1234);

    int snap_done[ST_COUNT] = { 0 };
    static const int snap_at[ST_COUNT] = {
        [ST_BOOT] = 80, [ST_TITLE] = 90, [ST_MENU] = 30, [ST_READY] = 60, [ST_AIM] = 60,
        [ST_POWER] = 25, [ST_RUNUP] = 20, [ST_FLIGHT] = 14, [ST_RESULT] = 30,
        [ST_GAMEOVER] = 60, [ST_NAME] = 40, [ST_RANKING] = 60,
    };
    int night_shot = 0;
    for (int f = 0; f < 60 * 120; f++) {
        /* a media partida se tapa el sensor de luz: modo noche */
        if (shots_done == 2 && !night_shot) { host.sens.dark = 1; night_shot = 1; }
        if (shots_done == 3) host.sens.dark = 0;
        step(&game, 1);
        if (game.st < ST_COUNT && snap_at[game.st] && game.t == (uint32_t)snap_at[game.st]) {
            snprintf(path, sizeof(path), "%02d_%s_%d", game.st, "estado", snap_done[game.st]++);
            host_snapshot(path);
        }
        if (game.st == ST_RANKING && game.t > 150)
            break;
    }
    host_audio_close();
    printf("tour: %u cuadros, %u ms de audio, %d penales\n", host.frame, host.ms, shots_done);
}

static void music_render(const char *out)
{
    music_init();
    game_init(&game, 1);
    music_set_master(200);
    for (int i = 0; i < music_count(); i++) {
        char path[512];
        snprintf(path, sizeof(path), "%s/song_%02d.wav", out, i);
        if (music_play(i) != 0)
            continue;
        host_audio_open(path);
        for (int ms = 0; ms < 40000; ms++)
            host_audio_ms();
        host_audio_close();
        printf("  %s -> %s\n", music_name(i), path);
    }
}

static void balance(void)
{
    static const char *names[] = { "FACIL", "NORMAL", "DIFICIL" };
    uint32_t rng = 99;
    for (int d = 0; d < 3; d++) {
        printf("%-8s", names[d]);
        for (int round = 1; round <= 9; round += 2) {
            int goals = 0, saves = 0, posts = 0, miss = 0, N = 4000, cn = 0, cg = 0;
            for (int k = 0; k < N; k++) {
                Match m;
                match_new_run(&m, d);
                for (int r = 0; r < round; r++)
                    match_new_round(&m);
                /* un jugador razonable: apunta dentro del arco con algo de error */
                m.ax = MOUTH_X0 + 4 + rng_float(&rng) * (MOUTH_X1 - MOUTH_X0 - 8);
                m.ay = MOUTH_Y0 + 3 + rng_float(&rng) * (MOUTH_Y1 - MOUTH_Y0 - 4);
                m.power = 0.45f + rng_float(&rng) * 0.4f;
                KickContext ctx = { 0, rng_float(&rng) * 0.3f, 22 };
                match_aim(&m, 0, 0, ctx.pressure, rng_float(&rng) * 10, 0);
                match_kick(&m, &ctx, &rng);
                goals += m.outcome == OUT_GOAL;
                saves += m.outcome == OUT_SAVE;
                posts += m.outcome == OUT_POST;
                miss += m.outcome == OUT_MISS;
                if (fabsf(m.ax - SPOT_X) > 24) {        /* tiros a los costados */
                    cn++;
                    cg += m.outcome == OUT_GOAL;
                }
            }
            printf("  r%d gol %2d%% atj %2d%% (costado %2d%%)", round, goals * 100 / N,
                   saves * 100 / N, cn ? cg * 100 / cn : 0);
        }
        printf("\n");
    }
}

int main(int argc, char **argv)
{
    const char *scenario = argc > 1 ? argv[1] : "tour";
    const char *out = argc > 2 ? argv[2] : "out";
    snprintf(host.out_dir, sizeof(host.out_dir), "%s", out);
    snprintf(host.sd_dir, sizeof(host.sd_dir), "%s", argc > 3 ? argv[3] : "../../sd");
    host.read_only_sd = 1;                 /* no ensuciar la carpeta sd del repo */
    host.lcd_speed = 2;
    host.raw.adc[0] = host.raw.adc[1] = host.raw.adc[2] = 512;

    if (strcmp(scenario, "tour") == 0)
        tour(out);
    else if (strcmp(scenario, "music") == 0)
        music_render(out);
    else if (strcmp(scenario, "balance") == 0)
        balance();
    else {
        fprintf(stderr, "escenario desconocido: %s\n", scenario);
        return 1;
    }
    return 0;
}
