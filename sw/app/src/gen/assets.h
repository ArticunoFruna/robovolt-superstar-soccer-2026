/* Archivo generado por assets/tools/build_assets.py: no editar a mano. */
#ifndef ASSETS_H
#define ASSETS_H

#include <stdint.h>

/* Sprite RGB565; el color 0xF81F (magenta) es transparente */
typedef struct {
    uint16_t w, h;
    const uint16_t *px;
} Sprite;

#define SPRITE_KEY 0xF81F
#define ASSET_CROWD_H 18

extern const uint16_t bg_day[16384];
extern const uint16_t bg_night[16384];
extern const uint16_t crowd_jump_day[2304];
extern const uint16_t crowd_jump_night[2304];
extern const Sprite spr_kicker_run[4];   /* 16x24 */
extern const Sprite spr_kicker_kick_n;   /* 16x24 */
extern const Sprite spr_kicker_kick_ne;   /* 16x24 */
extern const Sprite spr_kicker_kick_nw;   /* 16x24 */
extern const Sprite spr_kicker_cele[4];   /* 16x24 */
extern const Sprite spr_keeper_east[5];   /* 24x24 */
extern const Sprite spr_keeper_west[5];   /* 24x24 */
extern const Sprite spr_referee;   /* 13x24 */
extern const Sprite spr_ref_card;   /* 16x24 */
extern const Sprite spr_ball8[3];   /* 8x8 */
extern const Sprite spr_ball6;   /* 6x6 */
extern const Sprite spr_ball4;   /* 4x4 */
extern const Sprite spr_logo_big;   /* 51x76 */
extern const Sprite spr_logo_small;   /* 15x22 */
extern const Sprite spr_title;   /* 119x70 */
extern const uint8_t font5x7[131][7];   /* 0..127 ASCII, 128 ¡, 129 ¿, 130 ° */

#endif
