#!/usr/bin/env python3
"""Cuts the fonts down to the letters and icons that DS Medic draws. Only needed after a change to icons.txt.
README.md has the versions, and the checksums of what comes out.

  npm pack @fontsource/nunito@6.0.1 @phosphor-icons/web@2.1.2 dejavu-fonts-ttf@2.37.3     (and unpack all three)
  pip install fonttools brotli
  python3 tools/fonts/cut.py <folder of @fontsource/nunito> <folder of @phosphor-icons/web> <folder of dejavu-fonts-ttf>

SPDX-License-Identifier: MIT
"""
import os
import re
import sys

from fontTools import subset
from fontTools.ttLib import TTFont

HERE = os.path.dirname(os.path.abspath(__file__))
# signs that stand between letters: made from Phosphor's bold icons (tools/gen_assets.py says where)
SIGNS = ["check", "x", "arrow-up", "arrow-down", "arrow-left", "arrow-right", "caret-right", "info", "warning", "heart"]


def cut(src, dst, codes):
    o = subset.Options()
    o.hinting = False
    o.layout_features = []
    font = TTFont(src, recalcTimestamp=False)  # so that the same font comes out every time
    font.flavor = None
    s = subset.Subsetter(o)
    s.populate(unicodes=codes)
    s.subset(font)
    font.save(os.path.join(HERE, dst))


def icon_codes(folder, style):
    """Name of each icon -> its place in the font, from the style sheet beside it."""
    css = open(os.path.join(folder, "src", style, "style.css")).read()
    return {n: int(c, 16) for n, c in re.findall(r'\.ph-([a-z0-9-]+):before\s*\{\s*content:\s*"\\([0-9a-f]+)"', css)}


def main(nunito, phosphor, dejavu):
    letters = list(range(0x20, 0x7F)) + list(range(0xA0, 0x100)) + [0x2022]
    for weight in (600, 700, 800, 900):
        cut(os.path.join(nunito, "files", f"nunito-latin-{weight}-normal.woff2"), f"Nunito-{weight}.ttf", letters)
    for name, words in (("DejaVuSans-Bold.ttf", "DS Medic"), ("DejaVuSans.ttf", "SYSTEM DIAGNOSTIC")):  # the logo
        cut(os.path.join(dejavu, "ttf", name), name, sorted({ord(c) for c in words}))
    names = [line.split() for line in open(os.path.join(HERE, "icons.txt")) if line.strip() and line[0] != "#"]
    fill, bold = icon_codes(phosphor, "fill"), icon_codes(phosphor, "bold")
    cut(os.path.join(phosphor, "src/fill/Phosphor-Fill.ttf"), "Phosphor-Fill.ttf", [fill[n] for _, n in names])
    cut(os.path.join(phosphor, "src/bold/Phosphor-Bold.ttf"), "Phosphor-Bold.ttf", [bold[n] for n in SIGNS])
    with open(os.path.join(HERE, "codes.txt"), "w") as f:
        f.write("# made by cut.py: where each icon is in the two Phosphor fonts\n")
        for n in sorted({n for _, n in names}):
            f.write(f"fill {n} {fill[n]:x}\n")
        for n in SIGNS:
            f.write(f"bold {n} {bold[n]:x}\n")


if __name__ == "__main__":
    main(*sys.argv[1:4])
