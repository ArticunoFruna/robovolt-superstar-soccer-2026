/*
 * draw.c - Dibujo de cada estado del juego en el framebuffer.
 */
#include <math.h>
#include <stdio.h>
#include <string.h>

#include "audio/music.h"
#include "game/game.h"
#include "game/layout.h"
#include "gfx/gfx.h"

#define BALL_REST_X (SPOT_X - 4)
#define BALL_REST_Y (SPOT_Y - 4)

/* posiciones del pateador (esquina del sprite de 16x24) */
#define KICKER_STAND_X 42
#define KICKER_STAND_Y 100
#define KICKER_KICK_X  50
#define KICKER_KICK_Y  80

static const char *diff_names[] = { "FÁCIL", "NORMAL", "DIFÍCIL" };

/* ================================================================ escena */
static void draw_stadium(Game *g)
{
    int t256 = (int)(g->night * 256.0f);
    gfx_blend_bg(bg_day, bg_night, t256);

    /* el público salta cuando hay gol o cuando gritan al micrófono */
    if (g->crowd_hype && ((g->frame / 6) & 1))
        gfx_copy_rows(t256 < 128 ? crowd_jump_day : crowd_jump_night, 0, CROWD_H);

    gfx_set_shade(256 - (int)(g->night * 70.0f));
    gfx_sprite(&spr_referee, REF_X, REF_Y, SPR_FLIPX);
}

static void draw_keeper(Game *g)
{
    KeeperPose kp;
    float t = (g->st == ST_FLIGHT || g->st == ST_RESULT) ? g->m.t : 0.0f;
    match_keeper_pose(&g->m, t, g->frame * DT, &kp);
    gfx_shadow(kp.x + kp.spr->w / 2, KEEPER_FOOT_Y, 7, 1);
    gfx_sprite(kp.spr, kp.x, kp.y, 0);
}

static void draw_kicker(Game *g)
{
    const Sprite *s = &spr_kicker_run[0];
    int x = KICKER_STAND_X, y = KICKER_STAND_Y;

    switch (g->st) {
    case ST_RUNUP: {
        float k = (float)g->t / 32.0f;
        x = KICKER_STAND_X + (int)((KICKER_KICK_X - KICKER_STAND_X) * k);
        y = KICKER_STAND_Y + (int)((KICKER_KICK_Y - KICKER_STAND_Y) * k);
        s = &spr_kicker_run[(g->t / 5) & 3];
        break;
    }
    case ST_FLIGHT:
    case ST_RESULT:
        x = KICKER_KICK_X;
        y = KICKER_KICK_Y;
        if (g->st == ST_FLIGHT && g->t < 14) {
            /* pierna estirada hacia donde va el tiro */
            s = g->m.sx > SPOT_X + 18 ? &spr_kicker_kick_ne :
                g->m.sx < SPOT_X - 18 ? &spr_kicker_kick_nw : &spr_kicker_kick_n;
        } else if (g->m.outcome == OUT_GOAL && g->m.t >= g->m.T) {
            s = &spr_kicker_cele[(g->frame / 7) & 3];
        }
        break;
    default:
        break;
    }
    gfx_shadow(x + 8, y + 23, 6, 1);
    gfx_sprite(s, x, y, 0);
}

static const Sprite *ball_sprite(float u, uint32_t frame, int spinning)
{
    if (u < 0.33f)
        return &spr_ball8[spinning ? (frame / 2) % 3 : 0];
    if (u < 0.66f)
        return &spr_ball6;
    return &spr_ball4;
}

static void draw_ball_at(const Sprite *s, float x, float y)
{
    gfx_sprite(s, (int)lroundf(x) - s->w / 2, (int)lroundf(y) - s->h / 2, 0);
}

/* balón: en el punto penal, volando o rebotando después de llegar */
static void draw_ball(Game *g, int behind_keeper)
{
    Match *m = &g->m;
    int flying = g->st == ST_FLIGHT || g->st == ST_RESULT;
    if (!flying) {
        if (behind_keeper)
            return;
        gfx_shadow(SPOT_X, SPOT_Y + 3, 3, 1);
        gfx_sprite(&spr_ball8[0], BALL_REST_X, BALL_REST_Y, 0);
        return;
    }
    if (!m->ball_visible)
        return;
    if (m->t < m->T) {
        if (behind_keeper)
            return;
        float x, y, gy, u;
        match_ball(m, m->t, &x, &y, &gy, &u);
        gfx_shadow((int)x, (int)gy, u < 0.5f ? 3 : 2, 1);
        draw_ball_at(ball_sprite(u, g->frame, 1), x, y);
        return;
    }
    /* después de llegar: el gol queda detrás del arquero, lo demás adelante */
    int is_goal = m->outcome == OUT_GOAL;
    if (behind_keeper != is_goal)
        return;
    if (m->outcome == OUT_SAVE || m->outcome == OUT_POST) {
        float since = m->t - m->T;
        draw_ball_at(since > 0.3f ? &spr_ball6 : &spr_ball4, m->bx, m->by);
    } else {
        draw_ball_at(&spr_ball4, m->bx, m->by);
    }
}

static void draw_crosshair(Game *g)
{
    int x = (int)lroundf(g->m.ax + g->m.wx), y = (int)lroundf(g->m.ay + g->m.wy);
    uint16_t c = (g->frame / 8) & 1 ? C_YELLOW : C_WHITE;
    if (g->in.mic > 0.5f)
        c = C_RED;
    static const int8_t arms[][2] = { {0, -4}, {0, -3}, {0, 3}, {0, 4}, {-4, 0}, {-3, 0}, {3, 0}, {4, 0} };
    for (int i = 0; i < 8; i++) {                 /* borde negro para que se vea */
        gfx_pixel(x + arms[i][0] + 1, y + arms[i][1], C_BLACK);
        gfx_pixel(x + arms[i][0], y + arms[i][1] + 1, C_BLACK);
    }
    for (int i = 0; i < 8; i++)
        gfx_pixel(x + arms[i][0], y + arms[i][1], c);
    gfx_pixel(x, y, c);
}

/* ================================================================ HUD */
static void draw_bar_h(int x, int y, int w, float v, uint16_t c)
{
    gfx_fill(x - 1, y - 1, w + 2, 5, C_BLACK);
    gfx_fill(x, y, (int)(v * w), 3, c);
}

static void draw_hud(Game *g)
{
    gfx_set_shade(256);
    /* goles y puntos sobre el público */
    gfx_printf(2, 2, C_WHITE, 1, TXT_OUTLINE, "\x01%d", g->m.goals);
    gfx_printf(126, 2, C_YELLOW, 1, TXT_OUTLINE | TXT_RIGHT, "%lu", (unsigned long)g->m.points);

    if (g->st == ST_AIM || g->st == ST_POWER || g->st == ST_RUNUP) {
        /* chanfle (inclinación de la placa) */
        gfx_text(2, 112, "\x04\x03", C_WHITE, 1, TXT_OUTLINE);
        gfx_fill(15, 113, 33, 5, C_BLACK);
        gfx_fill(31, 112, 1, 7, C_WHITE);
        int tx = 31 + (int)(g->in.tilt * 15.0f);
        gfx_fill(tx - 1, 114, 3, 3, C_YELLOW);
        /* ruido del público (micrófono) */
        gfx_text(2, 121, "\x02", C_WHITE, 1, TXT_OUTLINE);
        draw_bar_h(16, 122, 31, g->in.mic, g->in.mic > 0.5f ? C_RED : C_GREEN);
    }

    if (g->st == ST_POWER || g->st == ST_RUNUP || g->st == ST_FLIGHT) {
        /* medidor de potencia vertical */
        const int x = 118, y0 = 66, h = 54;
        float v = g->st == ST_POWER ? g->m.meter : g->m.power;
        gfx_fill(x - 1, y0 - 1, 8, h + 2, C_BLACK);
        for (int i = 0; i < h; i++) {
            float k = (float)i / h;
            uint16_t c = k > 0.82f ? C_RED : k > 0.55f ? C_YELLOW : C_GREEN;
            if (k <= v)
                gfx_fill(x, y0 + h - 1 - i, 6, 1, c);
            else
                gfx_fill(x, y0 + h - 1 - i, 6, 1, gfx_mix(c, C_BLACK, 190));
        }
        int my = y0 + h - 1 - (int)(v * (h - 1));
        gfx_fill(x - 3, my, 2, 1, C_WHITE);
        gfx_fill(x + 7, my, 2, 1, C_WHITE);
    }
}

static void draw_panel(int x, int y, int w, int h)
{
    gfx_darken(x, y, w, h, 70);
    gfx_rect(x, y, w, h, C_WHITE);
    gfx_rect(x + 1, y + 1, w - 2, h - 2, C_NAVY);
}

static void draw_overlays(Game *g)
{
    if (g->vol_overlay) {
        draw_panel(24, 100, 80, 18);
        gfx_text(29, 106, "VOL", C_WHITE, 1, 0);
        for (int i = 0; i < 10; i++) {
            int on = g->volume > i * 25;
            gfx_fill(50 + i * 5, 105, 4, 8, on ? (i > 7 ? C_RED : C_GREEN) : C_DARK);
        }
    }
    if (g->toast_t) {
        int w = gfx_text_width(g->toast, 1, 0) + 8;
        draw_panel(64 - w / 2, 54, w, 15);
        gfx_text(64, 58, g->toast, C_YELLOW, 1, TXT_CENTER);
    }
    if (g->cfg.show_fps)
        gfx_printf(126, 11, C_GREEN, 1, TXT_RIGHT | TXT_SHADOW, "%luFPS", (unsigned long)g->fps);
}

/* ================================================================ pantallas */
static void draw_play(Game *g)
{
    draw_stadium(g);
    draw_ball(g, 1);
    draw_keeper(g);
    draw_kicker(g);
    draw_ball(g, 0);
    if (g->st == ST_AIM || g->st == ST_POWER || g->st == ST_RUNUP)
        draw_crosshair(g);
    fx_draw(&g->fx);
    draw_hud(g);

    if (g->st == ST_READY) {
        int y = 40;
        if (g->t < 15)
            y = 40 - (15 - (int)g->t) * 4;           /* el cartel baja */
        draw_panel(4, y - 4, 120, 34);
        gfx_printf(64, y, C_WHITE, 2, TXT_CENTER | TXT_BOLD, "PENAL %d", g->m.round);
        gfx_printf(64, y + 18, C_YELLOW, 1, TXT_CENTER, "%s  %d°C  %s",
                   diff_names[g->m.difficulty % 3] , g->sens.temp_c10 / 10,
                   g->night > 0.5f ? "NOCHE" : "DÍA");
    }
    if (g->st == ST_AIM && g->m.round == 1 && g->t < 240)
        gfx_text(64, 70, "S1: PATEAR", C_WHITE, 1, TXT_CENTER | TXT_OUTLINE);
    if (g->st == ST_POWER && g->m.round == 1)
        gfx_text(64, 70, "¡S1 EN EL VERDE!", C_WHITE, 1, TXT_CENTER | TXT_OUTLINE);

    if (g->st == ST_RESULT || (g->st == ST_FLIGHT && g->m.t >= g->m.T)) {
        static const char *msg[] = { "", "¡GOL!", "¡ATAJADA!", "¡PALO!", "¡AFUERA!" };
        static const uint16_t col[] = { 0, C_YELLOW, C_RED, C_ORANGE, C_WHITE };
        int k = g->m.outcome;
        int scale = k == OUT_GOAL ? 3 : 2;
        float since = g->m.t - g->m.T;
        int y = 66 - (int)(10.0f * fabsf(sinf(since * 9.0f)) / (1.0f + since * 6.0f));
        gfx_text(64, y, msg[k], col[k], scale, TXT_CENTER | TXT_OUTLINE | TXT_BOLD);
        if (k == OUT_GOAL && g->m.corner)
            gfx_text(64, y + 24, "¡AL ÁNGULO!", C_WHITE, 1, TXT_CENTER | TXT_OUTLINE);
    }
    fx_apply_shake(&g->fx, g->frame);
}

static void draw_boot(Game *g)
{
    gfx_fill(0, 0, SCR_W, SCR_H, C_BLACK);
    int t = (int)g->t;
    int fade = t < 30 ? t * 256 / 30 : t > 140 ? (170 - t) * 256 / 30 : 256;
    gfx_set_shade(fade < 0 ? 0 : fade);
    gfx_sprite(&spr_logo_big, 64 - spr_logo_big.w / 2, 10, 0);
    if (t > 40) {
        gfx_text(64, 98, "ROBOVOLT UNITED", gfx_mix(C_BLACK, C_WHITE, fade), 1, TXT_CENTER);
        gfx_text(64, 110, "PRESENTA", gfx_mix(C_BLACK, C_GREY, fade), 1, TXT_CENTER);
    }
    gfx_set_shade(256);
}

static void draw_title(Game *g)
{
    draw_stadium(g);
    gfx_darken(0, 0, SCR_W, SCR_H, 120);
    gfx_set_shade(256);
    int t = (int)g->t;
    /* el escudo cae y rebota */
    float k = t < 40 ? t / 40.0f : 1.0f;
    int ly = (int)(-80 + 86 * (1 - (1 - k) * (1 - k)));
    if (t >= 40 && t < 52)
        ly += (int)(3 * sinf((t - 40) * 0.5f));
    gfx_sprite(&spr_title, 64 - spr_title.w / 2, ly, 0);
    if (t > 40) {
        gfx_sprite(&spr_logo_small, 64 - spr_logo_small.w / 2, 80, 0);
        if ((g->frame / 30) & 1)
            gfx_text(64, 106, "PRESIONA S1", C_WHITE, 1, TXT_CENTER | TXT_OUTLINE);
        gfx_text(64, 119, "ROBOVOLT UNITED", C_GREY, 1, TXT_CENTER | TXT_SHADOW);
    }
}

static void draw_menu(Game *g)
{
    static const char *items[] = { "JUGAR", "MÚSICA", "RANKING", "OPCIONES" };
    draw_stadium(g);
    gfx_darken(0, 0, SCR_W, SCR_H, 110);
    gfx_set_shade(256);
    gfx_sprite(&spr_logo_small, 64 - spr_logo_small.w / 2, 4, 0);
    draw_panel(20, 34, 88, 72);
    for (int i = 0; i < 4; i++) {
        int y = 42 + i * 16;
        int sel = i == g->menu_sel;
        if (sel)
            gfx_text(28, y + 1, "\x03", C_YELLOW, 1, 0);
        gfx_text(64, y, items[i], sel ? C_YELLOW : C_WHITE, sel ? 1 : 1, TXT_CENTER | (sel ? TXT_BOLD : 0));
    }
    gfx_text(64, 114, "S1 ELEGIR  S2 VOLVER", C_GREY, 1, TXT_CENTER);
}

static void draw_music(Game *g)
{
    draw_stadium(g);
    gfx_darken(0, 0, SCR_W, SCR_H, 90);
    gfx_set_shade(256);
    gfx_text(64, 3, "\x02 MÚSICA \x02", C_YELLOW, 1, TXT_CENTER | TXT_OUTLINE);
    int n = music_count();
    if (n == 0)
        gfx_text(64, 60, "SIN CANCIONES", C_WHITE, 1, TXT_CENTER);
    for (int r = 0; r < 7 && g->menu_top + r < n; r++) {
        int i = g->menu_top + r;
        int y = 16 + r * 12;
        int sel = i == g->menu_sel;
        if (sel)
            gfx_fill(2, y - 2, 124, 11, C_NAVY);
        char name[20];
        snprintf(name, sizeof(name), "%.17s", music_name(i));
        gfx_text(12, y, name, sel ? C_YELLOW : C_WHITE, 1, 0);
        if (i == music_current())
            gfx_text(3, y, "\x02", C_GREEN, 1, 0);
        if (music_is_sd(i))
            gfx_text(124, y, "SD", C_GREY, 1, TXT_RIGHT);
    }
    /* posición de la canción y potenciómetros */
    uint32_t len = music_length_ms();
    float p = len ? (float)(music_position_ms() % (len + 1)) / (float)len : 0;
    draw_bar_h(4, 103, 120, p > 1 ? 1 : p, C_RED);
    gfx_printf(4, 110, C_WHITE, 1, 0, "VOL %d%%", g->volume * 100 / 255);
    gfx_printf(124, 110, C_WHITE, 1, TXT_RIGHT, "TEMPO %d%%", g->tempo);
    gfx_text(64, 120, "S1 TOCAR  S2 VOLVER", C_GREY, 1, TXT_CENTER);
}

static void draw_ranking(Game *g)
{
    draw_stadium(g);
    gfx_darken(0, 0, SCR_W, SCR_H, 80);
    gfx_set_shade(256);
    gfx_text(64, 3, "\x07 RANKING \x07", C_YELLOW, 1, TXT_CENTER | TXT_OUTLINE | TXT_BOLD);
    for (int i = 0; i < g->rank.n; i++) {
        const RankEntry *e = &g->rank.e[i];
        int y = 16 + i * 11;
        uint16_t c = i == 0 ? C_YELLOW : C_WHITE;
        if (i == g->rank_new && ((g->frame / 8) & 1))
            c = C_RED;
        gfx_printf(4, y, c, 1, 0, "%2d", i + 1);
        gfx_text(22, y, e->name, c, 1, 0);
        gfx_printf(90, y, c, 1, TXT_RIGHT, "%lu", (unsigned long)e->points);
        gfx_printf(124, y, C_GREY, 1, TXT_RIGHT, "\x01%u", (unsigned)e->goals);
    }
}

static void draw_options(Game *g)
{
    const Settings *c = &g->cfg;
    char spi[12];
    snprintf(spi, sizeof(spi), "%d.%d MHZ", 50 / c->lcd_speed, (500 / c->lcd_speed) % 10);
    char vol[8];
    snprintf(vol, sizeof(vol), c->volume < 0 ? "POT" : "%d%%", c->volume);
    const char *labels[] = { "DIFICULTAD", "VOLUMEN", "AUDIO", "SPI LCD", "VER FPS", "INVERTIR Y", "INV. CHANFLE", "CALIBRAR", "VOLVER" };
    const char *values[] = { diff_names[c->difficulty % 3], vol, c->audio_direct ? "DIRECTO" : "MEZCLA", spi,
                             c->show_fps ? "SÍ" : "NO", c->invert_y ? "SÍ" : "NO", c->invert_tilt ? "SÍ" : "NO",
                             "S1", "" };
    draw_stadium(g);
    gfx_darken(0, 0, SCR_W, SCR_H, 80);
    gfx_set_shade(256);
    gfx_text(64, 3, "OPCIONES", C_YELLOW, 1, TXT_CENTER | TXT_OUTLINE | TXT_BOLD);
    for (int i = 0; i < 9; i++) {
        int y = 14 + i * 12;
        int sel = i == g->menu_sel;
        if (sel)
            gfx_fill(2, y - 2, 124, 11, C_NAVY);
        gfx_text(5, y, labels[i], sel ? C_YELLOW : C_WHITE, 1, 0);
        gfx_text(124, y, values[i], sel ? C_YELLOW : C_GREY, 1, TXT_RIGHT);
    }
}

static void draw_gameover(Game *g)
{
    draw_play(g);
    draw_panel(10, 30, 108, 60);
    gfx_text(64, 38, "FIN DEL PARTIDO", C_RED, 1, TXT_CENTER | TXT_BOLD);
    gfx_printf(64, 56, C_WHITE, 1, TXT_CENTER, "GOLES  %d", g->m.goals);
    gfx_printf(64, 70, C_YELLOW, 2, TXT_CENTER | TXT_BOLD, "%lu", (unsigned long)g->m.points);
}

static void draw_name(Game *g)
{
    draw_stadium(g);
    gfx_darken(0, 0, SCR_W, SCR_H, 90);
    gfx_set_shade(256);
    gfx_text(64, 12, "¡NUEVO RÉCORD!", C_YELLOW, 1, TXT_CENTER | TXT_BOLD | TXT_OUTLINE);
    gfx_printf(64, 28, C_WHITE, 1, TXT_CENTER, "PUESTO %d  -  %lu PTS",
               ranking_position(&g->rank, g->m.points) + 1, (unsigned long)g->m.points);
    for (int i = 0; i < 3; i++) {
        int x = 34 + i * 22;
        char s[2] = { g->initials[i], 0 };
        int sel = i == g->name_pos;
        gfx_fill(x - 3, 52, 19, 26, sel ? C_NAVY : C_DARK);
        gfx_text(x, 56, s, sel ? C_YELLOW : C_WHITE, 3, TXT_BOLD);
        if (sel && ((g->frame / 10) & 1)) {
            gfx_text(x + 4, 44, "\x05", C_YELLOW, 1, 0);
            gfx_text(x + 4, 80, "\x06", C_YELLOW, 1, 0);
        }
    }
    gfx_text(64, 98, "JOYSTICK: LETRA", C_GREY, 1, TXT_CENTER);
    gfx_text(64, 110, "S1 OK   S2 ATRÁS", C_GREY, 1, TXT_CENTER);
}

static void draw_pause(Game *g)
{
    StateId real = g->st;
    g->st = g->paused_from;
    draw_play(g);
    g->st = real;
    draw_panel(24, 40, 80, 48);
    gfx_text(64, 46, "PAUSA", C_YELLOW, 2, TXT_CENTER | TXT_BOLD);
    gfx_text(64, 66, "CONTINUAR", g->menu_sel == 0 ? C_YELLOW : C_WHITE, 1, TXT_CENTER);
    gfx_text(64, 77, "SALIR", g->menu_sel == 1 ? C_YELLOW : C_WHITE, 1, TXT_CENTER);
}

void draw_state(Game *g)
{
    switch (g->st) {
    case ST_BOOT:     draw_boot(g); break;
    case ST_TITLE:    draw_title(g); break;
    case ST_MENU:     draw_menu(g); break;
    case ST_MUSIC:    draw_music(g); break;
    case ST_RANKING:  draw_ranking(g); break;
    case ST_OPTIONS:  draw_options(g); break;
    case ST_GAMEOVER: draw_gameover(g); break;
    case ST_NAME:     draw_name(g); break;
    case ST_PAUSE:    draw_pause(g); break;
    default:          draw_play(g); break;
    }
    gfx_set_shade(256);
    draw_overlays(g);
}
