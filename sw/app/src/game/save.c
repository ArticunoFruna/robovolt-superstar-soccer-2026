/*
 * save.c - Persistencia en la SD con archivos de texto (fáciles de revisar en
 * el PC). Si no hay SD el juego funciona igual, solo que no recuerda nada.
 */
#include "game/save.h"

#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "hal/hal.h"

#define CFG_PATH  "0:/RV_CFG.TXT"
#define RANK_PATH "0:/RV_RANK.CSV"

/* ------------------------------------------------------------------ configuración */
typedef struct {
    const char *key;
    size_t offset;
} CfgField;

#define F(k, m) { k, offsetof(Settings, m) }
static const CfgField fields[] = {
    F("dificultad", difficulty), F("audio_directo", audio_direct), F("fps", show_fps),
    F("lcd_sck_half", lcd_speed), F("invertir_y", invert_y), F("invertir_tilt", invert_tilt),
    F("cancion", song), F("luz_baja", light_low), F("luz_alta", light_high),
    F("volumen", volume), F("tempo", tempo),
};
#define NFIELDS (sizeof(fields) / sizeof(fields[0]))

void settings_default(Settings *s)
{
    s->difficulty = 1;
    s->audio_direct = 0;
    s->show_fps = 0;
    s->lcd_speed = 2;           /* 25 MHz */
    s->invert_y = 0;
    s->invert_tilt = 0;
    s->song = 0;
    s->light_low = 6;           /* tapar el sensor con la mano -> noche */
    s->light_high = 15;
    s->tempo = 100;
    s->volume = 60;             /* fijo; "POT" en opciones = potenciómetro 1 */
}

int settings_load(Settings *s)
{
    char buf[512];
    uint32_t len;
    settings_default(s);
    if (hal_file_read(CFG_PATH, buf, sizeof(buf) - 1, &len) != 0)
        return -1;
    buf[len] = 0;
    for (char *line = strtok(buf, "\r\n"); line; line = strtok(NULL, "\r\n")) {
        char *eq = strchr(line, '=');
        if (!eq)
            continue;
        *eq = 0;
        for (size_t i = 0; i < NFIELDS; i++)
            if (strcmp(line, fields[i].key) == 0)
                *(int *)((char *)s + fields[i].offset) = atoi(eq + 1);
    }
    if (s->tempo < 50 || s->tempo > 150)
        s->tempo = 100;
    if (s->lcd_speed < 1 || s->lcd_speed > 16)
        s->lcd_speed = 2;
    return 0;
}

int settings_save(const Settings *s)
{
    char buf[512];
    int n = 0;
    for (size_t i = 0; i < NFIELDS; i++)
        n += snprintf(buf + n, sizeof(buf) - n, "%s=%d\r\n", fields[i].key,
                      *(const int *)((const char *)s + fields[i].offset));
    return hal_file_write(CFG_PATH, buf, (uint32_t)n);
}

/* ------------------------------------------------------------------ ranking */
void ranking_default(Ranking *r)
{
    static const RankEntry seed[] = {          /* para que no parta vacío */
        { "ACR", 1500, 10 }, { "VLT", 1000, 7 }, { "UC ", 600, 4 }, { "SEP", 300, 2 },
    };
    memset(r, 0, sizeof(*r));
    for (size_t i = 0; i < sizeof(seed) / sizeof(seed[0]); i++)
        r->e[r->n++] = seed[i];
}

int ranking_load(Ranking *r)
{
    char buf[1024];
    uint32_t len;
    if (hal_file_read(RANK_PATH, buf, sizeof(buf) - 1, &len) != 0) {
        ranking_default(r);
        return -1;
    }
    buf[len] = 0;
    memset(r, 0, sizeof(*r));
    for (char *line = strtok(buf, "\r\n"); line && r->n < RANK_N; line = strtok(NULL, "\r\n")) {
        char name[8] = "";
        unsigned long pts = 0;
        unsigned goals = 0;
        if (sscanf(line, "%3[^,],%lu,%u", name, &pts, &goals) >= 2) {
            RankEntry *e = &r->e[r->n++];
            snprintf(e->name, sizeof(e->name), "%s", name);
            e->points = (uint32_t)pts;
            e->goals = (uint16_t)goals;
        }
    }
    return 0;
}

int ranking_save(const Ranking *r)
{
    char buf[1024];
    int n = 0;
    for (int i = 0; i < r->n; i++)
        n += snprintf(buf + n, sizeof(buf) - n, "%s,%lu,%u\r\n", r->e[i].name,
                      (unsigned long)r->e[i].points, (unsigned)r->e[i].goals);
    return hal_file_write(RANK_PATH, buf, (uint32_t)n);
}

int ranking_position(const Ranking *r, uint32_t points)
{
    if (points == 0)
        return -1;
    for (int i = 0; i < r->n; i++)
        if (points > r->e[i].points)
            return i;
    return r->n < RANK_N ? r->n : -1;
}

int ranking_insert(Ranking *r, const char *name, uint32_t points, uint16_t goals)
{
    int pos = ranking_position(r, points);
    if (pos < 0)
        return -1;
    int last = r->n < RANK_N ? r->n : RANK_N - 1;
    memmove(&r->e[pos + 1], &r->e[pos], (size_t)(last - pos) * sizeof(RankEntry));
    snprintf(r->e[pos].name, sizeof(r->e[pos].name), "%s", name);
    r->e[pos].points = points;
    r->e[pos].goals = goals;
    if (r->n < RANK_N)
        r->n++;
    return pos;
}
