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
    ("sim/twl_feedback_send/*_keyboard_typed.png", "07_send_feedback.png"),
    ("emu/out/flash_dslite_basic/*_quick_results.png", "08_ds_lite_basic_check_melonDS.png"),
    ("sim/twl_server_first_start/*_consent.png", "09_diagnostics_choice.png"),
    ("sim/twl_nand_tools_switch/*_switch.png", "10_experimental_tools.png"),
    ("sim/twl_server_first_start/*_where.png", "11_where_your_data_goes.png"),
    ("sim/twl_server_first_start/*_delete_ask.png", "12_delete_my_data.png"),
    ("sim/twl_updates_beta/run1/*_about_beta.png", "13_updates.png"),
]


def social(screenshot, icon, out):
    """1200 x 630: the name and what it is on the left, the results of a check on the right."""
    img = Image.new("RGB", (1200, 630), "#f2f9f5")
    draw = ImageDraw.Draw(img)
    draw.rectangle((622, 0, 1200, 630), fill="#d6eae0")
    shot = Image.open(screenshot).convert("RGB")
    draw.rectangle((641, 41, 641 + shot.width + 17, 630), fill="#20342c")
    img.paste(shot, (650, 50))  # its lower end is cut off
    sign = Image.open(icon).convert("RGBA")
    sign = sign.resize((sign.width * 4, sign.height * 4), Image.NEAREST)
    img.paste(sign, (56, 84), sign)
    draw.text((54, 226), "DS Medic", "#182b24", ImageFont.load_default(112), stroke_width=2, stroke_fill="#182b24")
    for i, line in enumerate(("A health check for", "the DSi, DSi XL, DS and DS Lite")):
        draw.text((58, 384 + 48 * i), line, "#465e54", ImageFont.load_default(35))
    draw.text((58, 520), "Free and open source", "#076b46", ImageFont.load_default(31))
    img.save(out, optimize=True)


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
    social(os.path.join(out, "02_quick_health_check.png"), os.path.join(root, "assets", "icon_dspico.png"),
           os.path.join(out, "..", "social.png"))
    print("../social.png")
    return 0


if __name__ == "__main__":
    sys.exit(main())
