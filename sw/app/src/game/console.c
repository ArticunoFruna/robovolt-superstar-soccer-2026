/*
 * console.c - Consola por UART (115200 baudios) para configurar el juego en
 * vivo desde el PC (actividad AO3: parámetros del hardware desde la consola).
 *
 *   ayuda               lista de comandos
 *   musica              lista las canciones (internas y de la SD)
 *   musica N            carga la canción N en el sintetizador
 *   vol N | vol pot     volumen fijo (0..100 %) o por el potenciómetro 1
 *   tempo N             velocidad de la música (50..150 %)
 *   audio mezcla|directo  modo del IP rv_audio
 *   lcd N               velocidad del SPI de la pantalla: SCK = 50/N MHz
 *   bgr 0|1             orden de color del panel (registro MADCTL)
 *   offset X Y          desfase de la imagen dentro de la GRAM del panel
 *   fps                 muestra/oculta los FPS en pantalla
 *   sensores            valores de joystick, acelerómetro, micrófono, luz, temp.
 *   luz BAJO ALTO       umbrales del OPT3001 en lux (registros 0x02 y 0x03)
 *   dificultad N        0 fácil, 1 normal, 2 difícil
 *   ranking             top 10
 *   estado              estado del juego y rendimiento
 */
#include "game/console.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "audio/music.h"

static char line[64];
static int  len;

static void cmd_help(void)
{
    hal_log("Comandos: ayuda | musica [N] | vol N|pot | tempo N | audio mezcla|directo | lcd N | bgr 0|1 | offset X Y | fps |\r\n"
            "          sensores | luz BAJO ALTO | dificultad N | ranking | estado\r\n");
}

static void cmd_music(Game *g, const char *arg)
{
    if (!*arg) {
        for (int i = 0; i < music_count(); i++)
            hal_log("%c%2d  %s%s\r\n", i == music_current() ? '>' : ' ', i, music_name(i),
                    music_is_sd(i) ? "  (SD)" : "");
        return;
    }
    int n = atoi(arg);
    if (music_play(n) == 0) {
        g->cfg.song = n;
        settings_save(&g->cfg);
        char msg[40];
        snprintf(msg, sizeof(msg), "\x02 %.20s", music_name(n));
        game_toast(g, msg);
    } else {
        hal_log("No existe la canción %d\r\n", n);
    }
}

static void execute(Game *g, const RawInput *raw, char *cmd)
{
    char *arg = strchr(cmd, ' ');
    if (arg)
        *arg++ = 0;
    else
        arg = cmd + strlen(cmd);

    if (!strcmp(cmd, "ayuda") || !strcmp(cmd, "h") || !strcmp(cmd, "?")) {
        cmd_help();
    } else if (!strcmp(cmd, "musica") || !strcmp(cmd, "m")) {
        cmd_music(g, arg);
    } else if (!strcmp(cmd, "audio")) {
        g->cfg.audio_direct = !strcmp(arg, "directo");
        game_apply_settings(g);
        hal_log("Audio en modo %s\r\n", g->cfg.audio_direct ? "DIRECTO" : "MEZCLA");
    } else if (!strcmp(cmd, "lcd")) {
        int n = atoi(arg);
        if (n >= 1 && n <= 16) {
            g->cfg.lcd_speed = n;
            game_apply_settings(g);
            hal_log("SPI de la pantalla: %d.%d MHz\r\n", 50 / n, (500 / n) % 10);
        } else {
            hal_log("Uso: lcd N  (1..16, SCK = 50/N MHz)\r\n");
        }
    } else if (!strcmp(cmd, "vol")) {
        if (!strcmp(arg, "pot")) {
            g->cfg.volume = -1;
            hal_log("Volumen: potenciómetro 1\r\n");
        } else if (*arg) {
            int v = atoi(arg);
            g->cfg.volume = v < 0 ? 0 : (v > 100 ? 100 : v);
            hal_log("Volumen fijo: %d%%\r\n", g->cfg.volume);
        } else {
            hal_log("Volumen: %s (maestro %u/255)\r\n", g->cfg.volume < 0 ? "potenciómetro" : "fijo",
                    (unsigned)g->volume);
        }
        g->vol_overlay = 90;
        settings_save(&g->cfg);
    } else if (!strcmp(cmd, "tempo")) {
        int t = atoi(arg);
        if (t >= 50 && t <= 150) {
            g->cfg.tempo = t;
            settings_save(&g->cfg);
        }
        hal_log("Tempo de la música: %d%%\r\n", g->cfg.tempo);
    } else if (!strcmp(cmd, "bgr")) {
        hal_lcd_set_bgr(atoi(arg));
        hal_log("Orden de color: %s\r\n", atoi(arg) ? "BGR" : "RGB");
    } else if (!strcmp(cmd, "offset")) {
        int x = 2, y = 1;
        sscanf(arg, "%d %d", &x, &y);
        hal_lcd_set_offset(x, y);
        hal_log("Desfase del panel: x=%d y=%d\r\n", x, y);
    } else if (!strcmp(cmd, "fps")) {
        g->cfg.show_fps = !g->cfg.show_fps;
    } else if (!strcmp(cmd, "sensores") || !strcmp(cmd, "s")) {
        hal_log("joy %4u %4u | acc %4u %4u %4u | mic %4u (p2p %u) | pot %4u %4u\r\n",
                raw->adc[0], raw->adc[1], raw->adc[2], raw->adc[3], raw->adc[4],
                raw->adc[5], raw->mic_p2p, raw->adc[6], raw->adc[7]);
        hal_log("botones 0x%x | luz %d lux (%s) | temp %d.%d C | chanfle %d%% | presión %d%%\r\n",
                raw->buttons, g->sens.lux, g->sens.dark ? "noche" : "día",
                g->sens.temp_c10 / 10, g->sens.temp_c10 % 10,
                (int)(g->in.tilt * 100), (int)(g->in.mic * 100));
    } else if (!strcmp(cmd, "luz")) {
        int lo = 0, hi = 0;
        if (sscanf(arg, "%d %d", &lo, &hi) == 2 && lo > 0 && hi > lo) {
            g->cfg.light_low = lo;
            g->cfg.light_high = hi;
            game_apply_settings(g);
            settings_save(&g->cfg);
            hal_log("Umbrales del OPT3001: noche < %d lux, día > %d lux\r\n", lo, hi);
        } else {
            hal_log("Uso: luz BAJO ALTO  (ej: luz 25 60)\r\n");
        }
    } else if (!strcmp(cmd, "dificultad")) {
        g->cfg.difficulty = atoi(arg) % 3;
        settings_save(&g->cfg);
    } else if (!strcmp(cmd, "ranking")) {
        for (int i = 0; i < g->rank.n; i++)
            hal_log("%2d. %s %6lu  (%u goles)\r\n", i + 1, g->rank.e[i].name,
                    (unsigned long)g->rank.e[i].points, g->rank.e[i].goals);
    } else if (!strcmp(cmd, "estado")) {
        hal_log("estado %s | %lu FPS | SPI LCD %d.%d MHz | canción %d | t=%lu ms\r\n",
                game_state_name(g->st), (unsigned long)g->fps, 50 / g->cfg.lcd_speed,
                (500 / g->cfg.lcd_speed) % 10, music_current(), (unsigned long)hal_millis());
        hal_log("CPU por cuadro: lógica %lu us, dibujo %lu us, copia al IP %lu us\r\n",
                (unsigned long)g->us_update, (unsigned long)g->us_draw, (unsigned long)g->us_present);
    } else if (*cmd) {
        hal_log("Comando desconocido: %s (escribe 'ayuda')\r\n", cmd);
    }
}

void console_poll(Game *g, const RawInput *raw)
{
    int c;
    while ((c = hal_uart_getc()) >= 0) {
        if (c == '\r' || c == '\n') {
            hal_log("\r\n");
            line[len] = 0;
            execute(g, raw, line);
            len = 0;
            hal_log("robovolt> ");
        } else if ((c == 8 || c == 127) && len > 0) {
            len--;
            hal_log("\b \b");
        } else if (c >= ' ' && c < 127 && len < (int)sizeof(line) - 1) {
            line[len++] = (char)c;
            hal_log("%c", c);
        }
    }
}
