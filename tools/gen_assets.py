#!/usr/bin/env python3
# DS Medic - asset generator.
#
# Produces, from fonts installed on the build machine:
#   src/app/gen/assets.c   bitmap fonts (X11 misc-fixed, public domain),
#                          the DS Medic logo and small icons (BGR555)
#   assets/icon.png        32x32 16-colour ROM banner icon of the TWiLight Menu++
#                          build; icon_dspico.png and icon_flashcart.png are the
#                          others' (each has its own colour, to tell them apart)
#   assets/logo_preview.png  preview of the logo for the README
#
# The artwork is drawn pink (BASE_HUE), the colour the dark palette in
# src/app/ui/ui.c starts from; the app recolours both for the chosen theme at
# run time (ui_theme). The light look has its own logo, drawn in its own green.
# The ROM icons are turned to the colours in ICONS the same way.
#
# Usage: python3 tools/gen_assets.py <repo root>
# SPDX-License-Identifier: MIT

import colorsys
import gzip
import os
import sys

from PIL import Image, ImageDraw, ImageFont, PcfFontFile

ROOT = sys.argv[1] if len(sys.argv) > 1 else "."
MISC = "/usr/share/fonts/X11/misc"
TTF_BOLD = "/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf"
TTF_REG = "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf"

# Theme colours (keep in sync with src/app/ui.h)
BG = (0x16, 0x0C, 0x13)       # screen background
HEADER = (0x2A, 0x14, 0x24)   # header bar
PINK = (0xFF, 0x4F, 0xA3)
PINK_LIGHT = (0xFF, 0xB3, 0xD9)
PINK_DARK = (0xB8, 0x1E, 0x6E)
WHITE = (0xFF, 0xF4, 0xFA)
BASE_HUE = 331  # UI_BASE_HUE in src/app/ui.h
ICON_HUE = 212  # the blue of the "Blue" theme in src/app/ui/theme.c
# What the logo is drawn in: its accent, "DS", the line below it, the shadow's strength, and the two backgrounds.
DARK = dict(accent=PINK, first=PINK_LIGHT, line=PINK_LIGHT + (200,), shadow=120, header=HEADER, bg=BG)
LIGHT = dict(accent=(0x08, 0x86, 0x56), first=(0x05, 0x5E, 0x3D), line=(0x44, 0x5C, 0x52, 255), shadow=0,
             header=(0xCF, 0xEB, 0xDE), bg=(0xE8, 0xF4, 0xEE))  # k_light_pal in src/app/ui/ui.c
# file: its hue, and how bright it is next to the pink
ICONS = {"icon.png": (ICON_HUE, 1.0), "icon_dspico.png": (152, 0.72), "icon_flashcart.png": (22, 0.94)}


def hue_shift(rgb, dh, bright=1.0):
    """Turns a colour's hue by dh degrees, keeping its saturation. bright: for strong colours only."""
    h, s, v = colorsys.rgb_to_hsv(*(c / 255.0 for c in rgb[:3]))
    v *= 1 - (1 - bright) * min(1.0, 2 * s)
    r, g, b = colorsys.hsv_to_rgb((h + dh / 360.0) % 1.0, s, v)
    return (round(r * 255), round(g * 255), round(b * 255))


def bgr555(rgb, opaque=True):
    r, g, b = rgb[:3]
    v = (r >> 3) | ((g >> 3) << 5) | ((b >> 3) << 10)
    return v | (0x8000 if opaque else 0)


# --------------------------------------------------------------------------
# Bitmap fonts
# --------------------------------------------------------------------------

def load_pcf(name):
    with gzip.open(os.path.join(MISC, name), "rb") as f:
        return PcfFontFile.PcfFontFile(f)


def glyph_rows(pcf, code, w, h, ascent):
    """Returns h row bitmasks (bit w-1 = leftmost pixel)."""
    g = pcf.glyph[code] if code < len(pcf.glyph) else None
    rows = [0] * h
    if not g:
        return rows
    _dx, bbox, _src, im = g[0], g[1], g[2], g[3]
    x0, y0, x1, y1 = bbox  # y relative to baseline, PIL convention: top = -ascent
    gw, gh = im.size
    for yy in range(gh):
        for xx in range(gw):
            if im.getpixel((xx, yy)):
                px = x0 + xx
                py = ascent + y0 + yy
                if 0 <= px < w and 0 <= py < h:
                    rows[py] |= 1 << (w - 1 - px)
    return rows


def font_metrics(pcf):
    # ascent: max distance above baseline across glyphs
    asc = 0
    for g in pcf.glyph:
        if g:
            asc = max(asc, -g[1][1])
    return asc


# Extra glyphs for the 6x10 font, codes 0x80.. (drawn by hand, '#' = pixel)
EXTRA_6x10 = {
    0x80: [  # check mark
        "......", "......", ".....#", "....##", "#..##.", "##.#..", ".###..", "..#...", "......", "......"],
    0x81: [  # cross
        "......", "......", "#...#.", ".#.#..", "..#...", ".#.#..", "#...#.", "......", "......", "......"],
    0x82: [  # up arrow
        "......", "..#...", ".###..", "#.#.#.", "..#...", "..#...", "..#...", "......", "......", "......"],
    0x83: [  # down arrow
        "......", "..#...", "..#...", "..#...", "#.#.#.", ".###..", "..#...", "......", "......", "......"],
    0x84: [  # left arrow
        "......", "......", "..#...", ".#....", "######", ".#....", "..#...", "......", "......", "......"],
    0x85: [  # right arrow
        "......", "......", "...#..", "....#.", "######", "....#.", "...#..", "......", "......", "......"],
    0x86: [  # bullet
        "......", "......", "......", ".##...", "####..", "####..", ".##...", "......", "......", "......"],
    0x87: [  # degree
        ".##...", "#..#..", "#..#..", ".##...", "......", "......", "......", "......", "......", "......"],
    0x88: [  # heart
        "......", ".#.#..", "#####.", "#####.", ".###..", "..#...", "......", "......", "......", "......"],
    0x89: [  # play triangle (selection cursor)
        "......", "#.....", "##....", "###...", "####..", "###...", "##....", "#.....", "......", "......"],
    0x8A: [  # warning triangle
        "......", "..#...", "..#...", ".#.#..", ".#.#..", "#...#.", "#.#.#.", "#####.", "......", "......"],
    0x8B: [  # info i in a dot
        "......", "..#...", "......", ".##...", "..#...", "..#...", "..#...", ".###..", "......", "......"],
}


def extra_rows(pattern, w):
    rows = []
    for line in pattern:
        v = 0
        for i, ch in enumerate(line[:w]):
            if ch == "#":
                v |= 1 << (w - 1 - i)
        rows.append(v)
    return rows


def emit_font(out, cname, pcf_name, w, h, extras=None):
    pcf = load_pcf(pcf_name)
    asc = font_metrics(pcf)
    # cell height h: misc-fixed fonts have ascent+descent == h
    first, last = 32, 0x7E
    count = last - first + 1
    glyphs = [glyph_rows(pcf, c, w, h, asc) for c in range(first, last + 1)]
    n_extra = 0
    if extras:
        n_extra = max(extras) - 0x80 + 1
        for code in range(0x80, 0x80 + n_extra):
            pat = extras.get(code)
            glyphs.append(extra_rows(pat, w) if pat else [0] * h)
    # the letters of Western Europe, for the other languages (lang/*.po)
    glyphs += [glyph_rows(pcf, c, w, h, asc) for c in range(0xA0, 0x100)]
    total = len(glyphs)
    typ = "uint8_t" if w <= 8 else "uint16_t"
    out.append(f"static const {typ} {cname}_rows[{total} * {h}] = {{")
    for i, rows in enumerate(glyphs):
        code = first + i if i < count else 0x80 + i - count if i < count + n_extra else 0xA0 + i - count - n_extra
        ch = chr(code) if (32 < code < 127 or code > 0xA0) and chr(code) not in "\\" else f"0x{code:02X}"
        out.append("    " + ", ".join(f"0x{r:0{2 if w <= 8 else 4}X}" for r in rows) + f",  // {ch}")
    out.append("};")
    out.append(f"const ui_font {cname} = {{ {w}, {h}, {first}, {count}, {n_extra}, "
               f"{'1' if w <= 8 else '2'}, (const void *){cname}_rows }};")
    out.append("")


# --------------------------------------------------------------------------
# Logo
# --------------------------------------------------------------------------

SS = 4  # supersampling factor


def rounded_box(draw, box, r, fill):
    draw.rounded_rectangle(box, radius=r, fill=fill)


def make_badge(size, look=DARK):
    """Rounded square in the accent colour with a white medical cross (RGBA)."""
    S = size * SS
    im = Image.new("RGBA", (S, S), (0, 0, 0, 0))
    d = ImageDraw.Draw(im)
    rounded_box(d, (0, 0, S - 1, S - 1), int(S * 0.24), look["accent"] + (255,))
    # soft top highlight
    hi = Image.new("RGBA", (S, S), (0, 0, 0, 0))
    hd = ImageDraw.Draw(hi)
    rounded_box(hd, (int(S * 0.06), int(S * 0.05), S - 1 - int(S * 0.06), int(S * 0.48)), int(S * 0.2),
                (255, 255, 255, 46))
    im = Image.alpha_composite(im, hi)
    d = ImageDraw.Draw(im)
    arm = int(S * 0.21)
    c = S // 2
    span = int(S * 0.34)
    d.rounded_rectangle((c - arm // 2, c - span, c + arm // 2, c + span), radius=arm // 4, fill=WHITE + (255,))
    d.rounded_rectangle((c - span, c - arm // 2, c + span, c + arm // 2), radius=arm // 4, fill=WHITE + (255,))
    return im.resize((size, size), Image.LANCZOS)


def make_logo(look=DARK):
    """Returns an RGBA image of the full logo: badge + 'DS Medic' + tagline."""
    H = 44
    badge = make_badge(40, look)
    big = ImageFont.truetype(TTF_BOLD, 30 * SS)
    small = ImageFont.truetype(TTF_REG, 10 * SS)
    t1, t2 = "DS ", "Medic"
    w1 = big.getlength(t1)
    w2 = big.getlength(t2)
    tw = int((w1 + w2) / SS) + 4
    W = 40 + 8 + tw
    im = Image.new("RGBA", (W * SS, H * SS), (0, 0, 0, 0))
    d = ImageDraw.Draw(im)
    x0 = 48 * SS
    y0 = -3 * SS
    # subtle shadow
    d.text((x0 + 2 * SS, y0 + 2 * SS), t1 + t2, font=big, fill=(0, 0, 0, look["shadow"]))
    d.text((x0, y0), t1, font=big, fill=look["first"] + (255,))
    d.text((x0 + w1, y0), t2, font=big, fill=look["accent"] + (255,))
    d.text((x0 + 2 * SS, 31 * SS), "SYSTEM  DIAGNOSTIC", font=small, fill=look["line"])
    im = im.resize((W, H), Image.LANCZOS)
    im.alpha_composite(badge, (0, 2))
    return im


def blend_over(im, bg):
    """Pre-blends an RGBA image over a solid colour; transparent stays 0."""
    px = []
    w, h = im.size
    for y in range(h):
        for x in range(w):
            r, g, b, a = im.getpixel((x, y))
            if a < 8:
                px.append(0)
            else:
                k = a / 255.0
                c = (int(r * k + bg[0] * (1 - k)), int(g * k + bg[1] * (1 - k)), int(b * k + bg[2] * (1 - k)))
                px.append(bgr555(c))
    return px


def emit_image(out, cname, im, bg):
    w, h = im.size
    px = blend_over(im, bg)
    out.append(f"static const uint16_t {cname}_px[{w} * {h}] = {{")
    for y in range(h):
        out.append("    " + ", ".join(f"0x{v:04X}" for v in px[y * w:(y + 1) * w]) + ",")
    out.append("};")
    out.append(f"const ui_image {cname} = {{ {w}, {h}, {cname}_px }};")
    out.append("")


# --------------------------------------------------------------------------
# ROM icon (32x32, 16 colours)
# --------------------------------------------------------------------------

def make_icon(path, hue, bright):
    S = 32 * SS
    im = Image.new("RGBA", (S, S), (0, 0, 0, 0))
    d = ImageDraw.Draw(im)
    d.rounded_rectangle((0, 0, S - 1, S - 1), radius=7 * SS, fill=PINK_DARK + (255,))
    d.rounded_rectangle((SS, SS, S - 1 - SS, S - 1 - SS), radius=6 * SS, fill=PINK + (255,))
    c = S // 2
    arm = 6 * SS
    span = 9 * SS
    cy = c - 4 * SS
    d.rounded_rectangle((c - arm // 2, cy - span, c + arm // 2, cy + span), radius=SS, fill=WHITE + (255,))
    d.rounded_rectangle((c - span, cy - arm // 2, c + span, cy + arm // 2), radius=SS, fill=WHITE + (255,))
    # heartbeat line along the bottom
    pts = [(3, 26), (10, 26), (12, 23), (14, 29), (16, 21), (18, 27), (19, 26), (29, 26)]
    d.line([(x * SS, y * SS) for x, y in pts], fill=PINK_DARK + (255,), width=int(1.6 * SS), joint="curve")
    im = im.resize((32, 32), Image.LANCZOS)
    # flatten: transparent corners -> key colour index 0
    key = (0xFF, 0x00, 0xFF)
    flat = Image.new("RGB", (32, 32), key)
    for y in range(32):
        for x in range(32):
            r, g, b, a = im.getpixel((x, y))
            if a >= 128:
                k = a / 255.0
                flat.putpixel((x, y), (int(r * k + PINK_DARK[0] * (1 - k)), int(g * k + PINK_DARK[1] * (1 - k)),
                                       int(b * k + PINK_DARK[2] * (1 - k))))
    q = flat.quantize(colors=15, method=Image.Quantize.MEDIANCUT, dither=Image.Dither.NONE)
    # rebuild with the key colour at index 0
    pal = q.getpalette()[:15 * 3]
    colors = [tuple(pal[i * 3:i * 3 + 3]) for i in range(15)]
    out = Image.new("P", (32, 32))
    newpal = list(key)
    keep = [c for c in colors if c != key]
    for c in keep:
        newpal += list(hue_shift(c, hue - BASE_HUE, bright))
    while len(newpal) < 16 * 3:
        newpal += [0, 0, 0]
    out.putpalette(newpal + [0] * (768 - len(newpal)))
    for y in range(32):
        for x in range(32):
            p = flat.getpixel((x, y))
            if p == key:
                out.putpixel((x, y), 0)
            else:
                qc = colors[q.getpixel((x, y))]
                idx = keep.index(qc) + 1 if qc in keep else 1
                out.putpixel((x, y), idx)
    out.info["transparency"] = 0
    out.save(path, transparency=0)
    return out


def main():
    out_c = os.path.join(ROOT, "src", "app", "gen", "assets.c")
    os.makedirs(os.path.dirname(out_c), exist_ok=True)
    os.makedirs(os.path.join(ROOT, "assets"), exist_ok=True)
    out = [
        "// DS Medic - generated by tools/gen_assets.py. Do not edit.",
        "// Fonts: X11 misc-fixed 6x10, 6x13B, 10x20 (public domain).",
        "// SPDX-License-Identifier: MIT",
        "#include \"ui.h\"",
        "",
    ]
    emit_font(out, "font_small", "6x10.pcf.gz", 6, 10, EXTRA_6x10)
    # same symbols for the bold font, moved down to its baseline (ascent 11 vs 8)
    extra_bold = {k: ["......"] * 3 + v for k, v in EXTRA_6x10.items()}
    emit_font(out, "font_bold", "6x13B.pcf.gz", 6, 13, extra_bold)
    emit_font(out, "font_big", "10x20.pcf.gz", 10, 20)
    for end, look in (("", DARK), ("_light", LIGHT)):
        logo = make_logo(look)
        emit_image(out, "img_logo" + end, logo, look["header"])
        emit_image(out, "img_badge" + end, make_badge(16, look), look["header"])
        emit_image(out, "img_badge_big" + end, make_badge(56, look), look["bg"])
    with open(out_c, "w") as f:
        f.write("\n".join(out) + "\n")
    # preview, in the light look
    prev = Image.new("RGB", (logo.size[0] + 16, logo.size[1] + 16), LIGHT["header"])
    prev.paste(logo, (8, 8), logo)
    prev = prev.resize((prev.size[0] * 3, prev.size[1] * 3), Image.NEAREST)
    prev.save(os.path.join(ROOT, "assets", "logo_preview.png"))
    for name, look in ICONS.items():
        make_icon(os.path.join(ROOT, "assets", name), *look)
    print("wrote", out_c, "logo", logo.size)


if __name__ == "__main__":
    main()
