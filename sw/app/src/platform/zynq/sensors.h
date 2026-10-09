/* sensors.h - OPT3001 (luz) y TMP006 (temperatura) por AXI IIC */
#ifndef SENSORS_H
#define SENSORS_H

#include "xil_types.h"

int  sensors_init(UINTPTR iic_base, int low_lux, int high_lux);   /* bit0 OPT, bit1 TMP */
void sensors_set_light_thresholds(int low_lux, int high_lux);
int  sensors_read_lux(int *lux);
int  sensors_read_temp(int *temp_c10);

#endif
