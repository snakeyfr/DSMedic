#!/usr/bin/env python3
"""Builds the release zip dist/DSMedic_v<VERSION>.zip.

    make_dist.py VERSION

Layout of the zip:

    DSMedic_v<VERSION>/
        README.md, LICENSE
        Flashcart/DSMedic_Flashcart.nds   for flashcarts (DSpico, R4, Acekard, DSTT, ...)
        TWiLightMenu/DSMedic_TWL.nds      for TWiLight Menu++ / Unlaunch
        screenshots/                      from the simulator and emulator runs
        sample-reports/                   reports written during the tests
        test-results/                     unit, simulator and emulator summaries
        source/                           the source tree, without build output

Run "make check-all" first so the test results and screenshots are current;
missing ones are skipped with a warning.
"""
import glob
import os
import sys
import zipfile

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), ".."))
B = os.path.join(ROOT, "build")

ROMS = [("build/DSMedic_Flashcart.nds", "Flashcart/DSMedic_Flashcart.nds"),
        ("build/DSMedic_TWL.nds", "TWiLightMenu/DSMedic_TWL.nds")]

# (source under build/, name in the zip). sim = DS Medic code run by the PC
# simulator; emu = the real ROM in melonDS. Screenshots are named by the
# scenario's shot name: "*_" stands for the number the runner gave it.
SHOTS = [
    ("sim/twl_dsi_quick/*_main_menu.png", "01_dsi_main_menu.png"),
    ("sim/twl_dsi_quick/*_quick_results.png", "02_dsi_quick_health_check.png"),
    ("sim/twl_dsi_interactive/*_nand_report.png", "03_dsi_nand_health.png"),
    ("sim/twl_dsi_quick/*_sysinfo_console.png", "04_dsi_system_info_console.png"),
    ("sim/twl_dsi_quick/*_sysinfo_cpu.png", "05_dsi_system_info_cpu.png"),
    ("sim/twl_dsi_interactive/*_touch_report.png", "06_dsi_touch_screen.png"),
    ("sim/twl_dsi_interactive/*_buttons_live.png", "07_dsi_buttons_and_hinge.png"),
    ("sim/twl_dsi_interactive/*_display_bars.png", "08_dsi_display_colour_bars.png"),
    ("sim/twl_dsi_interactive/*_mic_loud.png", "09_dsi_microphone.png"),
    ("sim/twl_dsi_interactive/*_camera_inner.png", "10_dsi_camera.png"),
    ("sim/twl_dsi_interactive/*_wifi_scan.png", "11_dsi_wifi_scan.png"),
    ("sim/twl_dsi_interactive/*_network_report.png", "12_dsi_network_test.png"),
    ("sim/twl_dsi_battery_worn/*_quick_results.png", "13_dsi_worn_battery.png"),
    ("sim/twl_dsi_faults/*_quick_results.png", "14_dsi_faults_found.png"),
    ("sim/twl_repair_card/*_offer.png", "15_repair_mode_offer.png"),
    ("sim/twl_repair_card/*_card_list.png", "16_repair_mode_list.png"),
    ("sim/twl_repair_card/*_card_fatsync.png", "17_repair_mode_sd_card_repair.png"),
    ("sim/twl_repair_nand/*_warning_nand.png", "18_repair_mode_nand_warning.png"),
    ("sim/twl_repair_nand/*_backup_found.png", "19_repair_mode_nand_backup.png"),
    ("sim/twl_repair_nand/*_repaired.png", "20_repair_mode_repaired.png"),
    ("sim/twl_repair_card_retry/*_put_back.png", "21_repair_mode_failed_put_back.png"),
    ("sim/twl_repair_card_powercut/*_interrupted.png", "22_repair_mode_power_cut_undo.png"),
    ("sim/twl_repair_clock/*_clock_editor_changed.png", "23_repair_mode_clock.png"),
    ("sim/twl_repair_pixels/*_pixel_settings.png", "24_stuck_pixel_fixer_settings.png"),
    ("sim/twl_repair_pixels/*_pixel_place.png", "25_stuck_pixel_fixer_place.png"),
    ("emu/out/pico_dslite_basic/*_basic_notice.png", "30_dslite_dspico_basic_notice_melonDS.png"),
    ("emu/out/pico_dslite_basic/*_quick_results.png", "31_dslite_basic_health_check_melonDS.png"),
    ("emu/out/pico_dslite_basic/*_sysinfo_console.png", "32_dslite_system_info_melonDS.png"),
    ("emu/out/pico_dslite_interactive/*_touch_accuracy.png", "33_dslite_touch_accuracy_melonDS.png"),
    ("emu/out/pico_dslite_interactive/*_wifi_scan.png", "34_dslite_wifi_scan_melonDS.png"),
    ("emu/out/twl_dslite_fat32/*_setup_check.png", "35_dslite_twilight_setup_check_melonDS.png"),
    ("emu/out/pico_dslite_repair_fw_clock/*_repair_list.png", "36_dslite_repair_mode_melonDS.png"),
    ("emu/out/pico_dslite_repair_fw_clock/*_warning_fw.png", "37_dslite_firmware_repair_warning_melonDS.png"),
    ("emu/out/twl_dslite_repair_card/*_repair_list_after.png", "38_dslite_card_repaired_melonDS.png"),
    # new in 1.2.0
    ("sim/twl_diag_first_start/*_consent.png", "40_diagnostics_choice.png"),
    ("sim/twl_diag_first_start/*_upload_prompt.png", "41_diagnostics_upload_info.png"),
    ("sim/twl_diag_first_start/*_view_data.png", "42_diagnostics_view_data.png"),
    ("sim/twl_battery_health/*_bh_verdict.png", "43_battery_health_test.png"),
    ("sim/twl_more_tests/*_more_menu.png", "44_more_tests.png"),
    ("sim/twl_more_tests/*_clock_result.png", "45_clock_accuracy.png"),
    ("sim/twl_board_dsi_xl/*_xl_console.png", "46_system_info_dsi_xl_motherboard.png"),
    ("sim/twl_simple_view/*_simple_again.png", "47_results_in_plain_words.png"),
    ("sim/twl_tools_install/*_tools_list.png", "48_install_tools.png"),
    ("sim/twl_tools_install/*_nand_warning.png", "49_install_tools_nand_warning.png"),
    ("sim/twl_junk_repair/*_junk_list.png", "50_repair_mode_junk_files.png"),
    ("sim/twl_repair_files/*_files_detail.png", "51_repair_mode_file_download.png"),
    ("sim/twl_search_online/*_search_qr.png", "52_search_online_qr.png"),
    ("sim/twl_update_install/*_update_available.png", "53_check_for_updates.png"),
    ("sim/twl_feedback_send/*_keyboard_typed.png", "54_send_feedback_keyboard.png"),
    ("sim/twl_feedback_send/*_review.png", "55_send_feedback_review.png"),
    ("sim/pico_dslite_feedback_no_server/*_issue_qr.png", "56_send_feedback_qr_code.png"),
    ("sim/twl_whats_new/*_whats_new.png", "57_whats_new.png"),
    ("emu/out/pico_dslite_feedback/*_typed.png", "58_dslite_send_feedback_melonDS.png"),
    ("emu/out/pico_dslite_feedback/*_issue_qr.png", "59_dslite_feedback_qr_melonDS.png"),
]

REPORTS = [
    ("sim/twl_dsi_quick/card/DSMedic/DSMedic_Report.txt", "DSi_TWiLight_simulated.txt"),
    ("sim/twl_dsi_faults/card/DSMedic/DSMedic_Report.txt", "DSi_with_faults_simulated.txt"),
    ("sim/twl_repair_card/card/DSMedic/DSMedic_Report.txt", "DSi_after_Repair_Mode_simulated.txt"),
    ("sim/twl_repair_card/card/DSMedic/repair_log.txt", "DSi_repair_log_simulated.txt"),
    ("emu/out/pico_dslite_basic/sd/DSMedic/DSMedic_Report.txt", "DSLite_Flashcart_real_ROM_in_melonDS.txt"),
    ("emu/out/pico_dslite_interactive/sd/DSMedic/DSMedic_Report.txt", "DSLite_full_report_real_ROM_in_melonDS.txt"),
    ("emu/out/twl_dslite_repair_card/sd/DSMedic/DSMedic_Report.txt",
     "DSLite_after_Repair_Mode_real_ROM_in_melonDS.txt"),
    ("sim/twl_diag_upload/card/DSMedic/diagnostics_last.json", "DSi_diagnostics_report_sent_simulated.json"),
    ("emu/out/pico_dslite_feedback/sd/DSMedic/feedback/feedback_0001.txt",
     "DSLite_feedback_saved_real_ROM_in_melonDS.txt"),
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
                found = sorted(glob.glob(os.path.join(B, src)))
                if found:
                    z.write(found[0], f"{top}/{group}/{dst}")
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
