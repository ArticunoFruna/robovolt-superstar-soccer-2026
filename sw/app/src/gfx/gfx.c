/*
 * gfx.c - Primitivas de dibujo sobre el framebuffer RGB565.
 */
#include "gfx/gfx.h"

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

/* alineado a 32 bytes (línea de caché) para copiarlo rápido al IP */
uint16_t fb[SCR_W * SCR_H] __attribute__((aligned(32)));

static int shade = 256;

/* ------------------------------------------------------------------ colores */
static inline uint16_t scale565(uint16_t c, int k)      /* k en 0..256 */
{
    int r = ((c >> 11) & 0x1F) * k >> 8;
    int g = ((c >> 5) & 0x3F) * k >> 8;
    int b = (c & 0x1F) * k >> 8;
    return (uint16_t)((r << 11) | (g << 5) | b);
}

uint16_t gfx_mix(uint16_t a, uint16_t b, int t)
{
    int ra = (a >> 11) & 0x1F, ga = (a >> 5) & 0x3F, ba = a & 0x1F;
    int rb = (b >> 11) & 0x1F, gb = (b >> 5) & 0x3F, bb = b & 0x1F;
    int r = ra + (((rb - ra) * t) >> 8);
    int g = ga + (((gb - ga) * t) >> 8);
    int bl = ba + (((bb - ba) * t) >> 8);
    return (uint16_t)((r << 11) | (g << 5) | bl);
}

/* ------------------------------------------------------------------ fondos */
void gfx_copy(const uint16_t *src)
{
    memcpy(fb, src, sizeof(fb));
}

void gfx_copy_rows(const uint16_t *src, int y0, int rows)
{
    memcpy(&fb[y0 * SCR_W], src, (size_t)rows * SCR_W * sizeof(uint16_t));
}

void gfx_blend_bg(const uint16_t *a, const uint16_t *b, int t)
{
    if (t <= 0)   { gfx_copy(a); return; }
    if (t >= 256) { gfx_copy(b); return; }
    for (int i = 0; i < SCR_W * SCR_H; i++)
        fb[i] = gfx_mix(a[i], b[i], t);
}

/* ------------------------------------------------------------------ sprites */
void gfx_set_shade(int level)
{
    shade = level;
}

void gfx_sprite(const Sprite *s, int x, int y, int flags)
{
    for (int j = 0; j < s->h; j++) {
        int py = y + j;
        if (py < 0 || py >= SCR_H)
            continue;
        const uint16_t *row = &s->px[j * s->w];
        uint16_t *dst = &fb[py * SCR_W];
        for (int i = 0; i < s->w; i++) {
            int px = x + i;
            if (px < 0 || px >= SCR_W)
                continue;
            uint16_t c = row[(flags & SPR_FLIPX) ? (s->w - 1 - i) : i];
            if (c == SPRITE_KEY)
                continue;
            dst[px] = (shade == 256) ? c : scale565(c, shade);
        }
    }
}

/* ------------------------------------------------------------------ primitivas */
void gfx_pixel(int x, int y, uint16_t c)
{
    if ((unsigned)x < SCR_W && (unsigned)y < SCR_H)
        fb[y * SCR_W + x] = c;
}

void gfx_fill(int x, int y, int w, int h, uint16_t c)
{
    for (int j = y; j < y + h; j++)
        for (int i = x; i < x + w; i++)
            gfx_pixel(i, j, c);
}

void gfx_rect(int x, int y, int w, int h, uint16_t c)
{
    gfx_fill(x, y, w, 1, c);
    gfx_fill(x, y + h - 1, w, 1, c);
    gfx_fill(x, y, 1, h, c);
    gfx_fill(x + w - 1, y, 1, h, c);
}

void gfx_line(int x0, int y0, int x1, int y1, uint16_t c)
{
    int dx = x1 > x0 ? x1 - x0 : x0 - x1, sx = x0 < x1 ? 1 : -1;
    int dy = y1 > y0 ? y0 - y1 : y1 - y0, sy = y0 < y1 ? 1 : -1;
    int err = dx + dy;
    for (;;) {                                  /* Bresenham */
        gfx_pixel(x0, y0, c);
        if (x0 == x1 && y0 == y1)
            break;
        int e2 = 2 * err;
        if (e2 >= dy) { err += dy; x0 += sx; }
        if (e2 <= dx) { err += dx; y0 += sy; }
    }
}

void gfx_darken(int x, int y, int w, int h, int level)
{
    for (int j = y; j < y + h; j++) {
        if ((unsigned)j >= SCR_H)
            continue;
        for (int i = x; i < x + w; i++)
            if ((unsigned)i < SCR_W)
                fb[j * SCR_W + i] = scale565(fb[j * SCR_W + i], level);
    }
}

void gfx_shadow(int cx, int cy, int rx, int ry)
{
    for (int j = -ry; j <= ry; j++)
        for (int i = -rx; i <= rx; i++)
            if (i * i * ry * ry + j * j * rx * rx <= rx * rx * ry * ry)
                gfx_darken(cx + i, cy + j, 1, 1, 150);
}

void gfx_fade(int level)
{
    if (level >= 256)
        return;
    for (int i = 0; i < SCR_W * SCR_H; i++)
        fb[i] = scale565(fb[i], level);
}

/* ------------------------------------------------------------------ texto */
#define CH_W 6
#define CH_ACUTE    1
#define CH_TILDE    2
#define CH_DIERESIS 3

/* Decodifica un carácter UTF-8: índice en font5x7 y marca (acento) */
static const char *next_glyph(const char *s, int *idx, int *mark)
{
    unsigned char c = (unsigned char)*s++;
    *mark = 0;
    if (c < 0x80) {
        *idx = c;
        return s;
    }
    unsigned char d = (unsigned char)*s;
    if (d)
        s++;
    if (c == 0xC2) {
        *idx = d == 0xA1 ? 128 : d == 0xBF ? 129 : d == 0xB0 ? 130 : '?';
        return s;
    }
    if (c == 0xC3) {
        d &= ~0x20;                         /* minúscula -> mayúscula */
        switch (d) {
        case 0x81: *idx = 'A'; *mark = CH_ACUTE; break;
        case 0x89: *idx = 'E'; *mark = CH_ACUTE; break;
        case 0x8D: *idx = 'I'; *mark = CH_ACUTE; break;
        case 0x93: *idx = 'O'; *mark = CH_ACUTE; break;
        case 0x9A: *idx = 'U'; *mark = CH_ACUTE; break;
        case 0x91: *idx = 'N'; *mark = CH_TILDE; break;
        case 0x9C: *idx = 'U'; *mark = CH_DIERESIS; break;
        default:   *idx = '?'; break;
        }
        return s;
    }
    *idx = '?';
    return s;
}

static void put_block(int x, int y, int scale, uint16_t c)
{
    gfx_fill(x, y, scale, scale, c);
}

static void draw_glyph(int x, int y, int idx, int mark, uint16_t c, int scale, int bold)
{
    if (idx >= 'a' && idx <= 'z')
        idx -= 32;
    const uint8_t *rows = font5x7[idx];
    for (int r = 0; r < 7; r++)
        for (int k = 0; k < 5; k++)
            if (rows[r] & (0x10 >> k)) {
                put_block(x + k * scale, y + r * scale, scale, c);
                if (bold)
                    put_block(x + (k + 1) * scale, y + r * scale, scale, c);
            }
    /* acentos encima de la letra (fila -2 y -1) */
    static const int8_t acute[][2] = {{3, -2}, {2, -1}};
    static const int8_t tilde[][2] = {{1, -2}, {4, -2}, {0, -1}, {2, -1}, {3, -1}};
    static const int8_t dier[][2]  = {{1, -1}, {3, -1}};
    const int8_t (*m)[2] = 0;
    int n = 0;
    if (mark == CH_ACUTE)    { m = acute; n = 2; }
    if (mark == CH_TILDE)    { m = tilde; n = 5; }
    if (mark == CH_DIERESIS) { m = dier;  n = 2; }
    for (int i = 0; i < n; i++)
        put_block(x + m[i][0] * scale, y + m[i][1] * scale, scale, c);
}

int gfx_text_width(const char *s, int scale, int flags)
{
    int n = 0, idx, mark;
    while (*s) {
        s = next_glyph(s, &idx, &mark);
        n++;
    }
    int w = n * CH_W * scale;
    if (flags & TXT_BOLD)
        w += n * scale;
    return w > 0 ? w - scale : 0;
}

static void text_pass(int x, int y, const char *s, uint16_t c, int scale, int bold)
{
    int idx, mark;
    while (*s) {
        s = next_glyph(s, &idx, &mark);
        draw_glyph(x, y, idx, mark, c, scale, bold);
        x += (CH_W + (bold ? 1 : 0)) * scale;
    }
}

int gfx_text(int x, int y, const char *s, uint16_t c, int scale, int flags)
{
    int w = gfx_text_width(s, scale, flags);
    int bold = (flags & TXT_BOLD) != 0;
    if (flags & TXT_CENTER)
        x -= w / 2;
    else if (flags & TXT_RIGHT)
        x -= w;
    if (flags & TXT_OUTLINE) {
        static const int8_t d[8][2] = {{-1, 0}, {1, 0}, {0, -1}, {0, 1}, {-1, -1}, {1, -1}, {-1, 1}, {1, 1}};
        for (int i = 0; i < 8; i++)
            text_pass(x + d[i][0], y + d[i][1], s, C_BLACK, scale, bold);
    } else if (flags & TXT_SHADOW) {
        text_pass(x + 1, y + 1, s, C_BLACK, scale, bold);
    }
    text_pass(x, y, s, c, scale, bold);
    return x + w;
}

int gfx_printf(int x, int y, uint16_t c, int scale, int flags, const char *fmt, ...)
{
    char buf[64];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    return gfx_text(x, y, buf, c, scale, flags);
}
