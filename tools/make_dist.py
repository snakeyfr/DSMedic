#!/usr/bin/env python3
"""Builds the release zip dist/DSMedic_v<VERSION>.zip.

    make_dist.py [main | beta]

The version and the build are the ones in src/core/common/dm_common.h. A beta
is named after both, like its release on GitHub: DSMedic_v1.5.0-beta.2.zip is
the second build of 1.5.0.

Layout of the zip:

    DSMedic_v<VERSION>/
        README.md, LICENSE
        TWiLightMenu/DSMedic_TWL.nds      for TWiLight Menu++ / Unlaunch
        DSpico/DSMedic_DSpico.nds         for the DSpico, in DSi mode and DS mode
        Flashcart/DSMedic_Flashcart.nds   for other flashcarts (R4, Acekard, DSTT, ...), DS mode
        screenshots/                      from the simulator and emulator runs
        sample-reports/                   reports written during the tests
        test-results/                     unit, simulator and emulator summaries
        source/                           the source tree, without build output

Run "make check-all" first so the test results and screenshots are current;
missing ones are skipped with a warning.

The three .nds files are also copied to dist/, and their sizes and checksums go
into the version's block in server/content/update.txt, from which the public
server offers the update. Publish exactly the files from dist/, and push
update.txt. (VERSION_DATE in the Makefile makes the same source give the same
files everywhere: BUILDING.md.)
"""
import datetime
import glob
import hashlib
import os
import re
import shutil
import sys
import zipfile

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), ".."))
B = os.path.join(ROOT, "build")

# by build, as the updates list calls them: (file, its place in the zip)
ROMS = {"twl": ("build/DSMedic_TWL.nds", "TWiLightMenu/DSMedic_TWL.nds"),
        "dspico": ("build/DSMedic_DSpico.nds", "DSpico/DSMedic_DSpico.nds"),
        "flashcart": ("build/DSMedic_Flashcart.nds", "Flashcart/DSMedic_Flashcart.nds")}
UPDATES = os.path.join(ROOT, "server", "content", "update.txt")
SOURCE = os.path.join(ROOT, "src", "core", "common", "dm_common.h")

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
    ("sim/twl_dsi_battery/*_page.png", "13_dsi_battery_test.png"),
    ("sim/twl_dsi_faults/*_quick_results.png", "14_dsi_faults_found.png"),
    ("sim/twl_repair_card/*_offer.png", "15_repair_mode_offer.png"),
    ("sim/twl_repair_card/*_card_list.png", "16_repair_mode_list.png"),
    ("sim/twl_repair_card/*_card_fatsync.png", "17_repair_mode_sd_card_repair.png"),
    ("sim/twl_repair_nand/*_warning_nand.png", "18_repair_mode_nand_warning.png"),
    ("sim/twl_repair_nand_backup/*_backup_saved.png", "19_repair_mode_nand_backup.png"),
    ("sim/twl_repair_nand/*_repaired.png", "20_repair_mode_repaired.png"),
    ("sim/twl_repair_card_retry/*_put_back.png", "21_repair_mode_failed_put_back.png"),
    ("sim/twl_repair_card_powercut/*_interrupted.png", "22_repair_mode_power_cut_undo.png"),
    ("sim/twl_repair_clock/*_clock_editor_changed.png", "23_repair_mode_clock.png"),
    ("sim/twl_repair_pixels/*_pixel_settings.png", "24_stuck_pixel_fixer_settings.png"),
    ("sim/twl_repair_pixels/*_pixel_place.png", "25_stuck_pixel_fixer_place.png"),
    ("sim/twl_nand_few_bad/*_result.png", "26_dsi_two_bad_blocks.png"),
    ("sim/twl_nand_few_bad/*_map.png", "27_dsi_map_of_the_blocks.png"),
    ("emu/out/flash_dslite_first_start/*_basic_notice.png", "30_dslite_basic_notice_melonDS.png"),
    ("emu/out/pico_dslite_basic/*_quick_results.png", "31_dslite_basic_health_check_melonDS.png"),
    ("emu/out/pico_dslite_basic/*_sysinfo_console.png", "32_dslite_system_info_melonDS.png"),
    ("emu/out/pico_dslite_interactive/*_touch_accuracy.png", "33_dslite_touch_accuracy_melonDS.png"),
    ("emu/out/pico_dslite_interactive/*_wifi_scan.png", "34_dslite_wifi_scan_melonDS.png"),
    ("emu/out/twl_dslite_fat32/*_setup_check.png", "35_dslite_twilight_setup_check_melonDS.png"),
    ("emu/out/pico_dslite_repair_fw_clock/*_repair_list.png", "36_dslite_repair_mode_melonDS.png"),
    ("emu/out/pico_dslite_repair_fw_clock/*_warning_fw.png", "37_dslite_firmware_repair_warning_melonDS.png"),
    ("emu/out/twl_dslite_repair_card/*_repair_list_after.png", "38_dslite_card_repaired_melonDS.png"),
    # diagnostics, updates and feedback
    ("sim/twl_server_first_start/*_consent.png", "40_diagnostics_choice.png"),
    ("sim/twl_server_first_start/*_upload_prompt.png", "41_diagnostics_upload_info.png"),
    ("sim/twl_diag_first_start/*_view_data.png", "42_diagnostics_view_data.png"),
    ("sim/twl_nand_tools_switch/*_switch.png", "43_experimental_tools.png"),
    ("sim/twl_more_tests/*_more_menu.png", "44_more_tests.png"),
    ("sim/twl_more_tests/*_clock_result.png", "45_clock_accuracy.png"),
    ("sim/twl_board_dsi_xl/*_xl_console.png", "46_system_info_dsi_xl_motherboard.png"),
    ("sim/twl_nand_jailbreak/*_nand.png", "47_nand_health_with_unlaunch.png"),
    ("sim/twl_tools_install/*_tools_list.png", "48_install_tools.png"),
    ("sim/twl_tools_install/*_nand_warning.png", "49_install_tools_nand_warning.png"),
    ("sim/twl_junk_repair/*_junk_list.png", "50_repair_mode_junk_files.png"),
    ("sim/twl_repair_files/*_files_detail.png", "51_repair_mode_file_download.png"),
    ("sim/twl_search_online/*_search_qr.png", "52_search_online_qr.png"),
    ("sim/twl_update_install/*_update_available.png", "53_check_for_updates.png"),
    ("sim/twl_feedback_send/*_keyboard_typed.png", "54_send_feedback_keyboard.png"),
    ("sim/twl_feedback_send/*_review.png", "55_send_feedback_review.png"),
    ("sim/pico_dslite_feedback_no_server/*_issue_qr.png", "56_send_feedback_qr_code.png"),
    ("sim/flash_dsi_on_sd/*_build_notice.png", "63_flashcart_build_in_dsi_mode.png"),
    ("sim/twl_whats_new/*_whats_new.png", "57_whats_new.png"),
    ("sim/twl_server_first_start/*_where.png", "60_where_your_data_goes.png"),
    ("sim/twl_server_first_start/*_delete_ask.png", "61_delete_my_data.png"),
    ("sim/twl_server_lists/*_qr_twilight.png", "62_install_tools_web_page.png"),
    ("emu/out/flash_dslite_feedback/*_typed.png", "58_dslite_send_feedback_melonDS.png"),
    ("emu/out/flash_dslite_feedback/*_issue_qr.png", "59_dslite_feedback_qr_melonDS.png"),
    # the test tools of 2.0
    ("sim/twl_full_checkup/*_question_1.png", "64_full_check_up.png"),
    ("sim/doc_tests/*_10_screen_lab.png", "65_screen_lab.png"),
    ("sim/doc_tests/*_11_sound_lab.png", "66_sound_lab.png"),
    ("sim/doc_tests/*_12_chip_test.png", "67_chip_test.png"),
    ("sim/doc_tests/*_13_live_monitor.png", "68_live_monitor.png"),
    ("sim/doc_tests/*_14_stress_test.png", "69_stress_test.png"),
]

REPORTS = [
    ("sim/twl_dsi_quick/card/DSMedic/DSMedic_Report.txt", "DSi_TWiLight_simulated.txt"),
    ("sim/twl_dsi_faults/card/DSMedic/DSMedic_Report.txt", "DSi_with_faults_simulated.txt"),
    ("sim/twl_repair_card/card/DSMedic/DSMedic_Report.txt", "DSi_after_Repair_Mode_simulated.txt"),
    ("sim/twl_repair_card/card/DSMedic/repair_log.txt", "DSi_repair_log_simulated.txt"),
    ("emu/out/pico_dslite_basic/sd/DSMedic/DSMedic_Report.txt", "DSLite_DSpico_real_ROM_in_melonDS.txt"),
    ("emu/out/flash_dslite_basic/sd/DSMedic/DSMedic_Report.txt", "DSLite_Flashcart_real_ROM_in_melonDS.txt"),
    ("emu/out/pico_dslite_interactive/sd/DSMedic/DSMedic_Report.txt", "DSLite_full_report_real_ROM_in_melonDS.txt"),
    ("emu/out/twl_dslite_repair_card/sd/DSMedic/DSMedic_Report.txt",
     "DSLite_after_Repair_Mode_real_ROM_in_melonDS.txt"),
    ("sim/twl_diag_upload/card/DSMedic/diagnostics_last.json", "DSi_diagnostics_report_sent_simulated.json"),
    ("emu/out/flash_dslite_feedback/sd/DSMedic/feedback/feedback_0001.txt",
     "DSLite_feedback_saved_real_ROM_in_melonDS.txt"),
]

RESULTS = [
    ("host/unittest.txt", "unit_tests.txt"),
    ("sim/summary.txt", "simulator_scenarios.txt"),
    ("emu/out/summary.txt", "emulator_scenarios.txt"),
    ("emu/dsi/summary.txt", "emulator_dsi_mode_scenarios.txt"),
    ("emu/online/summary.txt", "emulator_online_scenarios.txt"),
    ("server_test/summary.txt", "app_with_its_server.txt"),
]

SKIP_DIRS = {"build", "deps", "dist", "__pycache__", "node_modules"}


def source_files():
    """The source tree. Hidden files and folders stay out (.git, and a .dev.vars with a password in it)."""
    for dirpath, dirnames, filenames in os.walk(ROOT):
        rel = os.path.relpath(dirpath, ROOT)
        dirnames[:] = sorted(d for d in dirnames if d not in SKIP_DIRS and not d.startswith("."))
        for f in sorted(filenames):
            if f.endswith((".pyc", ".o", ".d", "-server-key.txt")) or (f.startswith(".") and f != ".gitignore"):
                continue
            yield os.path.join(dirpath, f), os.path.normpath(os.path.join(rel, f))


def version_of_source():
    """The version and the build that the .nds files have: ("1.4.0", "2")."""
    with open(SOURCE, encoding="utf-8") as f:
        found = dict(re.findall(r'#define (DM_VERSION_STR|DM_BUILD) "([^"]+)"', f.read()))
    return found["DM_VERSION_STR"], found["DM_BUILD"]


def put_update(version, beta):
    """Writes this build's sizes and checksums into its block of the public server's updates list."""
    server = os.path.join(B, "server.txt")
    words = open(server).read().split() if os.path.exists(server) else []
    if len(words) < 3:  # its address and its two public keys
        what = "SERVER_SIGN_KEY, so nothing could be unlocked on it" if words else "a server"
        print(f"warning: this build has no {what}. server/content/update.txt was left alone", file=sys.stderr)
        return
    files = ""
    for edition, (path, _) in ROMS.items():
        with open(os.path.join(ROOT, path), "rb") as f:
            data = f.read()
        files += (f"[file]\nedition = {edition}\nfile    = {version}/{os.path.basename(path)}\nsize    = {len(data)}\n"
                  f"sha1    = {hashlib.sha1(data).hexdigest()}\nsha256  = {hashlib.sha256(data).hexdigest()}\n")
    with open(UPDATES, encoding="utf-8") as f:
        text = f.read()
    head, *blocks = re.split(r"^(?=\[update\]\s*$)", text, flags=re.M)
    date = f"date    = {datetime.date.today().isoformat()}\n" + ("branch  = beta\n" if beta else "")
    for i, block in enumerate(blocks):
        if re.search(rf"^version\s*=\s*{re.escape(version)}\s*$", block, re.M):
            top, *old = re.split(r"^(?=\[file\]\s*$)", block, maxsplit=1, flags=re.M)
            if old and old[0].strip() == files.strip():
                return
            if old:
                print(f"note: {version} was built before. If those files are on the releases page already, replace "
                      "them with the ones in dist/", file=sys.stderr)
            top = re.sub(r"^(date|branch)\s*=.*\n", "", top, flags=re.M)
            top = re.sub(r"^(version\s*=.*\n)", lambda m: m.group(1) + date, top, count=1, flags=re.M)
            blocks[i] = top.rstrip("\n") + "\n" + files + ("\n" if i + 1 < len(blocks) else "")
            break
    else:
        blocks.insert(0, f"[update]\nversion = {version}\n{date}{files}" + ("\n" if blocks else ""))
        print(f"note: {version} has no notes in server/content/update.txt: the console will show none", file=sys.stderr)
    with open(UPDATES + ".tmp", "w", encoding="utf-8", newline="\n") as f:
        f.write(head + "".join(blocks))
    os.replace(UPDATES + ".tmp", UPDATES)
    print(f"server/content/update.txt: {version} has this build's files now")


def main():
    branch = sys.argv[1] if len(sys.argv) == 2 else "main"
    if len(sys.argv) > 2 or branch not in ("main", "beta"):
        print(__doc__)
        return 2
    version, build = version_of_source()
    beta = branch == "beta"
    top = f"DSMedic_v{version}" + (f"-beta.{build}" if beta else "")
    out_dir = os.path.join(ROOT, "dist")
    os.makedirs(out_dir, exist_ok=True)
    out = os.path.join(out_dir, top + ".zip")
    missing = []
    for src, _ in ROMS.values():
        if not os.path.exists(os.path.join(ROOT, src)):
            print(f"error: {src} is missing - run make first", file=sys.stderr)
            return 1
    put_update(f"{version}.{build}", beta)  # first: the zip holds the source too
    with zipfile.ZipFile(out, "w", zipfile.ZIP_DEFLATED, compresslevel=9) as z:
        for src, dst in ROMS.values():
            z.write(os.path.join(ROOT, src), f"{top}/{dst}")
            shutil.copyfile(os.path.join(ROOT, src), os.path.join(out_dir, os.path.basename(src)))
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
