/* host.h - Estado del simulador de PC */
#ifndef HOST_H
#define HOST_H

#include <stdint.h>
#include "hal/hal.h"

typedef struct {
    uint32_t ms;            /* tiempo simulado */
    uint32_t frame;
    uint32_t presented;
    RawInput raw;
    Sensors  sens;
    uint8_t  led[3];
    int      lcd_speed;
    char     out_dir[256];
    char     sd_dir[256];
    int      read_only_sd;
    int      dump_every;    /* 0 = no guardar cuadros */
    uint32_t dump_index;
    uint16_t last_frame[128 * 128];
} HostState;

extern HostState host;

void host_snapshot(const char *name);
void host_audio_open(const char *path);
void host_audio_close(void);
void host_audio_ms(void);

#endif
