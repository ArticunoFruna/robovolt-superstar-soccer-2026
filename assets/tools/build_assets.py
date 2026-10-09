#!/usr/bin/env python3
"""Genera los gráficos de RoboVolt 2026 en RGB565 para la Zybo.

Entrada : assets/raw/*.png (NES Asset Pack Soccer) y assets/raw/acr_logo.webp
Salida  : sw/app/src/gen/assets.c y assets.h
          build/asset_preview/*.png (vistas previas para revisar a ojo)

Uso: python3 assets/tools/build_assets.py
"""
import math
import os
import random
import sys

from PIL import Image, ImageDraw

sys.path.insert(0, os.path.dirname(__file__))
import font5x7  # noqa: E402
import title_logo  # noqa: E402

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), '..', '..'))
RAW = os.path.join(ROOT, 'assets', 'raw')
OUT_DIR = os.path.join(ROOT, 'sw', 'app', 'src', 'gen')
PREVIEW = os.path.join(ROOT, 'build', 'asset_preview')

KEY = (255, 0, 255)          # color transparente -> 0xF81F en RGB565
W = H = 128

# ---------------------------------------------------------------- geometría
# (la misma que usa el juego en game/layout.h)
CROWD_H = 18                 # filas de público
ADS_Y, ADS_H = 18, 10        # carteles publicitarios
GRASS_Y = 28
GOAL_X, GOAL_Y = 24, 16      # esquina del sprite del arco (80x48)
GOAL_LINE_Y = 62             # línea de gol (base de los postes)
SPOT = (64, 96)              # punto penal

# colores
WHITE = (255, 255, 255)
BLACK = (0, 0, 0)
ACR_RED = (206, 17, 38)
ACR_NAVY = (24, 44, 120)
GRASS_A = (110, 176, 40)
GRASS_B = (92, 156, 34)
BAND = (7, 119, 4)


def load(name):
    return Image.open(os.path.join(RAW, name)).convert('RGBA')


def rgb565(c):
    r, g, b = c[:3]
    return ((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3)


def to565_list(img):
    """Imagen RGBA -> lista RGB565 con 0xF81F como transparente."""
    out = []
    for y in range(img.height):
        for x in range(img.width):
            p = img.getpixel((x, y))
            if len(p) == 4 and p[3] < 128:
                out.append(0xF81F)
            else:
                v = rgb565(p)
                out.append(0xF81E if v == 0xF81F else v)
    return out


# ---------------------------------------------------------------- recolores
SKIN = (159, 74, 0)
KIT_A = (15, 99, 179)


def acr_kit(img):
    """Camiseta a franjas roja/azul (como el escudo), short blanco y medias rojas."""
    img = img.copy()
    for y in range(img.height):
        for x in range(img.width):
            p = img.getpixel((x, y))
            if p[3] < 128 or p[:3] != KIT_A:
                continue
            if y <= 14:                                   # camiseta
                c = ACR_RED if (x // 2) % 2 == 0 else ACR_NAVY
            elif y <= 17:                                 # short
                c = (235, 235, 235)
            else:                                         # medias
                c = ACR_RED
            img.putpixel((x, y), c + (255,))
    return img


def frames(img, fw):
    return [img.crop((i * fw, 0, i * fw + fw, img.height)) for i in range(img.width // fw)]


# ---------------------------------------------------------------- estadio
def crowd_strip(jump=False, seed=7):
    """Público: filas del sheet con hinchas recoloreados en rojo, azul y blanco."""
    src = load('stadium_pitch.png').crop((0, 6, W, 6 + CROWD_H + 1))
    rnd = random.Random(seed)
    palette = [ACR_RED, ACR_NAVY, (230, 230, 230), ACR_RED, (40, 90, 200)]
    choice = {}
    out = Image.new('RGBA', (W, CROWD_H), BLACK + (255,))
    for y in range(CROWD_H):
        for x in range(W):
            tile = (x // 8, (y + 6) // 12)
            if tile not in choice:
                choice[tile] = rnd.choice(palette)
            # en el cuadro "salto" la mitad de los hinchas sube 1 pixel
            sy = y + 1 if (jump and (x // 8) % 2 == 0) else y
            p = src.getpixel((x, min(sy, CROWD_H)))
            if p[:3] == KIT_A:
                p = choice[tile] + (255,)
            out.putpixel((x, y), p)
    return out


def ad_boards(img):
    d = ImageDraw.Draw(img)
    d.rectangle((0, ADS_Y, W - 1, ADS_Y + ADS_H - 1), fill=WHITE)
    d.line((0, ADS_Y, W - 1, ADS_Y), fill=BLACK)
    d.line((0, ADS_Y + ADS_H - 1, W - 1, ADS_Y + ADS_H - 1), fill=BLACK)
    # los costados se ven completos; el centro queda detrás de la red del arco
    boards = [(0, 23, 'ACR', ACR_RED), (24, 103, 'ROBOVOLT 2026', ACR_NAVY), (104, 127, 'UC', ACR_NAVY)]
    for x0, x1, text, col in boards:
        d.line((x1, ADS_Y, x1, ADS_Y + ADS_H - 1), fill=BLACK)
        tw = len(text) * 6 - 1
        font5x7.draw_text(img, x0 + (x1 - x0 - tw) // 2 + 1, ADS_Y + 2, text, col)


def pitch(img):
    d = ImageDraw.Draw(img)
    # franja oscura detrás de los carteles (como el sheet)
    d.rectangle((0, GRASS_Y, W - 1, GRASS_Y + 3), fill=BAND)
    for x in range(0, W, 2):
        img.putpixel((x, GRASS_Y + 3), GRASS_A)
    # pasto a franjas verticales
    for x in range(W):
        col = GRASS_A if (x // 16) % 2 == 0 else GRASS_B
        d.line((x, GRASS_Y + 4, x, H - 1), fill=col)
    # líneas
    d.line((0, GOAL_LINE_Y, W - 1, GOAL_LINE_Y), fill=WHITE)              # línea de gol
    d.rectangle((14, GOAL_LINE_Y, 113, 76), outline=WHITE)                 # área chica
    d.rectangle((-1, GOAL_LINE_Y, W, 108), outline=WHITE)                  # área grande
    d.rectangle((SPOT[0] - 1, SPOT[1], SPOT[0], SPOT[1]), fill=WHITE)      # punto penal
    d.arc((SPOT[0] - 22, SPOT[1] - 22, SPOT[0] + 22, SPOT[1] + 22), 35, 145, fill=WHITE)  # medialuna
    # matas de pasto decorativas
    rnd = random.Random(3)
    for _ in range(26):
        x, y = rnd.randrange(2, W - 3), rnd.randrange(GRASS_Y + 6, H - 2)
        if abs(y - GOAL_LINE_Y) < 2 or abs(y - 76) < 2 or abs(y - 108) < 2:
            continue
        g = (60, 130, 20)
        img.putpixel((x, y), g)
        img.putpixel((x + 1, y - 1), g)
        img.putpixel((x + 2, y), g)


def stadium_day():
    img = Image.new('RGBA', (W, H), BLACK + (255,))
    img.paste(crowd_strip(), (0, 0))
    ad_boards(img)
    pitch(img)
    goal = load('goal_front.png')
    img.alpha_composite(goal, (GOAL_X, GOAL_Y))
    return img


def night_version(img, crowd_only=False):
    """Noche: todo más oscuro y azulado, con un foco de luz sobre el área."""
    out = img.copy()
    cx, cy, rx, ry = 64, 78, 78, 60
    for y in range(out.height):
        for x in range(out.width):
            r, g, b, a = out.getpixel((x, y))
            k = 0.0 if crowd_only else max(0.0, 1.0 - ((x - cx) / rx) ** 2 - ((y - cy) / ry) ** 2)
            f = 0.42 + 0.48 * k
            r2 = int(min(255, r * f * 0.92))
            g2 = int(min(255, g * f * 0.97))
            b2 = int(min(255, b * f * 1.15 + 18 * (1 - k)))
            out.putpixel((x, y), (r2, g2, b2, a))
    if not crowd_only:
        # torres de iluminación sobre la tribuna
        for lx in (10, 38, 90, 118):
            for dy in range(3):
                for dx in range(-2, 2):
                    out.putpixel((lx + dx, dy), (255, 250, 200, 255))
    return out


# ---------------------------------------------------------------- logo ACR
def logo(size):
    src = Image.open(os.path.join(RAW, 'acr_logo.webp')).convert('RGB')
    w, h = src.size
    # el fondo negro conectado a las esquinas pasa a ser transparente
    mask = Image.new('L', src.size, 255)
    seen = set()
    stack = [(0, 0), (w - 1, 0), (0, h - 1), (w - 1, h - 1)]
    px = src.load()
    mpx = mask.load()
    while stack:
        x, y = stack.pop()
        if (x, y) in seen or not (0 <= x < w and 0 <= y < h):
            continue
        seen.add((x, y))
        r, g, b = px[x, y]
        if r + g + b > 60:
            continue
        mpx[x, y] = 0
        stack.extend(((x + 1, y), (x - 1, y), (x, y + 1), (x, y - 1)))
    rgba = src.convert('RGBA')
    rgba.putalpha(mask)
    bbox = mask.getbbox()
    rgba = rgba.crop(bbox)
    # mantiene la proporción del óvalo
    scale = size / max(rgba.size)
    tw, th = max(1, round(rgba.width * scale)), max(1, round(rgba.height * scale))
    small = rgba.resize((tw, th), Image.LANCZOS)
    # alfa binario
    out = Image.new('RGBA', small.size, (0, 0, 0, 0))
    for y in range(small.height):
        for x in range(small.width):
            r, g, b, a = small.getpixel((x, y))
            if a >= 140:
                out.putpixel((x, y), (r, g, b, 255))
    return out


# ---------------------------------------------------------------- balones
def balls():
    icons = load('ball_icons.png')
    b8 = [icons.crop((8 + 8 * i, 8, 16 + 8 * i, 16)) for i in range(3)]
    b6 = Image.new('RGBA', (6, 6), (0, 0, 0, 0))
    pat6 = [".####.", "#WWBW#", "#WBBW#", "#WWWB#", "#BWWW#", ".####."]
    pat4 = [".##.", "#WB#", "#BW#", ".##."]

    def paint(img, pat):
        for y, row in enumerate(pat):
            for x, c in enumerate(row):
                if c == '#':
                    img.putpixel((x, y), (0, 0, 0, 255))
                elif c == 'W':
                    img.putpixel((x, y), (255, 255, 255, 255))
                elif c == 'B':
                    img.putpixel((x, y), (60, 60, 60, 255))
        return img
    b4 = Image.new('RGBA', (4, 4), (0, 0, 0, 0))
    return b8, paint(b6, pat6), paint(b4, pat4)


# ---------------------------------------------------------------- salida C
class CWriter:
    def __init__(self):
        self.c = []
        self.h = []

    def raw565(self, name, img):
        data = to565_list(img)
        self.c.append(f"const uint16_t {name}[{len(data)}] = {{")
        for i in range(0, len(data), 16):
            self.c.append('    ' + ', '.join(f'0x{v:04X}' for v in data[i:i + 16]) + ',')
        self.c.append('};\n')
        self.h.append(f"extern const uint16_t {name}[{len(data)}];")

    def sprite(self, name, img):
        self.raw565(f'px_{name}', img)
        self.h.pop()
        self.c.append(f"const Sprite {name} = {{ {img.width}, {img.height}, px_{name} }};\n")
        self.h.append(f"extern const Sprite {name};   /* {img.width}x{img.height} */")

    def sprite_array(self, name, imgs):
        for i, im in enumerate(imgs):
            self.raw565(f'px_{name}_{i}', im)
            self.h.pop()
        items = ', '.join(f'{{ {im.width}, {im.height}, px_{name}_{i} }}' for i, im in enumerate(imgs))
        self.c.append(f"const Sprite {name}[{len(imgs)}] = {{ {items} }};\n")
        self.h.append(f"extern const Sprite {name}[{len(imgs)}];   /* {imgs[0].width}x{imgs[0].height} */")

    def font(self):
        tab = font5x7.table()
        self.c.append(f"const uint8_t font5x7[{len(tab)}][7] = {{")
        for i, rows in enumerate(tab):
            self.c.append('    {' + ', '.join(f'0x{r:02X}' for r in rows) + f'}},  /* {i} */')
        self.c.append('};\n')
        self.h.append(f"extern const uint8_t font5x7[{len(tab)}][7];   /* 0..127 ASCII, 128 ¡, 129 ¿, 130 ° */")

    def write(self):
        os.makedirs(OUT_DIR, exist_ok=True)
        head = ("/* Archivo generado por assets/tools/build_assets.py: no editar a mano. */\n")
        with open(os.path.join(OUT_DIR, 'assets.h'), 'w') as f:
            f.write(head)
            f.write("#ifndef ASSETS_H\n#define ASSETS_H\n\n#include <stdint.h>\n\n")
            f.write("/* Sprite RGB565; el color 0xF81F (magenta) es transparente */\n")
            f.write("typedef struct {\n    uint16_t w, h;\n    const uint16_t *px;\n} Sprite;\n\n")
            f.write("#define SPRITE_KEY 0xF81F\n")
            f.write(f"#define ASSET_CROWD_H {CROWD_H}\n\n")
            f.write('\n'.join(self.h))
            f.write("\n\n#endif\n")
        with open(os.path.join(OUT_DIR, 'assets.c'), 'w') as f:
            f.write(head)
            f.write('#include "assets.h"\n\n')
            f.write('\n'.join(self.c))


def main():
    os.makedirs(PREVIEW, exist_ok=True)
    cw = CWriter()

    day = stadium_day()
    night = night_version(day)
    cw.raw565('bg_day', day)
    cw.raw565('bg_night', night)
    jump_day = crowd_strip(jump=True)
    cw.raw565('crowd_jump_day', jump_day)
    cw.raw565('crowd_jump_night', night_version(jump_day, crowd_only=True))

    run = [acr_kit(f) for f in frames(load('kicker_run_north.png'), 16)]
    cele = [acr_kit(f) for f in frames(load('kicker_celebrate_north.png'), 16)]
    cw.sprite_array('spr_kicker_run', run)
    cw.sprite('spr_kicker_kick_n', acr_kit(load('kicker_kick_north.png')))
    cw.sprite('spr_kicker_kick_ne', acr_kit(load('kicker_kick_ne.png')))
    cw.sprite('spr_kicker_kick_nw', acr_kit(load('kicker_kick_nw.png')))
    cw.sprite_array('spr_kicker_cele', cele)

    cw.sprite_array('spr_keeper_east', frames(load('keeper_dive_east.png'), 24))
    cw.sprite_array('spr_keeper_west', frames(load('keeper_dive_west.png'), 24))
    cw.sprite('spr_referee', load('referee_stand.png'))
    cw.sprite('spr_ref_card', load('referee_card.png'))

    b8, b6, b4 = balls()
    cw.sprite_array('spr_ball8', b8)
    cw.sprite('spr_ball6', b6)
    cw.sprite('spr_ball4', b4)

    big = logo(76)
    small = logo(22)
    cw.sprite('spr_logo_big', big)
    cw.sprite('spr_logo_small', small)
    title = title_logo.build()
    cw.sprite('spr_title', title)
    cw.font()
    cw.write()

    # ---------------- vistas previas
    def up(img, s=4):
        return img.resize((img.width * s, img.height * s), Image.NEAREST)
    up(day).save(os.path.join(PREVIEW, 'bg_day.png'))
    up(night).save(os.path.join(PREVIEW, 'bg_night.png'))
    sheet = Image.new('RGBA', (220, 60), (60, 60, 60, 255))
    x = 2
    for im in run + [acr_kit(load('kicker_kick_north.png'))] + cele + frames(load('keeper_dive_east.png'), 24):
        sheet.alpha_composite(im, (x, 2))
        x += im.width + 2
    sheet.alpha_composite(big, (2, 0)) if False else None
    up(sheet).save(os.path.join(PREVIEW, 'sprites.png'))
    lg = Image.new('RGBA', (110, 80), (0, 0, 0, 255))
    lg.alpha_composite(big, (2, 2))
    lg.alpha_composite(small, (84, 2))
    up(lg).save(os.path.join(PREVIEW, 'logo.png'))
    print('assets.c generado en', OUT_DIR)


if __name__ == '__main__':
    main()
