#!/usr/bin/env python3
"""Copies the screenshots shown on the project page (README) out of a test
run, at twice the size with sharp pixels, into docs/screenshots/.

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

from PIL import Image

SHOTS = [
    ("sim/twl_dsi_quick/*_main_menu.png", "01_main_menu.png"),
    ("sim/twl_dsi_quick/*_quick_results.png", "02_quick_health_check.png"),
    ("sim/twl_repair_card/*_card_list.png", "03_repair_mode.png"),
    ("sim/twl_battery_health/*_bh_verdict.png", "04_battery_health_test.png"),
    ("sim/twl_dsi_quick/*_sysinfo_console.png", "05_system_info.png"),
    ("sim/twl_dsi_interactive/*_touch_accuracy.png", "06_touch_screen_test.png"),
    ("sim/twl_feedback_send/*_keyboard_typed.png", "07_send_feedback.png"),
    ("emu/out/pico_dslite_basic/*_quick_results.png", "08_ds_lite_basic_check_melonDS.png"),
    ("sim/twl_server_first_start/*_consent.png", "09_diagnostics_choice.png"),
    ("sim/twl_tools_install/*_nand_warning.png", "10_nand_warning.png"),
    ("sim/twl_server_first_start/*_where.png", "11_where_your_data_goes.png"),
    ("sim/twl_server_first_start/*_delete_ask.png", "12_delete_my_data.png"),
]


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
    return 1 if missing else 0


if __name__ == "__main__":
    sys.exit(main())
