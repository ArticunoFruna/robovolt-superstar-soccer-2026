/* Archivo generado por assets/tools/build_songs.py: no editar a mano. */
#ifndef SONGS_H
#define SONGS_H

#include <stdint.h>

typedef struct {
    const char *name;
    const uint8_t *data;
    uint32_t len;
} BuiltinSong;

extern const BuiltinSong songs_builtin[];
extern const int songs_builtin_count;

#endif
