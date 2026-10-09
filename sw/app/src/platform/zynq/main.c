/*
 * main.c - RoboVolt Penales 2026 en la Zybo Z7-10.
 *
 * Bucle principal a 60 Hz: el timer del juego marca cada cuadro; en cada uno
 * se leen las entradas, se actualiza el estado, se dibuja en DDR y se entrega
 * el frame al IP rv_lcd, que lo envía por SPI en paralelo mientras la CPU ya
 * prepara el siguiente.
 */
#include "audio/music.h"
#include "game/console.h"
#include "game/game.h"
#include "gfx/gfx.h"
#include "platform/zynq/board.h"

static Game game;

int main(void)
{
    board_init();
    music_init();                       /* catálogo de canciones + tick de 1 ms */
    game_init(&game, board_seed());
    hal_log("Escribe 'ayuda' para ver los comandos.\r\nrobovolt> ");

    RawInput raw;
    uint32_t fps_t0 = hal_millis(), fps_f0 = board_lcd_frames();

    for (;;) {
        uint32_t ticks;
        while ((ticks = board_take_ticks()) == 0) {
            hal_read_raw(&raw);
            console_poll(&game, &raw);  /* la consola se atiende mientras se espera */
        }
        if (ticks > 3)
            ticks = 3;                  /* si se atrasó, no intenta ponerse al día de golpe */
        uint32_t t0 = hal_micros();
        while (ticks--) {
            hal_read_raw(&raw);
            game_update(&game, &raw);
        }
        uint32_t t1 = hal_micros();
        game_draw(&game);
        uint32_t t2 = hal_micros();
        hal_present(fb);
        uint32_t t3 = hal_micros();
        /* promedios móviles para el comando 'estado' de la consola */
        game.us_update  += ((int32_t)(t1 - t0) - (int32_t)game.us_update) / 16;
        game.us_draw    += ((int32_t)(t2 - t1) - (int32_t)game.us_draw) / 16;
        game.us_present += ((int32_t)(t3 - t2) - (int32_t)game.us_present) / 16;

        if (hal_millis() - fps_t0 >= 1000) {
            uint32_t f = board_lcd_frames();
            game.fps = f - fps_f0;
            fps_f0 = f;
            fps_t0 += 1000;
        }
    }
    return 0;
}
