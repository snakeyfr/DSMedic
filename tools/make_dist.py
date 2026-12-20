#!/usr/bin/env python3
"""Builds the release zip dist/DSMedic_v<VERSION>.zip.

    make_dist.py VERSION

Layout of the zip:

    DSMedic_v<VERSION>/
        README.md, LICENSE
        DSpico/DSMedic_Pico.nds           for the DSpico (Pico Launcher)
        TWiLightMenu/DSMedic_TWL.nds      for TWiLight Menu++ / Unlaunch
        screenshots/                      from the simulator and emulator runs
        sample-reports/                   reports written during the tests
        test-results/                     unit, simulator and emulator summaries
        source/                           the source tree, without build output

Run "make check-all" first so the test results and screenshots are current;
missing ones are skipped with a warning.
"""
import os
import sys
import zipfile

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), ".."))
B = os.path.join(ROOT, "build")

ROMS = [("build/DSMedic_Pico.nds", "DSpico/DSMedic_Pico.nds"),
        ("build/DSMedic_TWL.nds", "TWiLightMenu/DSMedic_TWL.nds")]

# (source under build/, name in the zip). sim = DS Medic code run by the PC
# simulator; emu = the real ROM in melonDS.
SHOTS = [
    ("sim/twl_dsi_quick/000_main_menu.png", "01_dsi_main_menu.png"),
    ("sim/twl_dsi_quick/001_quick_results.png", "02_dsi_quick_health_check.png"),
    ("sim/twl_dsi_interactive/030_nand_report.png", "03_dsi_nand_health.png"),
    ("sim/twl_dsi_quick/004_sysinfo_console.png", "04_dsi_system_info_console.png"),
    ("sim/twl_dsi_quick/005_sysinfo_cpu.png", "05_dsi_system_info_cpu.png"),
    ("sim/twl_dsi_interactive/006_touch_report.png", "06_dsi_touch_screen.png"),
    ("sim/twl_dsi_interactive/001_buttons_live.png", "07_dsi_buttons_and_hinge.png"),
    ("sim/twl_dsi_interactive/008_display_bars.png", "08_dsi_display_colour_bars.png"),
    ("sim/twl_dsi_interactive/014_mic_loud.png", "09_dsi_microphone.png"),
    ("sim/twl_dsi_interactive/016_camera_inner.png", "10_dsi_camera.png"),
    ("sim/twl_dsi_interactive/020_wifi_scan.png", "11_dsi_wifi_scan.png"),
    ("sim/twl_dsi_interactive/022_network_report.png", "12_dsi_network_test.png"),
    ("sim/twl_dsi_battery_worn/001_quick_results.png", "13_dsi_worn_battery.png"),
    ("sim/twl_dsi_faults/001_quick_results.png", "14_dsi_faults_found.png"),
    ("emu/out/pico_dslite_basic/000_basic_notice.png", "20_dslite_dspico_basic_notice_melonDS.png"),
    ("emu/out/pico_dslite_basic/002_quick_results.png", "21_dslite_basic_health_check_melonDS.png"),
    ("emu/out/pico_dslite_basic/004_sysinfo_console.png", "22_dslite_system_info_melonDS.png"),
    ("emu/out/pico_dslite_interactive/002_touch_accuracy.png", "23_dslite_touch_accuracy_melonDS.png"),
    ("emu/out/pico_dslite_interactive/017_wifi_scan.png", "24_dslite_wifi_scan_melonDS.png"),
    ("emu/out/twl_dslite_fat32/005_setup_check.png", "25_dslite_twilight_setup_check_melonDS.png"),
]

REPORTS = [
    ("sim/twl_dsi_quick/card/DSMedic/DSMedic_Report.txt", "DSi_TWiLight_simulated.txt"),
    ("sim/twl_dsi_faults/card/DSMedic/DSMedic_Report.txt", "DSi_with_faults_simulated.txt"),
    ("emu/out/pico_dslite_basic/sd/DSMedic/DSMedic_Report.txt", "DSLite_DSpico_real_ROM_in_melonDS.txt"),
    ("emu/out/pico_dslite_interactive/sd/DSMedic/DSMedic_Report.txt", "DSLite_full_report_real_ROM_in_melonDS.txt"),
]

RESULTS = [
    ("host/unittest.txt", "unit_tests.txt"),
    ("sim/summary.txt", "simulator_scenarios.txt"),
    ("emu/out/summary.txt", "emulator_scenarios.txt"),
]

SKIP_DIRS = {"build", "deps", "dist", ".git", "__pycache__"}


def source_files():
    for dirpath, dirnames, filenames in os.walk(ROOT):
        rel = os.path.relpath(dirpath, ROOT)
        dirnames[:] = sorted(d for d in dirnames if d not in SKIP_DIRS)
        for f in sorted(filenames):
            if f.endswith((".pyc", ".o", ".d")):
                continue
            yield os.path.join(dirpath, f), os.path.normpath(os.path.join(rel, f))


def main():
    if len(sys.argv) != 2:
        print(__doc__)
        return 2
    version = sys.argv[1]
    top = f"DSMedic_v{version}"
    out_dir = os.path.join(ROOT, "dist")
    os.makedirs(out_dir, exist_ok=True)
    out = os.path.join(out_dir, top + ".zip")
    missing = []
    with zipfile.ZipFile(out, "w", zipfile.ZIP_DEFLATED, compresslevel=9) as z:
        for src, dst in ROMS:
            p = os.path.join(ROOT, src)
            if not os.path.exists(p):
                print(f"error: {src} is missing - run make first", file=sys.stderr)
                return 1
            z.write(p, f"{top}/{dst}")
        z.write(os.path.join(ROOT, "README.md"), f"{top}/README.md")
        z.write(os.path.join(ROOT, "LICENSE"), f"{top}/LICENSE")
        for group, items in (("screenshots", SHOTS), ("sample-reports", REPORTS), ("test-results", RESULTS)):
            for src, dst in items:
                p = os.path.join(B, src)
                if os.path.exists(p):
                    z.write(p, f"{top}/{group}/{dst}")
                else:
                    missing.append(src)
        n = 0
        for path, rel in source_files():
            z.write(path, f"{top}/source/{rel}")
            n += 1
    for m in missing:
        print(f"warning: build/{m} not found (run make check-all)", file=sys.stderr)
    print(f"{out}: {os.path.getsize(out) // 1024} KB, {n} source files")
    return 0


if __name__ == "__main__":
    sys.exit(main())
