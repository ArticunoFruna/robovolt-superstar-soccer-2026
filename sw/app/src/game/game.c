/*
 * game.c - Lógica de los estados del juego.
 *
 * Cada estado se describe con una entrada de la tabla 'states':
 *     { nombre, al_entrar, actualizar }
 * El dibujo de cada estado está en draw.c. Para cambiar de estado se llama a
 * go(g, NUEVO_ESTADO), que ejecuta la función "al entrar" del nuevo estado.
 */
#include "game/game.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

#include "audio/music.h"
#include "audio/sfx.h"

typedef struct {
    const char *name;
    void (*enter)(Game *g);
    void (*update)(Game *g);
} StateDef;

static const StateDef states[ST_COUNT];

static void go(Game *g, StateId next)
{
    g->st = next;
    g->t = 0;
    if (states[next].enter)
        states[next].enter(g);
}

void game_toast(Game *g, const char *msg)
{
    snprintf(g->toast, sizeof(g->toast), "%s", msg);
    g->toast_t = 150;
}

static int pressed(const Game *g, uint8_t btn)
{
    return (g->in.pressed & btn) != 0;
}

/* ================================================================ arranque */
static void boot_update(Game *g)
{
    if (g->t > 170 || (g->t > 20 && pressed(g, BTN_A | BTN_B | BTN_J)))
        go(g, ST_TITLE);
}

/* ================================================================ título */
static void title_update(Game *g)
{
    if (pressed(g, BTN_A | BTN_J)) {
        sfx_play(SFX_SELECT);
        g->menu_sel = 0;
        go(g, ST_MENU);
    }
}

/* ================================================================ menú */
enum { MENU_PLAY, MENU_MUSIC, MENU_RANKING, MENU_OPTIONS, MENU_N };

static void menu_update(Game *g)
{
    if (g->in.nav_y) {
        g->menu_sel = (g->menu_sel + g->in.nav_y + MENU_N) % MENU_N;
        sfx_play(SFX_BLIP);
    }
    if (pressed(g, BTN_B)) {
        sfx_play(SFX_BACK);
        go(g, ST_TITLE);
    } else if (pressed(g, BTN_A)) {
        sfx_play(SFX_SELECT);
        switch (g->menu_sel) {
        case MENU_PLAY:
            match_new_run(&g->m, g->cfg.difficulty);
            go(g, ST_READY);
            break;
        case MENU_MUSIC:
            g->menu_sel = music_current() < 0 ? 0 : music_current();
            g->menu_top = 0;
            go(g, ST_MUSIC);
            break;
        case MENU_RANKING:
            g->rank_new = -1;
            go(g, ST_RANKING);
            break;
        default:
            g->menu_sel = 0;
            go(g, ST_OPTIONS);
            break;
        }
    }
}

/* ================================================================ música */
#define MUSIC_ROWS 7

static void music_update(Game *g)
{
    int n = music_count();
    if (n == 0) {
        if (pressed(g, BTN_A | BTN_B))
            go(g, ST_MENU);
        return;
    }
    if (g->in.nav_y) {
        g->menu_sel = (g->menu_sel + g->in.nav_y + n) % n;
        sfx_play(SFX_BLIP);
    }
    if (g->menu_sel < g->menu_top)
        g->menu_top = g->menu_sel;
    if (g->menu_sel >= g->menu_top + MUSIC_ROWS)
        g->menu_top = g->menu_sel - MUSIC_ROWS + 1;

    if (pressed(g, BTN_A)) {
        if (music_play(g->menu_sel) == 0) {
            g->cfg.song = g->menu_sel;
            settings_save(&g->cfg);
        } else {
            game_toast(g, "NO SE PUDO CARGAR");
        }
    }
    if (pressed(g, BTN_B)) {
        sfx_play(SFX_BACK);
        g->menu_sel = MENU_MUSIC;
        go(g, ST_MENU);
    }
}

/* ================================================================ ranking */
static void ranking_update(Game *g)
{
    if (g->t > 30 && pressed(g, BTN_A | BTN_B)) {
        sfx_play(SFX_BACK);
        g->menu_sel = MENU_RANKING;
        go(g, g->rank_new >= 0 ? ST_TITLE : ST_MENU);
    }
}

/* ================================================================ opciones */
enum { OPT_DIFF, OPT_VOL, OPT_AUDIO, OPT_SPI, OPT_FPS, OPT_INVY, OPT_INVT, OPT_CAL, OPT_BACK, OPT_N };
static const int spi_speeds[] = { 1, 2, 3, 4, 8 };     /* SCK_HALF: 50, 25, 16.7, 12.5, 6.25 MHz */

static void options_update(Game *g)
{
    Settings *c = &g->cfg;
    if (g->in.nav_y) {
        g->menu_sel = (g->menu_sel + g->in.nav_y + OPT_N) % OPT_N;
        sfx_play(SFX_BLIP);
    }
    int dx = g->in.nav_x;
    if (pressed(g, BTN_A))
        dx = dx ? dx : 1;
    if (dx) {
        switch (g->menu_sel) {
        case OPT_DIFF:  c->difficulty = (c->difficulty + dx + 3) % 3; break;
        case OPT_VOL:                                 /* POT -> 100 -> 75 -> ... -> 25 -> POT */
            c->volume = c->volume < 0 ? 100 : c->volume - 25 * dx;
            if (c->volume > 100) c->volume = -1;
            if (c->volume < 25) c->volume = -1;
            break;
        case OPT_AUDIO: c->audio_direct = !c->audio_direct; break;
        case OPT_SPI: {
            int i = 0;
            while (i < 4 && spi_speeds[i] != c->lcd_speed)
                i++;
            i = (i + dx + 5) % 5;
            c->lcd_speed = spi_speeds[i];
            break;
        }
        case OPT_FPS:   c->show_fps = !c->show_fps; break;
        case OPT_INVY:  c->invert_y = !c->invert_y; break;
        case OPT_INVT:  c->invert_tilt = !c->invert_tilt; break;
        case OPT_CAL:
            if (pressed(g, BTN_A)) {
                input_recalibrate(&g->in_state);
                game_toast(g, "CALIBRADO: NO MUEVAS");
            }
            break;
        case OPT_BACK:
            if (pressed(g, BTN_A)) {
                settings_save(c);
                g->menu_sel = MENU_OPTIONS;
                go(g, ST_MENU);
                return;
            }
            break;
        }
        sfx_play(SFX_BLIP);
        game_apply_settings(g);
    }
    if (pressed(g, BTN_B)) {
        settings_save(c);
        sfx_play(SFX_BACK);
        g->menu_sel = MENU_OPTIONS;
        go(g, ST_MENU);
    }
}

/* ================================================================ penal */
static void ready_enter(Game *g)
{
    match_new_round(&g->m);
    fx_clear(&g->fx);
}

static void ready_update(Game *g)
{
    if (g->t == 45)
        sfx_play(SFX_WHISTLE);
    if (g->t >= 75)
        go(g, ST_AIM);
}

static void aim_update(Game *g)
{
    match_aim(&g->m, g->in.jx, g->in.jy, g->in.mic, g->frame * DT, DT);
    if (g->in.mic > 0.45f)
        g->crowd_hype = 20;                       /* el público grita con vos */
    if (pressed(g, BTN_A)) {
        sfx_play(SFX_LOCK);
        go(g, ST_POWER);
    } else if (pressed(g, BTN_J)) {
        g->paused_from = g->st;
        g->menu_sel = 0;
        go(g, ST_PAUSE);
    }
}

static void power_update(Game *g)
{
    /* la mira queda fija pero sigue temblando con el ruido */
    match_aim(&g->m, 0, 0, g->in.mic, g->frame * DT, DT);
    match_meter(&g->m, DT);
    if (pressed(g, BTN_A) || g->t > 4 * GAME_HZ) {
        match_lock_power(&g->m);
        sfx_play(SFX_LOCK);
        go(g, ST_RUNUP);
    }
}

#define RUNUP_FRAMES 32

static void runup_update(Game *g)
{
    match_aim(&g->m, 0, 0, g->in.mic, g->frame * DT, DT);
    if (g->t >= RUNUP_FRAMES) {
        KickContext ctx = { g->in.tilt, g->in.mic, g->sens.temp_c10 / 10.0f };
        match_kick(&g->m, &ctx, &g->rng);
        sfx_play(SFX_KICK);
        go(g, ST_FLIGHT);
    }
}

static void flight_update(Game *g)
{
    Match *m = &g->m;
    float before = m->t;
    match_flight(m, DT);
    if (before < m->T && m->t >= m->T) {          /* llegó al arco */
        switch (m->outcome) {
        case OUT_GOAL:
            sfx_play(SFX_GOAL);
            m->goals++;
            m->gained = 100 + (m->corner ? 50 : 0) + (m->power > 0.7f ? 20 : 0) + 10 * (m->goals - 1);
            m->points += (uint32_t)m->gained;
            g->crowd_hype = 150;
            fx_confetti(&g->fx, &g->rng, 60);
            g->fx.shake = 10;
            {
                char s[16];
                snprintf(s, sizeof(s), "+%d", m->gained);
                fx_pop(&g->fx, s, 60);
            }
            break;
        case OUT_SAVE: sfx_play(SFX_SAVE); g->fx.flash = 4; break;
        case OUT_POST: sfx_play(SFX_POST); g->fx.shake = 14; break;
        default:       sfx_play(SFX_MISS); break;
        }
    }
    if (m->t > m->T + 0.35f)
        go(g, ST_RESULT);
}

static void result_update(Game *g)
{
    if (g->m.outcome == OUT_GOAL && g->t % 20 == 0)
        fx_confetti(&g->fx, &g->rng, 8);
    match_flight(&g->m, DT);
    if (g->t > 140 || (g->t > 40 && pressed(g, BTN_A))) {
        if (g->m.outcome == OUT_GOAL)
            go(g, ST_READY);
        else
            go(g, ST_GAMEOVER);
    }
}

/* ================================================================ fin */
static void gameover_enter(Game *g)
{
    sfx_play(SFX_GAMEOVER);
}

static void gameover_update(Game *g)
{
    if (g->t > 150 || (g->t > 45 && pressed(g, BTN_A))) {
        if (ranking_position(&g->rank, g->m.points) >= 0) {
            memcpy(g->initials, "AAA", 4);
            g->name_pos = 0;
            go(g, ST_NAME);
        } else {
            g->rank_new = -1;
            go(g, ST_RANKING);
        }
    }
}

static const char name_chars[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789 ";

static void name_update(Game *g)
{
    char *c = &g->initials[g->name_pos];
    int n = (int)sizeof(name_chars) - 1;
    if (g->in.nav_y) {
        const char *p = strchr(name_chars, *c);
        int i = p ? (int)(p - name_chars) : 0;
        *c = name_chars[(i - g->in.nav_y + n) % n];
        sfx_play(SFX_BLIP);
    }
    if (g->in.nav_x) {
        g->name_pos = (g->name_pos + g->in.nav_x + 3) % 3;
        sfx_play(SFX_BLIP);
    }
    if (pressed(g, BTN_B) && g->name_pos > 0) {
        g->name_pos--;
        sfx_play(SFX_BACK);
    }
    if (pressed(g, BTN_A)) {
        if (g->name_pos < 2) {
            g->name_pos++;
            sfx_play(SFX_SELECT);
        } else {
            g->rank_new = ranking_insert(&g->rank, g->initials, g->m.points, (uint16_t)g->m.goals);
            if (ranking_save(&g->rank) != 0)
                game_toast(g, "SIN SD: NO SE GUARDA");
            hal_log("Ranking: %s %lu puntos (%d goles)\r\n", g->initials,
                    (unsigned long)g->m.points, g->m.goals);
            sfx_play(SFX_SELECT);
            go(g, ST_RANKING);
        }
    }
}

/* ================================================================ pausa */
static void pause_update(Game *g)
{
    if (g->in.nav_y) {
        g->menu_sel ^= 1;
        sfx_play(SFX_BLIP);
    }
    if (pressed(g, BTN_J | BTN_B) || (pressed(g, BTN_A) && g->menu_sel == 0)) {
        g->st = g->paused_from;                   /* vuelve sin reiniciar el estado */
        g->t = 0;
    } else if (pressed(g, BTN_A)) {
        sfx_play(SFX_BACK);
        go(g, ST_TITLE);
    }
}

/* ================================================================ tabla de estados */
static const StateDef states[ST_COUNT] = {
    [ST_BOOT]     = { "ARRANQUE",  NULL,           boot_update },
    [ST_TITLE]    = { "TITULO",    NULL,           title_update },
    [ST_MENU]     = { "MENU",      NULL,           menu_update },
    [ST_MUSIC]    = { "MUSICA",    NULL,           music_update },
    [ST_RANKING]  = { "RANKING",   NULL,           ranking_update },
    [ST_OPTIONS]  = { "OPCIONES",  NULL,           options_update },
    [ST_READY]    = { "PREPARAR",  ready_enter,    ready_update },
    [ST_AIM]      = { "APUNTAR",   NULL,           aim_update },
    [ST_POWER]    = { "POTENCIA",  NULL,           power_update },
    [ST_RUNUP]    = { "CARRERA",   NULL,           runup_update },
    [ST_FLIGHT]   = { "VUELO",     NULL,           flight_update },
    [ST_RESULT]   = { "RESULTADO", NULL,           result_update },
    [ST_GAMEOVER] = { "FIN",       gameover_enter, gameover_update },
    [ST_NAME]     = { "NOMBRE",    NULL,           name_update },
    [ST_PAUSE]    = { "PAUSA",     NULL,           pause_update },
};

/* ================================================================ API */
void game_apply_settings(Game *g)
{
    g->in_state.invert_y = g->cfg.invert_y;
    g->in_state.invert_tilt = g->cfg.invert_tilt;
    music_set_direct(g->cfg.audio_direct);
    hal_lcd_set_speed(g->cfg.lcd_speed);
    hal_light_thresholds(g->cfg.light_low, g->cfg.light_high);
}

void game_init(Game *g, uint32_t seed)
{
    memset(g, 0, sizeof(*g));
    g->rng = seed ? seed : 0xACE2026u;
    input_init(&g->in_state);
    settings_load(&g->cfg);
    ranking_load(&g->rank);
    g->rank_new = -1;
    g->tempo = 100;
    g->volume = 0xFF;
    game_apply_settings(g);
    match_new_run(&g->m, g->cfg.difficulty);
    if (music_play(g->cfg.song) != 0)
        music_play(0);
    if (!hal_fs_ok())
        game_toast(g, "SIN SD: MÚSICA INTERNA");
    go(g, ST_BOOT);
}

/* volumen en vivo (pot 1 o fijo) y tempo de la música, con un overlay al cambiar */
static void update_knobs(Game *g)
{
    float k = g->cfg.volume >= 0 ? g->cfg.volume / 100.0f : g->in.pot1;
    uint8_t vol = (uint8_t)(k * k * 255.0f);                     /* curva cuadrática */
    if (g->volume == 0xFF || (vol > g->volume ? vol - g->volume : g->volume - vol) > 4) {
        if (g->volume != 0xFF && g->frame > 30)
            g->vol_overlay = 90;
        g->volume = vol;
        music_set_master(vol);
    }
    int tempo = g->cfg.tempo;                        /* se cambia con 'tempo N' por UART */
    if (tempo != g->tempo) {
        g->tempo = tempo;
        music_set_tempo(tempo);
    }
    if (g->vol_overlay)
        g->vol_overlay--;
}

/* LED RGB según lo que pasa en el juego */
static void update_led(Game *g)
{
    uint8_t r = 0, gr = 0, b = 0;
    uint32_t f = g->frame;
    switch (g->st) {
    case ST_POWER: {
        float p = g->m.meter;
        r = (uint8_t)(255 * (p > 0.5f ? 1.0f : p * 2));
        gr = (uint8_t)(255 * (p < 0.5f ? 1.0f : (1 - p) * 2));
        break;
    }
    case ST_AIM:
        r = (uint8_t)(40 + 200 * g->in.mic);
        gr = b = 30;
        break;
    case ST_FLIGHT:
    case ST_RESULT:
        if (g->m.t < g->m.T)
            break;
        if (g->m.outcome == OUT_GOAL) {
            if ((f / 6) & 1) r = 255; else b = 255;          /* rojo y azul del ACR */
        } else if (g->m.outcome == OUT_POST) {
            r = gr = (f / 8) & 1 ? 200 : 0;
        } else {
            r = (f / 10) & 1 ? 200 : 0;
        }
        break;
    default: {                                                /* respira lento */
        float s = 0.5f + 0.5f * sinf(f * 0.05f);
        r = (uint8_t)(120 * s);
        b = (uint8_t)(120 * (1 - s));
        break;
    }
    }
    if (g->night > 0.5f) {
        r >>= 1; gr >>= 1; b >>= 1;
    }
    hal_rgb(r, gr, b);
}

void game_update(Game *g, const RawInput *raw)
{
    input_update(&g->in, &g->in_state, raw);
    hal_sensors_poll(&g->sens);
    update_knobs(g);

    /* día/noche con transición de medio segundo */
    float target = g->sens.dark ? 1.0f : 0.0f;
    if (g->night < target) g->night = fminf(target, g->night + 1.0f / 30);
    if (g->night > target) g->night = fmaxf(target, g->night - 1.0f / 30);

    if (states[g->st].update)
        states[g->st].update(g);

    fx_update(&g->fx);
    if (g->crowd_hype)
        g->crowd_hype--;
    if (g->toast_t)
        g->toast_t--;
    update_led(g);
    g->t++;
    g->frame++;
}

void game_draw(Game *g)
{
    draw_state(g);
}

const char *game_state_name(StateId s)
{
    return s < ST_COUNT ? states[s].name : "?";
}
