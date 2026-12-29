#!/usr/bin/env python3
"""DS Medic - makes the letters, icons and pictures that the app draws.

  src/app/gen/assets.c     the fonts, the icons and the name "DS Medic", as shapes with soft edges (4 bits for each
                           pixel): the app draws them in any colour
  src/app/gen/icon_ids.h   the names of the icons
  assets/icon*.png         the 32x32 icons of the three .nds files (each has its own colour, to tell them apart)
  assets/logo.png          the logo for the README

The letters are Nunito, the icons are Phosphor (tools/fonts, with their licences). FreeType turns them into pixels.

  pip install freetype-py pillow
  python3 tools/gen_assets.py <repo root>          (make assets)
  python3 tools/gen_assets.py <repo root> --check  (exit 1 if they are not what comes out now)

SPDX-License-Identifier: MIT
"""
import os
import re
import sys
import tempfile

import freetype as ft
from PIL import Image, ImageChops, ImageDraw, ImageFont

ROOT = sys.argv[1] if len(sys.argv) > 1 else "."
FONTS = os.path.join(ROOT, "tools", "fonts")

# The icons of the .nds files: outline, case, its upper edge, screens, heartbeat, buttons. Each build has its own
# colour, to tell them apart in a menu.
WHITE = (0xFF, 0xFF, 0xFF)
ICONS = {
    "icon.png": ((18, 46, 88), (47, 127, 224), (108, 170, 245), (14, 38, 84), (140, 224, 255), (190, 220, 255)),
    "icon_dspico.png": ((86, 16, 48), (226, 46, 136), (246, 110, 176), (78, 12, 44), (255, 184, 220), (255, 206, 230)),
    "icon_flashcart.png": ((86, 42, 14), (226, 116, 44), (248, 162, 98), (78, 38, 12), (255, 214, 164), (255, 226, 194)),
}

# name in the code: file, size in pixels, distance of two lines, only these letters (None: all)
TEXT_FONTS = {
    "font_small": ("Nunito-700.ttf", 10, 12, None),
    "font_text": ("Nunito-600.ttf", 12, 14, None),
    "font_bold": ("Nunito-800.ttf", 12, 14, None),
    "font_big": ("Nunito-800.ttf", 18, 21, None),
    "font_huge": ("Nunito-900.ttf", 30, 34, "0123456789:.,%/- "),
}
# signs that stand between letters, from code 0x80 on (G_CHECK, ... in ui.h). None: a letter of the font itself
SIGNS = ["check", "x", "arrow-up", "arrow-down", "arrow-left", "arrow-right", "\u2022", "\u00B0", "heart",
         "caret-right", "warning", "info"]
SMALL, NORMAL, BIG = 12, 16, 24  # the sizes of the icons
# Another version can draw a letter a little differently.
FREETYPE = "FreeType " + ".".join(map(str, ft.version()))


# --------------------------------------------------------------------------
# letters and icons
# --------------------------------------------------------------------------

class Shapes:
    """The pixels of all shapes of one array, 4 bits each, two in a byte (the left one in the low half). Every row
    starts a new byte."""
    def __init__(self):
        self.data = bytearray()

    def add(self, rows):
        at = len(self.data)
        for row in rows:
            row = row + [0] * (len(row) % 2)
            self.data += bytes(row[i] | row[i + 1] << 4 for i in range(0, len(row), 2))
        return at


def shape(face, char, hint=True):
    """One letter: (x, y above the baseline, rows of 0..15, how far it moves on)."""
    flags = ft.FT_LOAD_TARGET_LIGHT | ft.FT_LOAD_FORCE_AUTOHINT if hint else ft.FT_LOAD_NO_HINTING
    face.load_char(char, ft.FT_LOAD_RENDER | flags)
    g, b = face.glyph, face.glyph.bitmap
    rows = [[round(v / 17) for v in b.buffer[y * b.pitch:y * b.pitch + b.width]] for y in range(b.rows)]
    left, top = g.bitmap_left, g.bitmap_top
    while rows and not any(rows[0]):
        rows, top = rows[1:], top - 1
    while rows and not any(rows[-1]):
        rows = rows[:-1]
    while rows and not any(r[0] for r in rows):
        rows, left = [r[1:] for r in rows], left + 1
    while rows and not any(r[-1] for r in rows):
        rows = [r[:-1] for r in rows]
    return left, top, rows, (g.advance.x + 32) >> 6


def open_font(name, size):
    face = ft.Face(os.path.join(FONTS, name))
    face.set_pixel_sizes(0, size)
    return face


def phosphor(style):
    lines = [line.split() for line in open(os.path.join(FONTS, "codes.txt")) if line[0] != "#"]
    return {n: chr(int(c, 16)) for s, n, c in lines if s == style}


def sign(name, size, caps):
    """A sign as high as the capital letters, or a little higher, around their middle."""
    face = open_font("Phosphor-Bold.ttf", size)
    left, top, rows, _ = shape(face, phosphor("bold")[name], hint=False)
    up = (caps + len(rows) + 1) // 2
    return 1, up, rows, len(rows[0]) + 2


def bytes_c(name, data):
    out = [f"static const uint8_t {name}[{len(data)}] = {{"]
    for i in range(0, len(data), 24):
        out.append("    " + ", ".join(f"0x{v:02X}" for v in data[i:i + 24]) + ",")
    return out + ["};"]


def text_font(name, file, size, step, only):
    face = open_font(file, size)
    caps = shape(face, "H")[1]
    letters = [chr(c) for c in range(0x20, 0x7F)]
    drawn = []
    for ch in letters + [None] * 16 + [chr(c) for c in range(0xA0, 0x100)]:
        drawn.append(shape(face, ch) if ch and (not only or ch in only) else (0, 0, [], 0))
    if not only:
        for i, s in enumerate(SIGNS):
            drawn[95 + i] = shape(face, s) if len(s) == 1 else sign(s, size, caps)
    # digits are equally wide, so that a number that changes does not make its line jump
    digits = range(ord("0") - 32, ord("9") - 31)
    wide = max(drawn[i][3] for i in digits)
    for i in digits:
        x, y, rows, adv = drawn[i]
        drawn[i] = (x + (wide - adv) // 2, y, rows, wide)
    base = max(top for _, top, _, _ in drawn)
    low = max(len(rows) - top for _, top, rows, _ in drawn if rows)
    px, glyphs = Shapes(), []
    for x, top, rows, _ in drawn:
        glyphs.append(f"{{ {x}, {base - top if rows else 0}, {len(rows[0]) if rows else 0}, {len(rows)}, {px.add(rows)} }}")
    out = [f"// {file}, {size} pixels"] + bytes_c(name + "_px", px.data)
    out.append(f"static const uint8_t {name}_adv[{len(drawn)}] = {{")
    for i in range(0, len(drawn), 24):
        out.append("    " + ", ".join(str(d[3]) for d in drawn[i:i + 24]) + ",")
    out += ["};", f"static const ui_glyph {name}_glyphs[{len(drawn)}] = {{"]
    for i in range(0, len(glyphs), 6):
        out.append("    " + ", ".join(glyphs[i:i + 6]) + ",")
    out += ["};", f"const ui_font {name} = {{ {base + low}, {base}, {caps}, {step}, {name}_adv, {name}_glyphs, {name}_px }};",
            ""]
    return out


def icon_names():
    lines = [line.split() for line in open(os.path.join(FONTS, "icons.txt")) if line.strip() and line[0] != "#"]
    return [(n, p) for n, p in lines]


def icon_array(size, px):
    """All icons at one size, each in the middle of its square."""
    face, codes = open_font("Phosphor-Fill.ttf", size), phosphor("fill")
    out = []
    for _, name in icon_names():
        left, top, rows, _ = shape(face, codes[name], hint=False)
        w, h = len(rows[0]), len(rows)
        assert w <= size and h <= size, (name, w, h)
        out.append(f"{{ {(size - w) // 2}, {(size - h) // 2}, {w}, {h}, {px.add(rows)} }}")
    return out


def icons_c():
    px, out = Shapes(), []
    arrays = [(size, icon_array(size, px)) for size in (SMALL, NORMAL, BIG)]
    out += ["// Phosphor-Fill.ttf"] + bytes_c("icons_px", px.data)
    for size, a in arrays:
        out.append(f"static const ui_glyph icons_{size}[ICO_COUNT] = {{")
        for i in range(0, len(a), 6):
            out.append("    " + ", ".join(a[i:i + 6]) + ",")
        out.append("};")
    out += [f"const ui_icon_set ui_icons[UI_ICON_SIZES] = {{ {', '.join(f'{{ {s}, icons_{s} }}' for s, _ in arrays)} }};",
            "const uint8_t *const ui_icon_px = icons_px;", ""]
    return out


def name_c():
    """The name "DS Medic" as one shape for the first screen."""
    face, px, pen = open_font("Nunito-900.ttf", 34), Shapes(), 0
    parts = []
    for ch in "DS Medic":
        if ch == "M":
            split = pen
        parts.append((pen, shape(face, ch)))
        pen += parts[-1][1][3]
    top = max(p[1][1] for p in parts)
    low = max(len(p[1][2]) - p[1][1] for p in parts)
    w = max(p + s[0] + len(s[2][0]) for p, s in parts if s[2])
    rows = [[0] * w for _ in range(top + low)]
    for pen, (x, t, bits, _) in parts:
        for j, row in enumerate(bits):
            for i, v in enumerate(row):
                rows[top - t + j][pen + x + i] = max(rows[top - t + j][pen + x + i], v)
    out = bytes_c("name_px", (px.add(rows), px.data)[1])
    return out + [f"const ui_shape ui_name = {{ {w}, {len(rows)}, {split}, name_px }};", ""]


# --------------------------------------------------------------------------
# the sign of DS Medic: an open DS with a cross on one screen and a heartbeat on the other
# --------------------------------------------------------------------------

def make_icon(path, colours):
    """32x32 pixels, drawn one by one, with the transparent colour as number 0: what a .nds file can hold."""
    outline, case, edge, screen, beat, buttons = range(1, 7)
    im = Image.new("P", (32, 32), 0)
    im.putpalette((255, 0, 255) + sum(colours, ()) + WHITE + (0, 0, 0) * 248)

    def box(x0, y0, x1, y1, colour, corner=0):  # corner: how much of each corner is left out
        for y in range(y0, y1 + 1):
            for x in range(x0, x1 + 1):
                if min(x - x0, x1 - x) + min(y - y0, y1 - y) >= corner:
                    im.putpixel((x, y), colour)

    for y in (0, 16):  # the two halves, each with its screen
        box(2, y, 29, y + 15, outline, 2)
        box(3, y + 1, 28, y + 14, case, 1)
        box(4, y + 1, 27, y + 1, edge)
        box(7, y + 3, 24, y + 12, outline, 1)
        box(8, y + 4, 23, y + 11, screen)
    box(6, 14, 25, 17, outline)  # the hinge
    box(7, 15, 24, 16, case)
    box(14, 4, 17, 11, 7)  # the cross
    box(12, 6, 19, 9, 7)
    for x, y0, y1 in ((12, 22, 23), (13, 21, 22), (14, 23, 24), (15, 25, 26), (16, 24, 25), (17, 22, 23), (18, 23, 23)):
        box(x, y0, x, y1, beat)
    box(8, 24, 11, 24, beat)
    box(19, 24, 23, 24, beat)
    for y in (6, 8):  # the speakers
        box(4, y, 5, y, outline)
        box(26, y, 27, y, outline)
    box(4, 23, 6, 23, buttons)
    box(5, 22, 5, 24, buttons)
    for x, y in ((26, 22), (25, 23), (27, 23), (26, 24)):
        im.putpixel((x, y), buttons)
    im.save(path, transparency=0)


SS = 4  # the logo is drawn this much bigger and then made smaller, for smooth edges


def make_logo(path):
    """The same sign with smooth edges, and the name. Its colours can be read on a light and on a dark page."""
    w, h = 720, 200
    im = Image.new("RGBA", (w * SS, h * SS), (0, 0, 0, 0))
    d = ImageDraw.Draw(im)
    outline, case, edge, screen, beat, buttons = ICONS["icon.png"]
    one = 5.4 * SS  # a pixel of the icon

    def box(x0, y0, x1, y1, radius, colour):
        at = [14 * SS + x0 * one, 13 * SS + y0 * one, 14 * SS + x1 * one, 13 * SS + y1 * one]
        d.rounded_rectangle(at, radius=radius * one, fill=colour + (255,))

    for y in (0, 17):
        box(0, y, 28, y + 15, 3.4, outline)
        box(0.8, y + 0.8, 27.2, y + 14.2, 2.7, case)
        box(3, y + 1.3, 25, y + 1.9, 0.3, edge)
        box(4.6, y + 2.6, 23.4, y + 12.8, 1.4, outline)
        box(5.4, y + 3.4, 22.6, y + 12, 0.8, screen)
    box(3.6, 13.8, 24.4, 18.2, 1, outline)
    box(4.4, 14.6, 23.6, 17.4, 0.6, case)
    box(12.7, 4.1, 15.3, 11.3, 0.6, WHITE)
    box(10.4, 6.4, 17.6, 9, 0.6, WHITE)
    line = ((6.2, 25), (9.6, 25), (11.2, 22.2), (13.6, 27.6), (15.6, 22.6), (17, 25), (21.8, 25))
    d.line([(14 * SS + x * one, 13 * SS + y * one) for x, y in line], fill=beat + (255,), width=round(1.1 * one), joint="curve")
    for x in (1.7, 24.5):
        for y in (6, 8.2):
            box(x, y, x + 1.8, y + 0.8, 0.4, outline)
    box(2.2, 22.8, 3.2, 26.2, 0.3, buttons)
    box(1, 24, 4.4, 25, 0.3, buttons)
    for x, y in ((25.4, 23.4), (24.2, 24.5), (26.6, 24.5), (25.4, 25.6)):
        box(x - 0.55, y - 0.55, x + 0.55, y + 0.55, 0.55, buttons)

    big = ImageFont.truetype(os.path.join(FONTS, "Nunito-900.ttf"), 112 * SS)
    x = 196 * SS
    d.text((x, 100 * SS), "DS", font=big, fill=(0x22, 0x70, 0xD6, 255), anchor="lm")
    d.text((x + big.getlength("DS "), 100 * SS), "Medic", font=big, fill=(0x3C, 0x8C, 0xE7, 255), anchor="lm")
    im.resize((w, h), Image.LANCZOS).save(path, optimize=True)


def write_all(folder):
    gen, pictures = os.path.join(folder, "src", "app", "gen"), os.path.join(folder, "assets")
    os.makedirs(gen, exist_ok=True)
    os.makedirs(pictures, exist_ok=True)
    note = "// DS Medic - made by tools/gen_assets.py. Do not edit.\n// SPDX-License-Identifier: MIT\n"
    out = [note + "//\n// Letters: Nunito, (c) The Nunito Project Authors, SIL Open Font License 1.1.\n"
           f"// Icons: Phosphor Icons, MIT License. Both are in tools/fonts. Drawn by {FREETYPE}.\n#include \"ui.h\"\n"]
    for name, font in TEXT_FONTS.items():
        out += text_font(name, *font)
    out += icons_c() + name_c()
    with open(os.path.join(gen, "assets.c"), "w") as f:
        f.write("\n".join(out))
    with open(os.path.join(gen, "icon_ids.h"), "w") as f:
        f.write(note + "typedef enum\n{\n    ICO_NONE = -1,\n")
        f.writelines(f"    ICO_{n},\n" for n, _ in icon_names())
        f.write("    ICO_COUNT\n} ui_icon_id;\n")
    make_logo(os.path.join(pictures, "logo.png"))
    for name, colours in ICONS.items():
        make_icon(os.path.join(pictures, name), colours)


def same_picture(a, b):
    """Pixel by pixel. The edges of the logo's letters may be a little lighter or darker with another Pillow."""
    a, b = Image.open(a).convert("RGBA"), Image.open(b).convert("RGBA")
    return a.size == b.size and max(high for _, high in ImageChops.difference(a, b).getextrema()) <= 40


def check():
    """Makes everything once more, somewhere else, and compares it with the files of the project."""
    made_by = re.search(r"Drawn by (FreeType [\d.]+)\.", open(os.path.join(ROOT, "src/app/gen/assets.c")).read())
    if made_by and made_by[1] != FREETYPE:
        print(f"assets: not compared. They were drawn by {made_by[1]}, and this is {FREETYPE}")
        return 0
    wrong = []
    with tempfile.TemporaryDirectory() as folder:
        write_all(folder)
        for name in ("src/app/gen/assets.c", "src/app/gen/icon_ids.h"):
            if open(os.path.join(folder, name)).read() != open(os.path.join(ROOT, name)).read():
                wrong.append(name)
        for name in ["assets/logo.png"] + ["assets/" + n for n in ICONS]:
            if not same_picture(os.path.join(folder, name), os.path.join(ROOT, name)):
                wrong.append(name)
    for name in wrong:
        print(f"{name} is not what tools/gen_assets.py makes: run make assets")
    print(f"assets: 6 files made again, {len(wrong)} different")
    return 1 if wrong else 0


if __name__ == "__main__":
    sys.exit(check() if "--check" in sys.argv else write_all(ROOT))
