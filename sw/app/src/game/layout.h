/*
 * layout.h - Geometría de la cancha en pantalla (pixeles).
 * Debe coincidir con assets/tools/build_assets.py.
 */
#ifndef LAYOUT_H
#define LAYOUT_H

#define CROWD_H       18      /* filas de público arriba de la pantalla */

#define GOAL_X        24      /* sprite del arco (80x48) */
#define GOAL_Y        16
#define GOAL_LINE_Y   62      /* línea de gol = pie de los postes */

/* boca del arco (por dentro de los postes y del travesaño) */
#define MOUTH_X0      28
#define MOUTH_X1      99
#define MOUTH_Y0      35
#define MOUTH_Y1      61
#define POST_L0       24      /* poste izquierdo: x 24..27 */
#define POST_R0       100     /* poste derecho:   x 100..103 */
#define BAR_Y0        31      /* travesaño:       y 31..34 */

#define SPOT_X        64      /* punto penal */
#define SPOT_Y        96

#define KEEPER_FOOT_Y 62      /* el arquero se para sobre la línea de gol */
#define REF_X         106     /* árbitro */
#define REF_Y         66

#endif
