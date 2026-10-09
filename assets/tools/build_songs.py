#!/usr/bin/env python3
"""Genera la música de RoboVolt 2026.

1. Convierte las 5 melodías de la versión 2024 (assets/raw/legacy_2024/melody.c,
   formato de robsoncouto/arduino-songs: pares {nota, divisor}) a archivos MIDI.
2. Compone el "Himno RoboVolt": melodía + bajo + arpegio + batería, para
   aprovechar las 3 voces tonales y la de ruido del IP rv_audio.

Salida:
  sd/MUSIC/*.MID              (copiar a la carpeta MUSIC de la tarjeta SD)
  sw/app/src/gen/songs.c/.h   (canciones internas: himno + tema ISSD)

Uso: python3 assets/tools/build_songs.py
"""
import os
import re
import struct

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), '..', '..'))
LEGACY = os.path.join(ROOT, 'assets', 'raw', 'legacy_2024')
SD_DIR = os.path.join(ROOT, 'sd', 'MUSIC')
GEN = os.path.join(ROOT, 'sw', 'app', 'src', 'gen')
TPQ = 480                                   # ticks por negra


# ---------------------------------------------------------------- escritor MIDI
def vlq(n):
    out = [n & 0x7F]
    n >>= 7
    while n:
        out.insert(0, (n & 0x7F) | 0x80)
        n >>= 7
    return bytes(out)


def track_bytes(events, name=None):
    """events: lista de (tick_abs, bytes_del_mensaje)."""
    data = b''
    if name:
        nb = name.encode('latin-1', 'replace')
        data += vlq(0) + b'\xFF\x03' + vlq(len(nb)) + nb
    last = 0
    for t, msg in sorted(events, key=lambda e: (e[0], 0 if (e[1][0] & 0xF0) == 0x80 else 1)):
        data += vlq(t - last) + msg
        last = t
    data += vlq(0) + b'\xFF\x2F\x00'
    return b'MTrk' + struct.pack('>I', len(data)) + data


def midi_file(tracks):
    head = b'MThd' + struct.pack('>IHHH', 6, 1 if len(tracks) > 1 else 0, len(tracks), TPQ)
    return head + b''.join(tracks)


def tempo_event(bpm):
    us = int(60_000_000 / bpm)
    return (0, b'\xFF\x51\x03' + us.to_bytes(3, 'big'))


def note(ch, t, dur, n, vel=100):
    return [(t, bytes([0x90 | ch, n, vel])), (t + dur, bytes([0x80 | ch, n, 0]))]


def program(ch, prog):
    return (0, bytes([0xC0 | ch, prog]))


# ---------------------------------------------------------------- melodías 2024
def note_numbers():
    """NOTE_C4 -> número MIDI, a partir de las frecuencias de melody.h."""
    names = {}
    for name, hz in re.findall(r'#define\s+(NOTE_\w+)\s+(\d+)', open(os.path.join(LEGACY, 'melody.h')).read()):
        import math
        names[name] = int(round(69 + 12 * math.log2(int(hz) / 440.0)))
    names['REST'] = None
    return names


def legacy_songs():
    src = open(os.path.join(LEGACY, 'melody.c')).read()
    nn = note_numbers()
    songs = []
    for m in re.finditer(r'static const int (\w+)_notes\[\]\s*=\s*\{(.*?)\};', src, re.S):
        key, body = m.group(1), m.group(2)
        body = re.sub(r'//.*', '', body)
        toks = [t for t in re.split(r'[,\s]+', body) if t]
        meta = re.search(r'const MelodyData \w+ = \{[^}]*?\.notes\s*=\s*' + key + r'_notes.*?\.tempo\s*=\s*(\d+).*?\.name\s*=\s*"([^"]+)"', src, re.S)
        tempo, title = int(meta.group(1)), meta.group(2)
        events = [tempo_event(tempo), program(0, 80)]      # 80 = lead cuadrada
        t = 0
        whole = TPQ * 4
        for i in range(0, len(toks) - 1, 2):
            n, div = nn.get(toks[i]), int(toks[i + 1])
            dur = whole // abs(div)
            if div < 0:
                dur = dur * 3 // 2                         # nota con puntillo
            if n is not None:
                events += note(0, t, int(dur * 0.9), n)    # 90 % sonando, 10 % pausa
            t += dur
        songs.append((key, title, midi_file([track_bytes(events, title)])))
    return songs


# ---------------------------------------------------------------- himno RoboVolt
def robovolt_anthem():
    """Original para el juego: 16 compases a 140 BPM en Do mayor."""
    Q, E, H = TPQ, TPQ // 2, TPQ * 2
    D = Q * 3 // 2            # negra con puntillo
    W = TPQ * 4
    n = {'C4': 60, 'D4': 62, 'E4': 64, 'F4': 65, 'G4': 67, 'A4': 69, 'B4': 71,
         'C5': 72, 'D5': 74, 'E5': 76, 'F5': 77, 'G5': 79, 'A5': 81, 'B5': 83,
         'C6': 84, 'D6': 86, 'E6': 88, 'r': None}
    # melodía: (nota, duración)
    lead_a = [('G5', Q), ('E5', E), ('G5', E), ('C6', Q), ('B5', E), ('A5', E),
              ('G5', D), ('D5', E), ('G5', H),
              ('A5', Q), ('C6', E), ('B5', E), ('A5', Q), ('E5', Q),
              ('F5', Q), ('A5', E), ('G5', E), ('F5', Q), ('C5', Q),
              ('E5', E), ('G5', E), ('C6', Q), ('E6', Q), ('D6', E), ('C6', E),
              ('B5', Q), ('G5', Q), ('D6', H),
              ('C6', Q), ('A5', Q), ('B5', Q), ('D6', Q),
              ('C6', D), ('G5', E), ('C6', H)]
    lead_b = [('E5', E), ('E5', E), ('E5', Q), ('D5', E), ('E5', E), ('G5', Q),
              ('G5', E), ('F5', E), ('E5', Q), ('D5', H),
              ('C5', E), ('C5', E), ('C5', Q), ('E5', E), ('A5', E), ('G5', Q),
              ('F5', E), ('E5', E), ('D5', Q), ('G4', H),
              ('E5', E), ('E5', E), ('E5', Q), ('D5', E), ('E5', E), ('G5', Q),
              ('A5', E), ('G5', E), ('E5', Q), ('C5', H),
              ('D5', E), ('E5', E), ('F5', Q), ('E5', E), ('D5', E), ('B4', Q),
              ('C5', W)]
    chords_a = ['C', 'G', 'Am', 'F', 'C', 'G', 'FG', 'C']
    chords_b = ['C', 'G', 'Am', 'G', 'C', 'Am', 'FG', 'C']
    triad = {'C': (48, 60, 64, 67), 'G': (43, 55, 59, 62), 'Am': (45, 57, 60, 64),
             'F': (41, 53, 57, 60)}

    lead, bass, arp, drums = [], [], [], []
    t = 0
    for part in (lead_a, lead_b):
        for name, d in part:
            if n[name] is not None:
                lead += note(0, t, int(d * 0.92), n[name], 110)
            t += d
    total = t

    bar = 0
    for chords in (chords_a, chords_b):
        for c in chords:
            t0 = bar * W
            halves = ['F', 'G'] if c == 'FG' else [c, c]     # medio compás por acorde
            for h, ch in enumerate(halves):
                root, a, b, cc = triad[ch]
                for k in range(2):                          # bajo: raíz - octava
                    tt = t0 + h * H + k * Q
                    bass += note(1, tt, Q - 40, root + (12 if k else 0), 105)
                for k in range(4):                          # arpegio en corcheas
                    tt = t0 + h * H + k * E
                    arp += note(2, tt, E - 30, (a, b, cc, b)[k], 70)
            for k in range(8):                              # batería
                tt = t0 + k * E
                if k in (0, 4):
                    drums += note(9, tt, E // 2, 36, 120)  # bombo
                if k in (2, 6):
                    drums += note(9, tt, E // 2, 38, 110)  # caja
                drums += note(9, tt, E // 4, 42, 70)       # hi-hat
            bar += 1
    assert bar * W == total, (bar * W, total)

    tracks = [
        track_bytes([tempo_event(140), program(0, 80)] + lead, 'Himno RoboVolt'),
        track_bytes([program(1, 33)] + bass, 'Bajo'),
        track_bytes([program(2, 81)] + arp, 'Arpegio'),
        track_bytes(drums, 'Bateria'),
    ]
    return midi_file(tracks)


# ---------------------------------------------------------------- salida
def c_array(name, data):
    lines = [f'static const uint8_t {name}[{len(data)}] = {{']
    for i in range(0, len(data), 20):
        lines.append('    ' + ', '.join(f'0x{b:02X}' for b in data[i:i + 20]) + ',')
    lines.append('};\n')
    return '\n'.join(lines)


def main():
    os.makedirs(SD_DIR, exist_ok=True)
    os.makedirs(GEN, exist_ok=True)
    anthem = robovolt_anthem()
    legacy = legacy_songs()
    files = {'HIMNO_ROBOVOLT.MID': anthem}
    sd_names = {'mii': 'MII_CHANNEL.MID', 'song_of_storms': 'SONG_OF_STORMS.MID',
                'issd': 'ISSD_THEME.MID', 'keyboard_cat': 'KEYBOARD_CAT.MID',
                'pulo_da_gaita': 'PULO_DA_GAITA.MID'}
    for key, title, data in legacy:
        files[sd_names[key]] = data
    internal = {'HIMNO_ROBOVOLT.MID', 'ISSD_THEME.MID'}       # ya vienen dentro del juego
    for fname in internal:
        if os.path.exists(os.path.join(SD_DIR, fname)):
            os.remove(os.path.join(SD_DIR, fname))
    for fname, data in files.items():
        if fname in internal:
            continue
        with open(os.path.join(SD_DIR, fname), 'wb') as f:
            f.write(data)
        print(f'  sd/MUSIC/{fname:22s} {len(data):6d} bytes')

    # canciones internas (funcionan sin SD)
    builtin = [('HIMNO ROBOVOLT', 'song_himno', anthem),
               ('ISSD THEME (2024)', 'song_issd', files['ISSD_THEME.MID'])]
    with open(os.path.join(GEN, 'songs.h'), 'w') as f:
        f.write('/* Archivo generado por assets/tools/build_songs.py: no editar a mano. */\n')
        f.write('#ifndef SONGS_H\n#define SONGS_H\n\n#include <stdint.h>\n\n')
        f.write('typedef struct {\n    const char *name;\n    const uint8_t *data;\n    uint32_t len;\n} BuiltinSong;\n\n')
        f.write('extern const BuiltinSong songs_builtin[];\nextern const int songs_builtin_count;\n\n#endif\n')
    with open(os.path.join(GEN, 'songs.c'), 'w') as f:
        f.write('/* Archivo generado por assets/tools/build_songs.py: no editar a mano.\n')
        f.write(' * Melodías 2024 en formato de robsoncouto/arduino-songs; himno original. */\n')
        f.write('#include "gen/songs.h"\n\n')
        for _, var, data in builtin:
            f.write(c_array(var, data))
        f.write('const BuiltinSong songs_builtin[] = {\n')
        for title, var, data in builtin:
            f.write(f'    {{ "{title}", {var}, sizeof({var}) }},\n')
        f.write('};\n')
        f.write(f'const int songs_builtin_count = {len(builtin)};\n')
    print('  gen/songs.c con', len(builtin), 'canciones internas')


if __name__ == '__main__':
    main()
