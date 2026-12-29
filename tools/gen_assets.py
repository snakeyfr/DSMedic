#!/usr/bin/env python3
"""DS Medic - makes the letters, icons and pictures that the app draws.

  src/app/gen/assets.c     the fonts, the icons and the name "DS Medic", as shapes with soft edges (4 bits for each
                           pixel): the app draws them in any colour
  src/app/gen/icon_ids.h   the names of the icons
  assets/icon*.png         the 32x32 icons of the three .nds files (each has its own colour, to tell them apart)
  assets/logo.png          the logo for the README
  assets/sign.png          only its sign, 512x512

The letters are Nunito, those of the logo DejaVu Sans, and the icons are Phosphor (tools/fonts, with their licences).
FreeType turns them into pixels.

  pip install freetype-py pillow
  python3 tools/gen_assets.py <repo root>          (make assets)
  python3 tools/gen_assets.py <repo root> --check  (exit 1 if they are not what comes out now)

SPDX-License-Identifier: MIT
"""
import colorsys
import os
import re
import sys
import tempfile

import freetype as ft
from PIL import Image, ImageChops, ImageDraw, ImageFont

ROOT = sys.argv[1] if len(sys.argv) > 1 else "."
FONTS = os.path.join(ROOT, "tools", "fonts")

# The icons of the .nds files: their hue, and how bright they are next to the pink that they are drawn in. Each build has
# its own colour, to tell them apart in a menu.
WHITE = (0xFF, 0xFF, 0xFF)
PINK, PINK_DARK, PINK_WHITE, PINK_HUE = (0xFF, 0x4F, 0xA3), (0xB8, 0x1E, 0x6E), (0xFF, 0xF4, 0xFA), 331
NOTHING = (0xFF, 0x00, 0xFF)
ICONS = {"icon.png": (152, 0.72), "icon_dspico.png": (PINK_HUE, 1.0), "icon_flashcart.png": (22, 0.94)}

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


def words_c(name, file, size, words, split=None):
    """Words of the logo as one shape. split: the letter that the second word begins with (it has another colour)."""
    face, px, pen, at = open_font(file, size), Shapes(), 0, 0
    parts = []
    for ch in words:
        if ch == split:
            at = pen
        parts.append((pen, shape(face, ch, hint=False)))
        pen += parts[-1][1][3]
    top = max(p[1][1] for p in parts)
    low = max(len(p[1][2]) - p[1][1] for p in parts)
    w = max(p + s[0] + len(s[2][0]) for p, s in parts if s[2])
    rows = [[0] * w for _ in range(top + low)]
    for pen, (x, t, bits, _) in parts:
        for j, row in enumerate(bits):
            for i, v in enumerate(row):
                rows[top - t + j][pen + x + i] = max(rows[top - t + j][pen + x + i], v)
    out = bytes_c(name + "_px", (px.add(rows), px.data)[1])
    return out + [f"const ui_shape {name} = {{ {w}, {len(rows)}, {at}, {name}_px }};", ""]


# --------------------------------------------------------------------------
# the logo: a green square with a white cross and a heartbeat, and the name in the letters of DejaVu Sans.
# server/src/site/style.js has the same sign for the website
# --------------------------------------------------------------------------

GREEN, DARK_GREEN, PALE_GREEN = (0x08, 0x86, 0x56), (0x05, 0x5E, 0x3D), (0xBF, 0xE6, 0xD4)
BEHIND, GREY = (0xCF, 0xEB, 0xDE), (0x44, 0x5C, 0x52)
SS = 4  # drawn this much bigger and then made smaller, for smooth edges


def sign_layers(size):
    """The square, the cross and the heartbeat, each as a picture that says where it is (0..255)."""
    one = size * SS / 32  # the sign is 32 units wide

    def layer(draw):
        im = Image.new("L", (size * SS, size * SS), 0)
        draw(ImageDraw.Draw(im))
        return im.resize((size, size), Image.LANCZOS)

    def cross(d):
        d.rectangle((13 * one, 5 * one, 19 * one - 1, 25 * one - 1), 255)
        d.rectangle((6 * one, 12 * one, 26 * one - 1, 18 * one - 1), 255)
    beat = [(x * one, y * one) for x, y in ((4, 26), (12, 26), (14, 22), (17, 28), (19, 26), (28, 26))]
    return (layer(lambda d: d.rounded_rectangle((one, one, 31 * one - 1, 31 * one - 1), 7 * one, 255)), layer(cross),
            layer(lambda d: d.line(beat, 255, round(2 * one), joint="curve")))


def make_sign(size):
    im = Image.new("RGBA", (size, size), GREEN + (0,))
    for where, colour in zip(sign_layers(size), (GREEN, WHITE, PALE_GREEN)):
        im = Image.alpha_composite(im, Image.merge("RGBA", [Image.new("L", im.size, v) for v in colour] + [where]))
    return im


def sign_c(size):
    """The three layers for the app's first screen."""
    out = []
    for name, im in zip(("square", "cross", "beat"), sign_layers(size)):
        left, top, right, bottom = im.getbbox()
        im = im.crop((0, top, size, bottom))
        px = Shapes()
        px.add([[round(im.getpixel((x, y)) / 17) for x in range(size)] for y in range(im.height)])
        out += bytes_c(f"sign_{name}_px", px.data)
        out += [f"const ui_shape ui_sign_{name} = {{ {size}, {im.height}, {top}, sign_{name}_px }};", ""]
    return out


def make_logo(path):
    """The sign and the name on a light green card, which can be read on a light and on a dark page."""
    w, h, k = 1100, 300, 5 * SS
    im = Image.new("RGBA", (w * SS, h * SS), (0, 0, 0, 0))
    d = ImageDraw.Draw(im)
    d.rounded_rectangle((0, 0, w * SS - 1, h * SS - 1), 36 * SS, BEHIND + (255,))
    big = ImageFont.truetype(os.path.join(FONTS, "DejaVuSans-Bold.ttf"), 30 * k)
    small = ImageFont.truetype(os.path.join(FONTS, "DejaVuSans.ttf"), 10 * k)
    x, y = 56 * k, 5 * k
    d.text((x, y), "DS", DARK_GREEN + (255,), big)
    d.text((x + big.getlength("DS "), y), "Medic", GREEN + (255,), big)
    d.text((x + 2 * k, 39 * k), "SYSTEM  DIAGNOSTIC", GREY + (255,), small)
    im = im.resize((w, h), Image.LANCZOS)
    sign = make_sign(212)
    im.alpha_composite(sign, (44, 44))
    im.save(path, optimize=True)


# --------------------------------------------------------------------------
# the icons of the .nds files
# --------------------------------------------------------------------------

def turned(rgb, hue, bright):
    """A colour with another hue, as strong as it was. bright: for strong colours, 1 leaves them as they are."""
    h, s, v = colorsys.rgb_to_hsv(*(c / 255 for c in rgb))
    v *= 1 - (1 - bright) * min(1, 2 * s)
    return tuple(round(c * 255) for c in colorsys.hsv_to_rgb((h + (hue - PINK_HUE) / 360) % 1, s, v))


def draw_icon():
    """The sign as 32x32 pixels. It is drawn in pink, the first colour that DS Medic had."""
    im = Image.new("RGBA", (32 * SS, 32 * SS), (0, 0, 0, 0))
    d = ImageDraw.Draw(im)
    d.rounded_rectangle((0, 0, 32 * SS - 1, 32 * SS - 1), radius=7 * SS, fill=PINK_DARK + (255,))
    d.rounded_rectangle((SS, SS, 31 * SS - 1, 31 * SS - 1), radius=6 * SS, fill=PINK + (255,))
    for x, y in ((3, 9), (9, 3)):  # half as wide and as high as each arm of the cross
        d.rounded_rectangle(((16 - x) * SS, (12 - y) * SS, (16 + x) * SS, (12 + y) * SS), radius=SS, fill=PINK_WHITE + (255,))
    beat = ((3, 26), (10, 26), (12, 23), (14, 29), (16, 21), (18, 27), (19, 26), (29, 26))
    d.line([(x * SS, y * SS) for x, y in beat], fill=PINK_DARK + (255,), width=int(1.6 * SS), joint="curve")
    return im.resize((32, 32), Image.LANCZOS)


def make_icon(path, hue, bright):
    """An icon with 16 colours, the first of them transparent: what a .nds file can hold."""
    im, flat = draw_icon(), Image.new("RGB", (32, 32), NOTHING)
    places = [(x, y) for y in range(32) for x in range(32) if im.getpixel((x, y))[3] >= 128]
    for at in places:
        *rgb, a = im.getpixel(at)
        flat.putpixel(at, tuple(int(c * (a / 255) + d * (1 - a / 255)) for c, d in zip(rgb, PINK_DARK)))
    few = flat.quantize(colors=15, method=Image.Quantize.MEDIANCUT, dither=Image.Dither.NONE)
    pal = few.getpalette()[:15 * 3]
    colours = [tuple(pal[i:i + 3]) for i in range(0, 15 * 3, 3)]
    keep = [c for c in colours if c != NOTHING]
    out = Image.new("P", (32, 32), 0)
    out.putpalette((NOTHING + sum((turned(c, hue, bright) for c in keep), ())).__add__((0,) * 768)[:768])
    for at in places:
        c = colours[few.getpixel(at)]
        out.putpixel(at, keep.index(c) + 1 if c in keep else 1)
    out.save(path, transparency=0)


def write_all(folder):
    gen, pictures = os.path.join(folder, "src", "app", "gen"), os.path.join(folder, "assets")
    os.makedirs(gen, exist_ok=True)
    os.makedirs(pictures, exist_ok=True)
    note = "// DS Medic - made by tools/gen_assets.py. Do not edit.\n// SPDX-License-Identifier: MIT\n"
    out = [note + "//\n// Letters: Nunito, (c) The Nunito Project Authors, SIL Open Font License 1.1.\n"
           "// Icons: Phosphor Icons, MIT License. The logo: DejaVu Sans, tools/fonts/DejaVu-LICENSE.txt.\n"
           f"// All of them are in tools/fonts. Drawn by {FREETYPE}.\n#include \"ui.h\"\n"]
    for name, font in TEXT_FONTS.items():
        out += text_font(name, *font)
    out += icons_c() + sign_c(64)
    out += words_c("ui_name", "DejaVuSans-Bold.ttf", 30, "DS Medic", split="M")
    out += words_c("ui_below_name", "DejaVuSans.ttf", 10, "SYSTEM  DIAGNOSTIC")
    with open(os.path.join(gen, "assets.c"), "w") as f:
        f.write("\n".join(out))
    with open(os.path.join(gen, "icon_ids.h"), "w") as f:
        f.write(note + "typedef enum\n{\n    ICO_NONE = -1,\n")
        f.writelines(f"    ICO_{n},\n" for n, _ in icon_names())
        f.write("    ICO_COUNT\n} ui_icon_id;\n")
    make_logo(os.path.join(pictures, "logo.png"))
    make_sign(512).save(os.path.join(pictures, "sign.png"), optimize=True)
    for name, look in ICONS.items():
        make_icon(os.path.join(pictures, name), *look)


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
        for name in ["assets/logo.png", "assets/sign.png"] + ["assets/" + n for n in ICONS]:
            if not same_picture(os.path.join(folder, name), os.path.join(ROOT, name)):
                wrong.append(name)
    for name in wrong:
        print(f"{name} is not what tools/gen_assets.py makes: run make assets")
    print(f"assets: 7 files made again, {len(wrong)} different")
    return 1 if wrong else 0


if __name__ == "__main__":
    sys.exit(check() if "--check" in sys.argv else write_all(ROOT))
