/*
 * gfx.h - Dibujo en el framebuffer de 128x128 RGB565.
 *
 * Todo se dibuja primero en 'fb' (en DDR, con caché) y al final del cuadro
 * hal_present() lo copia al IP rv_lcd, que lo envía a la pantalla por SPI.
 */
#ifndef GFX_H
#define GFX_H

#include <stdint.h>
#include "gen/assets.h"

#define SCR_W 128
#define SCR_H 128

/* color RGB565 a partir de componentes de 8 bits */
#define RGB565(r, g, b) ((uint16_t)((((r) & 0xF8) << 8) | (((g) & 0xFC) << 3) | ((b) >> 3)))

#define C_BLACK   RGB565(0, 0, 0)
#define C_WHITE   RGB565(255, 255, 255)
#define C_RED     RGB565(206, 17, 38)
#define C_NAVY    RGB565(24, 44, 120)
#define C_BLUE    RGB565(40, 90, 220)
#define C_YELLOW  RGB565(255, 214, 40)
#define C_GREEN   RGB565(60, 200, 60)
#define C_ORANGE  RGB565(255, 140, 20)
#define C_GREY    RGB565(130, 130, 130)
#define C_DARK    RGB565(20, 20, 30)

extern uint16_t fb[SCR_W * SCR_H];

/* fondos */
void gfx_copy(const uint16_t *src);
void gfx_blend_bg(const uint16_t *a, const uint16_t *b, int t256);   /* t = 0 -> a */
void gfx_copy_rows(const uint16_t *src, int y0, int rows);           /* filas sueltas */

/* sprites (flags) */
#define SPR_FLIPX 0x01
void gfx_sprite(const Sprite *s, int x, int y, int flags);
void gfx_set_shade(int level256);       /* 256 = normal, menos = más oscuro (noche) */

/* primitivas */
void gfx_pixel(int x, int y, uint16_t c);
void gfx_fill(int x, int y, int w, int h, uint16_t c);
void gfx_rect(int x, int y, int w, int h, uint16_t c);
void gfx_line(int x0, int y0, int x1, int y1, uint16_t c);
void gfx_darken(int x, int y, int w, int h, int level256);         /* oscurece una zona */
void gfx_shadow(int cx, int cy, int rx, int ry);                    /* sombra elíptica */
void gfx_fade(int level256);                                        /* todo el cuadro */
uint16_t gfx_mix(uint16_t a, uint16_t b, int t256);

/* texto (fuente 5x7, celdas de 6x9) */
#define TXT_SHADOW  0x01
#define TXT_OUTLINE 0x02
#define TXT_CENTER  0x04
#define TXT_BOLD    0x08
#define TXT_RIGHT   0x10
int gfx_text(int x, int y, const char *s, uint16_t c, int scale, int flags);
int gfx_text_width(const char *s, int scale, int flags);
int gfx_printf(int x, int y, uint16_t c, int scale, int flags, const char *fmt, ...);

#endif
