/* board.h - Arranque de la Zybo y funciones propias de la plataforma */
#ifndef BOARD_H
#define BOARD_H

#include <stdint.h>
#include "hal/hal.h"

int      board_init(void);
uint32_t board_take_ticks(void);    /* ticks de 60 Hz pendientes (y los consume) */
uint32_t board_lcd_frames(void);    /* frames que el IP terminó de enviar */
uint32_t board_seed(void);

#endif
