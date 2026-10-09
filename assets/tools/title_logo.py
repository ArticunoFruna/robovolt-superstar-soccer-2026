"""Logo de título estilo "International Superstar Soccer Deluxe" (SNES) en 128 px.

  ROBOVOLT                 (en el lugar de "INTERNATIONAL")
  SUPERSTAR                letras gruesas en cursiva, degradado dorado,
  SOCCER                   contorno oscuro y relieve rojo
  [PENALTY CHALLENGE]      franja roja
  DELUXE 2026

Se dibuja directamente en pixeles (sin antialiasing) con la fuente Rubik
Black Italic (licencia OFL) y efectos por pixel.
"""
import os

from PIL import Image, ImageDraw, ImageFont

FONT = '/usr/share/fonts/TTF/Rubik-Italic[wght].ttf'
if not os.path.exists(FONT):
    FONT = '/usr/share/fonts/TTF/Rubik-Italic%5Bwght%5D.ttf'

GOLD_TOP = (255, 248, 150)
GOLD_MID = (255, 200, 40)
GOLD_BOT = (230, 110, 10)
OUTLINE = (40, 10, 30)
EXTRUDE = (150, 20, 30)
RED = (206, 17, 38)
NAVY = (24, 44, 120)
WHITE = (255, 255, 255)


def font(size, weight='Black Italic'):
    f = ImageFont.truetype(FONT, size)
    try:
        f.set_variation_by_name(weight)
    except Exception:
        pass
    return f


def mask_text(text, size, tracking=0):
    """Máscara binaria del texto (1 = letra), recortada."""
    f = font(size)
    w = int(sum(f.getlength(c) for c in text) + tracking * len(text) + size)
    img = Image.new('1', (w, size * 2), 0)
    d = ImageDraw.Draw(img)
    d.fontmode = '1'                       # sin antialiasing: pixeles duros
    x = 2
    for c in text:
        d.text((x, size // 4), c, font=f, fill=1)
        x += f.getlength(c) + tracking
    return img.crop(img.getbbox())


def dilate(m, r=1):
    out = Image.new('1', m.size, 0)
    px, opx = m.load(), out.load()
    for y in range(m.height):
        for x in range(m.width):
            if px[x, y]:
                for dy in range(-r, r + 1):
                    for dx in range(-r, r + 1):
                        if 0 <= x + dx < m.width and 0 <= y + dy < m.height:
                            opx[x + dx, y + dy] = 1
    return out


def lerp(a, b, t):
    return tuple(int(a[i] + (b[i] - a[i]) * t) for i in range(3))


def fancy_word(text, size, tracking=0, depth=2):
    """Palabra dorada con contorno y relieve (como el logo del ISS)."""
    m = mask_text(text, size, tracking)
    pad = 2 + depth
    big = Image.new('1', (m.width + 2 * pad, m.height + 2 * pad), 0)
    big.paste(m, (pad - depth // 2, pad - depth // 2))
    m = big
    out = Image.new('RGBA', m.size, (0, 0, 0, 0))
    o = out.load()
    mp = m.load()
    edge = dilate(m, 1).load()
    # relieve: copias desplazadas hacia abajo-derecha
    for k in range(depth, 0, -1):
        for y in range(m.height):
            for x in range(m.width):
                sx, sy = x - k, y - k
                if 0 <= sx < m.width and 0 <= sy < m.height and dilate_cache(m)[sx, sy]:
                    o[x, y] = EXTRUDE + (255,) if k < depth else OUTLINE + (255,)
    for y in range(m.height):
        for x in range(m.width):
            if edge[x, y] and not mp[x, y]:
                o[x, y] = OUTLINE + (255,)
    ys = [y for y in range(m.height) for x in range(m.width) if mp[x, y]]
    y0, y1 = min(ys), max(ys)
    for y in range(m.height):
        t = (y - y0) / max(1, (y1 - y0))
        col = lerp(GOLD_TOP, GOLD_MID, t / 0.45) if t < 0.45 else lerp(GOLD_MID, GOLD_BOT, (t - 0.45) / 0.55)
        for x in range(m.width):
            if mp[x, y]:
                # brillo: una línea clara en el tercio superior
                c = WHITE if abs(t - 0.22) < 0.06 and (x + y) % 2 == 0 else col
                o[x, y] = c + (255,)
    return out.crop(out.getbbox())


_dcache = {}


def dilate_cache(m):
    key = id(m)
    if key not in _dcache:
        _dcache[key] = dilate(m, 1).load()
    return _dcache[key]


def plain_word(text, size, color, outline, tracking=0):
    m = mask_text(text, size, tracking)
    big = Image.new('1', (m.width + 4, m.height + 4), 0)
    big.paste(m, (2, 2))
    out = Image.new('RGBA', big.size, (0, 0, 0, 0))
    o, mp, ed = out.load(), big.load(), dilate(big, 1).load()
    for y in range(big.height):
        for x in range(big.width):
            if mp[x, y]:
                o[x, y] = color + (255,)
            elif ed[x, y]:
                o[x, y] = outline + (255,)
    return out.crop(out.getbbox())


def pixel_text(text, color):
    """Texto con la fuente 5x7 del juego (nítida en tamaños chicos)."""
    import sys
    sys.path.insert(0, os.path.dirname(__file__))
    import font5x7
    w = len(text) * 6 - 1
    img = Image.new('RGBA', (w, 7), (0, 0, 0, 0))
    font5x7.draw_text(img, 0, 0, text, color + (255,))
    return img


def build(width=128):
    parts = []
    top = plain_word('ROBOVOLT', 10, WHITE, NAVY, tracking=2)
    sup = fancy_word('SUPERSTAR', 19, tracking=-1, depth=2)
    soc = fancy_word('SOCCER', 25, tracking=0, depth=3)
    pen = pixel_text('PENALTY CHALLENGE', WHITE)
    dlx = plain_word('DELUXE', 15, RED, WHITE, tracking=0)
    yr = plain_word('2026', 11, (255, 214, 40), NAVY, tracking=1)

    def fit(im):
        if im.width > width - 2:
            h = max(1, round(im.height * (width - 2) / im.width))
            im = im.resize((width - 2, h), Image.NEAREST)
        return im
    sup, soc = fit(sup), fit(soc)

    banner_h = pen.height + 4
    H = top.height + sup.height + soc.height + banner_h + dlx.height + 2
    img = Image.new('RGBA', (width, H), (0, 0, 0, 0))
    y = 0
    img.alpha_composite(top, ((width - top.width) // 2, y)); y += top.height - 1
    img.alpha_composite(sup, ((width - sup.width) // 2, y)); y += sup.height - 2
    img.alpha_composite(soc, ((width - soc.width) // 2, y)); y += soc.height
    # franja roja inclinada
    d = ImageDraw.Draw(img)
    bw = pen.width + 14
    bx = (width - bw) // 2
    d.polygon([(bx + 4, y), (bx + bw, y), (bx + bw - 4, y + banner_h - 1), (bx, y + banner_h - 1)], fill=RED + (255,))
    img.alpha_composite(pen, ((width - pen.width) // 2, y + 2)); y += banner_h + 1
    gap = 4
    total = dlx.width + gap + yr.width
    x0 = (width - total) // 2
    img.alpha_composite(dlx, (x0, y))
    img.alpha_composite(yr, (x0 + dlx.width + gap, y + dlx.height - yr.height))
    return img.crop(img.getbbox())


if __name__ == '__main__':
    im = build()
    print(im.size)
    bg = Image.new('RGBA', (128, im.height + 8), (20, 60, 20, 255))
    bg.alpha_composite(im, ((128 - im.width) // 2, 4))
    bg.resize((bg.width * 4, bg.height * 4), Image.NEAREST).save('/tmp/claude-1000/-home-articunot-OneDrive-UC-26S2-SEP26S2/753edc07-8022-40de-b986-a3066b577755/scratchpad/title_logo.png')
