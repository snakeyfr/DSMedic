#!/usr/bin/env python3
"""Puts the icons that the website uses into server/src/site/icons.js.

  npm pack @phosphor-icons/core@2.1.1     (and unpack it)
  python3 tools/fonts/site_icons.py <folder of @phosphor-icons/core>

SPDX-License-Identifier: MIT
"""
import os
import re
import sys

OUT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "server", "src", "site", "icons.js")
NAMES = """arrow-right arrows-clockwise battery-high camera cardholder chart-bar chat-circle-dots check-circle clock cpu
database download-simple file-text flask floppy-disk game-controller gear-six github-logo globe grid-nine hand-pointing
hard-drives images infinity lock-key magnifying-glass memory monitor moon palette prohibit pulse puzzle-piece
shield-check sim-card speaker-high squares-four sun wave-sine wifi-high wrench""".split()

HEAD = """// DS Medic server - the icons of the pages, made by tools/fonts/site_icons.py. Do not edit.
// They are from Phosphor Icons 2.1.1 (https://phosphoricons.com), MIT License: tools/fonts/Phosphor-MIT.txt
// SPDX-License-Identifier: MIT
import { html } from '../shared/html.js';

const PATHS = {
"""
TAIL = """};

// One of them, as high as the letters around it.
export const icon = (name) => html`<svg class="i" viewBox="0 0 256 256" width="24" height="24" fill="currentColor" aria-hidden="true"><path d="${PATHS[name]}"></path></svg>`;
"""


def main(folder):
    with open(OUT, "w") as f:
        f.write(HEAD)
        for name in NAMES:
            svg = open(os.path.join(folder, "assets", "fill", name + "-fill.svg")).read()
            paths = re.findall(r'<path d="([^"]+)"/>', svg)
            assert paths and svg.count("<") == 2 + len(paths), f"{name}: more than paths in it"
            f.write(f"  '{name}': '{''.join(paths)}',\n")
        f.write(TAIL)


if __name__ == "__main__":
    main(sys.argv[1])
