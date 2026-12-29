#!/usr/bin/env python3
"""Copies the screenshots shown on the project page (README) and the home page
out of a test run, at twice the size with sharp pixels, into docs/screenshots/.
Then makes docs/social.png from one of them: chats and social media show it
next to a link to the home page.

    make sim emu                      # the simulator and emulator runs
    python3 tools/make_doc_shots.py build docs/screenshots

Every screenshot comes from a test run: the simulator's consoles and the
emulator's (melonDS, running the real .nds file). Their serial numbers and
addresses are made up for the tests. Needs Pillow.

SPDX-License-Identifier: MIT
"""
import glob
import os
import sys

from PIL import Image, ImageDraw, ImageFont

SHOTS = [
    ("sim/twl_dsi_quick/*_main_menu.png", "01_main_menu.png"),
    ("sim/twl_dsi_quick/*_quick_results.png", "02_quick_health_check.png"),
    ("sim/twl_repair_card/*_card_list.png", "03_repair_mode.png"),
    ("sim/twl_dsi_battery/*_page.png", "04_battery_test.png"),
    ("sim/twl_dsi_quick/*_sysinfo_console.png", "05_system_info.png"),
    ("sim/twl_dsi_interactive/*_buttons_report.png", "06_buttons_test.png"),
    ("sim/twl_nand_few_bad/*_result.png", "07_nand_health.png"),
    ("emu/out/flash_dslite_basic/*_quick_results.png", "08_ds_lite_basic_check_melonDS.png"),
    ("sim/twl_server_first_start/*_consent.png", "09_diagnostics_choice.png"),
    ("sim/twl_nand_tools_switch/*_switch.png", "10_experimental_tools.png"),
    ("sim/twl_server_first_start/*_where.png", "11_where_your_data_goes.png"),
    ("sim/twl_server_first_start/*_delete_ask.png", "12_delete_my_data.png"),
    ("sim/twl_updates_beta/run1/*_about_beta.png", "13_updates.png"),
]


def gradient(size, top, bottom):
    """From one colour in the top left corner to another one in the bottom right corner."""
    small = Image.new("RGB", (64, 64))
    for y in range(64):
        for x in range(64):
            t = (x + 2 * y) / 189
            small.putpixel((x, y), tuple(round(a + (b - a) * t) for a, b in zip(top, bottom)))
    return small.resize(size, Image.BICUBIC)


def open_ds(shot):
    """The two screens of a picture in an open DS, 940 x 1020."""
    ds = Image.new("RGBA", (940, 1020), (0, 0, 0, 0))
    draw = ImageDraw.Draw(ds)
    draw.rectangle((100, 470, 840, 550), fill="#c3d2e8")
    draw.rounded_rectangle((0, 0, 939, 494), 60, "#fcfdff")
    draw.rounded_rectangle((0, 526, 939, 1019), 60, "#fcfdff")
    # Each screen is 512 x 384 in the picture, with a gap of 12 rows between them
    for y, row in ((48, 0), (570, shot.height - 384)):
        draw.rounded_rectangle((198, y, 741, y + 407), 16, "#1b2b45")
        ds.paste(shot.crop((0, row, 512, row + 384)), (214, y + 12))
    for x in (74, 814):
        for y in (232, 254):
            draw.rectangle((x, y, x + 52, y + 9), fill="#9aabc6")
    draw.rounded_rectangle((82, 710, 118, 826), 4, "#9aabc6")
    draw.rounded_rectangle((42, 750, 158, 786), 4, "#9aabc6")
    for x, y in ((840, 716), (840, 820), (788, 768), (892, 768)):
        draw.ellipse((x - 20, y - 20, x + 20, y + 20), fill="#9aabc6")
    return ds


def social(screenshot, assets, fonts, out):
    """1200 x 630, as on the home page: the name and what it is on the left, a DS on the right."""
    img = gradient((2400, 1260), (0x12, 0x2E, 0x58), (0x0E, 0x5C, 0xBE))  # twice as big, for smooth edges
    draw = ImageDraw.Draw(img)
    ds = open_ds(Image.open(screenshot).convert("RGB"))
    img.paste(ds, (1350, 120), ds)
    logo = Image.open(os.path.join(assets, "logo.png"))
    sign = logo.crop((0, 0, 180, 200)).resize((288, 320), Image.LANCZOS)
    img.paste(sign, (100, 130), sign)

    def write(y, text, weight, size, colour):
        draw.text((120, y), text, colour, ImageFont.truetype(os.path.join(fonts, f"Nunito-{weight}.ttf"), size))

    write(440, "DS Medic", 900, 236, "#ffffff")
    write(780, "A health check for the", 700, 84, "#dce8f9")
    write(884, "DSi, DSi XL, DS and DS Lite", 700, 84, "#dce8f9")
    write(1050, "Free and open source", 700, 64, "#8ce0ff")
    img.resize((1200, 630), Image.LANCZOS).save(out, optimize=True)


def main():
    if len(sys.argv) != 3:
        sys.exit(__doc__)
    build, out = sys.argv[1], sys.argv[2]
    os.makedirs(out, exist_ok=True)
    missing = 0
    for pattern, name in SHOTS:
        found = sorted(glob.glob(os.path.join(build, pattern)))
        if not found:
            print(f"missing: {pattern}")
            missing += 1
            continue
        img = Image.open(found[0]).convert("RGB")
        img = img.resize((img.width * 2, img.height * 2), Image.NEAREST)
        img.save(os.path.join(out, name), optimize=True)
        print(f"{name}: {os.path.relpath(found[0], build)}")
    if missing:
        return 1
    root = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..")
    social(os.path.join(out, "01_check.png"), os.path.join(root, "assets"), os.path.join(root, "tools", "fonts"),
           os.path.join(out, "..", "social.png"))
    print("../social.png")
    return 0


if __name__ == "__main__":
    sys.exit(main())
