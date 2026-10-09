/* console.h - Comandos por UART */
#ifndef CONSOLE_H
#define CONSOLE_H

#include "game/game.h"

void console_poll(Game *g, const RawInput *raw);

#endif
