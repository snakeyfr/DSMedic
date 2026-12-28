"""The Quick, Basic and Full checks on every console and with every kind of card: healthy ones and ones with faults.

SPDX-License-Identifier: MIT
"""
import os
import re

from cards import (R4_DLDI, card_akmenu, card_empty, card_pico, card_pico_broken, card_r4, card_twl,
                   card_twl_damaged)
from harness import SETTINGS_OFF, check, check_privacy, scenario
from images import patch_bytes


@scenario("twl_dsi_quick", "twl", "dsi", card_twl,
          desc="DSi in DSi mode from TWiLight Menu++: Quick Health Check, report, System Info, Full Report")
def _(s):
    s.boot().quick_check().save_report()
    s.press("A").until("firmware").shot("result_firmware")             # open the first result
    s.press("X").until("firmware").shot("result_again").press("B")     # and run its check again
    s.until("results").press("B")
    s.menu("tests").until("All Tests").press("DOWN").press("DOWN").press("RIGHT").shot("menu_nand").press("B")
    s.sysinfo()
    s.full_report(exists="A")
    s.simple("about_app", "about", "about")
    return s.exit()


@check
def _(c):
    c.exit_ok()
    c.head("basic", 0)
    c.head("dsi_mode", 1)
    c.head("model", "DSi")
    c.status("nand", "PASS")
    c.status("firmware", "PASS")
    c.status("storage", "PASS", "WARN")
    c.status("power", "PASS")
    c.status("clock", "PASS")
    c.status("memory", "PASS")
    c.status("setup", "PASS")
    c.status("slots", "INFO", "PASS")
    c.no_problems()
    c.report_saved()
    c.file("DSMedic/DSMedic_Report_2.txt", present=False)
    for t in ["Console", "CPU & Memory", "Firmware", "Wi-Fi", "Power", "Clock", "Storage", "NAND", "Slots",
              "Registers", "Software"]:
        c.text(r"^\[%s\]" % re.escape(t), "report")
    c.text(r"Unlaunch", "report")
    c.text(r"TWiLight", "report")
    check_privacy(c, masked=True)
    c.text(r"00:09:BF:xx:xx:xx", "report")
    # the DSi system version from the Version Data title, on two System Info pages
    c.sec_text("Console", r"System version \.+ 1\.4\.5U$")
    c.sec_text("Console", r"Serial \.+ TW\*{10} \(masked\)")
    c.sec_text("Software", r"DSi System Menu \.+ 1\.4\.5U$")
    for n in ["quick_results", "report_saved", "sysinfo_console", "sysinfo_regs", "sysinfo_soft", "about"]:
        c.screen(n)
    c.shot_text("full_report_saved", r"Report saved")
    c.shot_text("full_report_saved", r"Running diagnostics", present=False)     # the checks are done
    c.shot_text("result_firmware", r"Run again")
    c.shot_text("result_again", r"checked again at 10:0\d:\d\d")
    c.shot_text("menu_nand", r"NAND Health The DSi's internal .* PASS Health 100%, 0 bad blocks All Tests")
    c.shot_text("sysinfo_cpu", r"CPU & Memory 2/11 Console CPU & Memory Firmware Wi-Fi Power Clock Storage NAND Slots "
                               r"Registers Software")   # a button for every page


@scenario("twl_dsi_privacy_off", "twl", "dsi", card_twl,
          desc="Privacy mode switched off: serials, MAC, SSID and message appear in the report")
def _(s):
    s.boot().menu("settings").until("Settings").press("A").until("Settings").shot("settings_privacy_off").press("B")
    s.full_report()
    return s.exit()


@check
def _(c):
    c.exit_ok()
    c.report_saved()
    check_privacy(c, masked=False)
    c.text(r"Privacy mode: OFF|privacy[^\n]*off", "report")


@scenario("twl_dsi_faults", "twl", "dsi", card_twl_damaged, nand="dsinand_unl.img",
          settings=SETTINGS_OFF + "experimental=on\r\n",
          args=["--rtc-stopped", "--fw-bad-crc", "--battery", "0x01", "--cam-dead", "--mic-dead"],
          desc="Fault injection: stopped clock, firmware CRC error, damaged NAND with Unlaunch, almost empty "
               "battery, damaged TWiLight files, dead cameras and microphone")
def _(s):
    s.boot().quick_check(offer="A")
    s.until("msg Repair Mode").shot("repair_intro").press("A")
    s.until("repair list").shot("repair_list")
    s.press("A").until("repair detail").shot("repair_detail").press("B")
    s.until("repair list").press("DOWN").press("DOWN").press("DOWN").shot("repair_list_tip")
    s.press("B").until("results").shot("quick_results").save_report()
    s.press("B")
    s.menu("cameras").until("camera_inner_start").until("camera", 2000).shot("camera_dead").press("B")
    s.menu("audio").until("ask Audio test").press("A")
    for t in ("Left speaker", "Right speaker", "Frequency sweep"):
        s.until(f"ask {t}").press("A")
    s.until("Microphone: make noise").add("mic 6000").until("audio").shot("mic_dead").press("B")
    return s.exit()


@check
def _(c):
    c.exit_ok()
    c.status("clock", "FAIL")
    c.sec_text("Clock (RTC)", r"\[FAIL\] The clock stands still")
    c.status("firmware", "FAIL", "WARN")
    c.text(r"CRC")
    c.status("nand", "WARN", "FAIL")
    c.text(r"Unlaunch")
    c.status("power", "WARN", "FAIL")
    c.status("setup", "FAIL", "WARN")
    c.text(r"main menu is damaged|damaged \(bad header\)")
    c.status("camera", "FAIL")
    c.status("audio", "WARN")
    c.sec_text("Audio", r"\[WARN\] The microphone hardly responded to sound")
    c.report_saved()
    for n in ["quick_results_offer", "repair_intro", "repair_list", "repair_detail", "repair_list_tip"]:
        c.screen(n)


@scenario("twl_dsi_exfat", "twl", "dsi", card_twl, sd="exfat.img",
          desc="SD card formatted as exFAT")
def _(s):
    s.boot().simple("storage", "storage", "storage_exfat")
    return s.exit()


@check
def _(c):
    c.exit_ok()
    c.status("storage", "FAIL", "WARN")
    c.text(r"exFAT")


@scenario("twl_dsi_fat32_big", "twl", "dsi", card_twl, sd="fat32.img",
          desc="2.2 GB FAT32 SD card with 32 KB clusters and real files")
def _(s):
    s.boot().simple("storage", "storage", "storage_fat32")
    s.menu("settings").until("Settings").press("DOWN").press("A").until("Settings").press("B")  # thorough ON
    s.simple("storage", "storage", "storage_thorough")
    return s.exit()


@check
def _(c):
    c.exit_ok()
    c.status("storage", "PASS", "WARN")
    c.text(r"FAT32")
    c.text(r"32 KB")


@scenario("twl_dsi_dsmode", "twl", "dsi-dsmode", card_twl, basic=True,
          desc="DSi running DS Medic in DS mode: Basic Health Check")
def _(s):
    s.boot().quick_check("basic_results").save_report().press("B")
    s.wifi_scan()
    return s.exit()


@check
def _(c):
    c.exit_ok()
    c.head("basic", 1)
    c.head("dsi_mode", 0)
    # DS mode shows neither the serial number nor the main chip's: nothing is claimed about the board
    c.ok(c.r.head.get("model") == "DSi", "model is a DSi (%s)" % c.r.head.get("model"))
    c.sec_text("Console", r"Model \.+ Nintendo DSi / DSi XL")
    c.sec_text("Console", r"Motherboard \.+ not known")
    c.not_ran("nand")
    c.status("firmware", "PASS")
    c.status("clock", "PASS")
    c.status("wifi", "PASS", "INFO")
    c.report_saved()
    c.text(r"DS mode \(Basic Health Check\)", "report")


@scenario("twl_3ds", "twl", "3ds", card_twl,
          desc="3DS running DS Medic in DSi mode through TWiLight Menu++")
def _(s):
    s.boot().quick_check().press("B")
    s.sysinfo(shots=False)
    return s.exit()


@check
def _(c):
    c.exit_ok()
    c.ok("3DS" in c.r.head.get("model", ""), "model is a 3DS (%s)" % c.r.head.get("model"))
    c.ok(c.r.sec["nand"]["status"] != "FAIL", "NAND not failed on a 3DS (%s)" % c.r.sec["nand"]["status"])
    c.text(r"3DS")


@scenario("pico_dslite_basic", "pico", "dslite", card_pico, basic=True,
          desc="DS Lite booting the DSpico: Basic Health Check, slot-2 cartridge, System Info, every test")
def _(s):
    s.boot().quick_check("basic_results").save_report()
    s.press("B")
    s.sysinfo()
    s.buttons()
    s.until("input").press("B")
    s.touch_all()
    s.display()
    s.audio()
    s.wifi_scan()
    s.network()
    s.full_report(exists="Y")
    return s.exit()


@check
def _(c):
    c.exit_ok()
    c.head("basic", 1)
    c.head("dsi_mode", 0)
    c.ok("Lite" in c.r.head.get("model", ""), "model is a DS Lite (%s)" % c.r.head.get("model"))
    c.not_ran("nand")
    c.not_ran("camera")
    c.status("setup", "PASS")
    c.text(r"Pico Loader ARM9 present")
    c.status("slots", "PASS", "INFO")
    c.text(r"DSMEDIC TEST")
    c.status("input", "PASS")
    c.status("touch", "PASS")
    c.status("display", "PASS")
    c.text(r"Backlight responds to all 4 settings")
    c.status("audio", "PASS")
    c.status("wifi", "PASS", "INFO")
    c.status("network", "PASS")
    c.text(r"open/WEP only|WEP")
    c.text(r"Temperature")
    c.file("DSMedic/DSMedic_Report.txt")
    c.file("DSMedic/DSMedic_Report_2.txt")
    c.report_saved()
    c.text(r"DSpico", "report")
    c.text(r"Basic Health Check", "report")


@scenario("pico_ds_phat", "pico", "ds", card_pico, basic=True,
          desc="Original DS (phat): Basic Health Check, backlight on/off, touch tests")
def _(s):
    s.boot().quick_check("basic_results").press("B")
    s.display()
    s.touch_all()
    s.sysinfo(shots=False)
    return s.exit()


@check
def _(c):
    c.exit_ok()
    c.head("basic", 1)
    c.ok(c.r.head.get("model") == "DS", "model is an original DS (%s)" % c.r.head.get("model"))
    c.status("firmware", "PASS")
    c.status("power", "PASS", "INFO")
    c.sec_text("Battery & Power", r"A DS or DS Lite only tells OK from low")
    c.status("display", "PASS")
    c.text(r"Backlight responds to both settings")
    c.status("touch", "PASS")
    c.not_ran("nand")


@scenario("pico_dsi_dsmode", "pico", "dsi-dsmode", card_pico, basic=True,
          desc="DSi booting the DSpico in DS mode")
def _(s):
    s.boot().quick_check("basic_results").press("B")
    s.simple("slots", "slots", "slots_report")
    return s.exit()


@check
def _(c):
    c.exit_ok()
    c.head("basic", 1)
    c.ok(c.r.head.get("model") == "DSi", "model is a DSi (%s)" % c.r.head.get("model"))
    c.status("setup", "PASS")
    c.not_ran("nand")
    c.text(r"DSpico")


@scenario("pico_dsi_dsmode_r4", "pico", "dsi-dsmode", card_r4, basic=True, args=R4_DLDI,
          desc="The DSpico build on an original R4 in a DSi (DS mode only): NAND Health and Cameras are listed dimmed "
               "and explain which cards can; Setup Check names the card, finds the R4 kernel's files and says which "
               "build is made for it")
def _(s):
    s.boot()
    s.menu("nand").until("msg NAND Health").shot("nand_not_possible").press("A")
    s.menu("cameras").until("msg Cameras").press("A")
    s.simple("setup", "setup", "setup_r4")
    return s.exit()


@check
def _(c):
    c.exit_ok()
    c.shot_text("nand_not_possible", r"Not possible on your Original R4 / M3 Simply")
    c.shot_text("nand_not_possible", r"Use a supported card: a DSpico")
    c.sec_text("Setup Check", r"The Flashcart build of DS Medic is the one for\s+this card")
    c.not_ran("nand")
    c.not_ran("camera")
    c.sec_text("Setup Check", r"Card \.+ Original R4 / M3 Simply")
    c.sec_text("Setup Check", r"Driver \.+ R4\(DS\) - Revolution for DS \(v3\) \('R4TF'\)")
    c.sec_text("Setup Check", r"Menu files \.+ _DS_MENU\.DAT, _system_/")
    c.sec_text("Setup Check", r"Reports, repairs \.+ yes")
    c.sec_text("Setup Check", r"NAND and cameras: not possible on this start")
    c.sec_text("Setup Check", r"Pico Launcher", present=False)  # no DSpico checks on an R4
    c.status("setup", "PASS", "INFO")


@scenario("flash_dslite_supercard", "flash", "dslite", card_r4, basic=True,
          args=["--dldi", "SuperCard (SD Card)", "SCSD", "0x13"],
          desc="A SuperCard in the GBA slot of a DS Lite: the GBA slot can't be tested while DS Medic runs from it")
def _(s):
    s.boot()
    s.simple("slots", "slots", "slots_supercard")
    s.simple("setup", "setup")
    return s.exit()


@check
def _(c):
    c.exit_ok()
    c.sec_text("Slot-1 / Slot-2", r"GBA slot test: not possible with this card")
    c.sec_text("Slot-1 / Slot-2", r"Use a supported card: a flashcart\s+for the DS game card slot")
    c.sec_text("Slot-1 / Slot-2", r"Title \.+ DSMEDIC TEST", present=False)
    c.sec_text("Setup Check", r"Card \.+ SuperCard \(slot-2\)")
    c.sec_text("Setup Check", r"NAND, cameras \.+ not on a DS / DS Lite")


@scenario("flash_dslite_readonly", "flash", "dslite", card_r4, basic=True,
          args=["--dldi", "NEO Flash MK5 (NAND Flash)", "MK5N", "0x21"],
          desc="A card whose driver can only read: the report and the speed test say so instead of failing")
def _(s):
    s.boot()
    s.menu("report").until("msg Report not saved").shot("report_not_saved").press("A")
    s.until("DS Medic")
    s.simple("speed", "speed")
    s.simple("setup", "setup")
    return s.exit()


@check
def _(c):
    c.exit_ok()
    c.shot_text("report_not_saved", r"Neoflash MK5 \(NEO Flash MK5 \(NAND Flash\)\) can only read")
    c.shot_text("report_not_saved", r"Use a supported card")
    c.file("DSMedic/DSMedic_Report.txt", present=False)
    c.sec_text("Storage Speed", r"Not possible on this card")
    c.sec_text("Setup Check", r"Reports and repairs: not possible on this card")
    c.sec_text("Setup Check", r"built-in flash")


@scenario("pico_broken_setup", "pico", "dslite", card_pico_broken, basic=True,
          desc="DSpico card with a corrupt _picoboot.nds and a missing Pico Loader")
def _(s):
    s.boot().simple("setup", "setup", "setup_broken")
    return s.exit()


@check
def _(c):
    c.exit_ok()
    c.status("setup", "FAIL")
    c.text(r"_picoboot.nds\)? is damaged|Pico Launcher[^\n]*damaged")
    c.text(r"Pico Loader ARM9 missing")


@scenario("pico_other_menu", "pico", "dslite", card_akmenu, basic=True,
          desc="A DSpico with another menu and without a _pico folder: nothing is called missing")
def _(s):
    s.boot().simple("setup", "setup", "setup")
    return s.exit()


@check
def _(c):
    c.exit_ok()
    c.status("setup", "PASS")
    c.text(r"AKMenu-Next \(_picoboot\.nds\) OK")
    c.text(r"No _pico folder in the card's root")


@scenario("pico_no_menu_file", "pico", "dslite", card_empty, basic=True,
          desc="A DSpico whose menu file cannot be found: it did start, so that is no fault")
def _(s):
    s.boot().simple("setup", "setup", "setup")
    return s.exit()


@check
def _(c):
    c.exit_ok()
    c.status("setup", "PASS")
    c.text(r"No _picoboot\.nds in the card's root")


@scenario("pico_dsi", "pico", "dsi", card_pico,
          desc="DSi with full DSi-mode access through the DSpico: Quick Health Check with NAND")
def _(s):
    s.boot().quick_check().press("B")
    return s.exit()


@check
def _(c):
    c.exit_ok()
    c.head("basic", 0)
    c.status("nand", "PASS")
    c.status("setup", "PASS")
    c.text(r"DLDI")


@scenario("twl_no_card", "twl", "dsi", card_empty, sd=None,
          desc="No SD card block device (storage unavailable) and an empty card folder")
def _(s):
    s.boot().quick_check().press("B")
    return s.exit()


@check
def _(c):
    c.exit_ok()
    c.status("storage", "FAIL")
    c.status("setup", "WARN", "FAIL")


def nand_serial_xl(ctx):
    """The NAND copy's serial number becomes a DSi XL one (they start with W)."""
    patch_bytes(ctx["nand"], b"TW1234567890", b"WW1234567890")


@scenario("twl_board_dsi_xl", "twl", "dsi", card_twl, writable=True, prep=nand_serial_xl,
          args=["--main-chip", "2", "--wifi-board", "2"],
          desc="A DSi XL (its serial number begins with W): DS Medic calls it a Nintendo DSi XL, and System Info names "
               "its motherboard, C/UTL-CPU-01, how sure that is, and the day of the final factory test")
def _(s):
    s.boot().shot("xl_main")
    s.menu("sysinfo").until("i_console").shot("xl_console")
    for _ in range(8):
        s.press("DOWN")
    s.shot("xl_console_clues")
    return s.press("B").exit()


@check
def _(c):
    c.exit_ok()
    c.head("model", "DSi XL")
    c.shot_text("xl_main", r"Nintendo DSi XL")
    c.sec_text("Console", r"Model \.+ Nintendo DSi XL")
    c.sec_text("Console", r"Model number \.+ UTL-001")
    c.sec_text("Console", r"Motherboard \.+ C/UTL-CPU-01")
    c.sec_text("Console", r"How sure \.+ Likely")
    c.sec_text("Console", r"Main chip \.+ CPU TWL A")
    c.sec_text("Console", r"Wi-Fi card \.+ DWM-W024 or J27H020")
    c.sec_text("Console", r"Made \.+ 2009-02-13 \(factory log\)")
    c.sec_text("Console", r"Only the name printed on the board makes it certain")
    c.sec_text("Console", r"Serial \.+ WW\*+ \(masked\)")
    c.text(r"WW1234567890", present=False)  # privacy mode: the serial is masked
    c.shot_text("xl_console", r"C/UTL-CPU-01")


@scenario("twl_board_dsi_reva", "twl", "dsi", card_twl, args=["--main-chip", "2", "--wifi-board", "1"],
          desc="Reported from a real DSi: the wrong motherboard. The Wi-Fi card is a part that can be exchanged and "
               "says nothing about the board; the main chip's own number does: the second kind means C/TWL-CPU-10")
def _(s):
    s.boot().menu("sysinfo").until("i_console").shot("reva_console")
    return s.press("B").exit()


@check
def _(c):
    c.exit_ok()
    c.head("model", "DSi")
    c.sec_text("Console", r"Model \.+ Nintendo DSi$")
    c.sec_text("Console", r"Model number \.+ TWL-001")
    c.sec_text("Console", r"Motherboard \.+ C/TWL-CPU-10")
    c.sec_text("Console", r"How sure \.+ Likely")
    c.sec_text("Console", r"Main chip \.+ CPU TWL A")
    c.sec_text("Console", r"Wi-Fi card \.+ DWM-W015")
    c.shot_text("reva_console", r"C/TWL-CPU-10")


@scenario("twl_board_not_sure", "twl", "dsi", card_twl, args=["--main-chip", "0"],
          desc="The main chip's number cannot be read: the month of the NAND chip still gives a best guess, and System "
               "Info says that it is one")
def _(s):
    s.boot().menu("sysinfo").until("i_console").shot("console")
    return s.press("B").exit()


@check
def _(c):
    c.exit_ok()
    c.sec_text("Console", r"Main chip \.+", present=False)
    c.sec_text("Console", r"How sure \.+ Best guess")
    c.sec_text("Console", r"The NAND chip is from 2009-02")


def _no_backup(ctx):
    os.remove(os.path.join(ctx["card"], "nand.bin"))


@scenario("twl_setup_ak2i_inserted", "twl", "dsi", card_twl, prep=_no_backup,
          args=["--dldi", "Acekard AK2 (v2)", "RPGS", "0x23"],
          desc="Reported from a real DSi: Setup Check stuck at 55. DS Medic runs from the DSi's own SD card, so "
               "neither the empty card driver nor the one of an inserted AK2i costs points; Run again shows that it "
               "ran, and that the backup made meanwhile is seen")
def _(s):
    s.boot().menu("setup").until("setup").shot("setup").press("X").until("setup").shot("again")
    s.wait(120).tap(156, 155).until("setup").shot("later").press("B")
    s.menu("slots").until("slots").shot("slots").press("B")
    s.sysinfo()
    return s.exit()


@check
def _(c):
    c.exit_ok()
    c.status("setup", "WARN")     # only the backup is missing
    c.shot_text("setup", r"Flashcart not used \(DS Medic runs from the console's own SD card\)")
    c.shot_text("setup", r"took|No card driver", present=False)
    c.shot_text("again", r"checked again at 10:0\d:\d\d")
    later = [re.search(r"\b(10:0\d:\d\d)\b", c.shot_body(n)[1]) for n in ("again", "later")]
    c.ok(all(later) and later[0].group(1) != later[1].group(1), "the time changes each time")
    c.sec_text("Storage", r"Flashcart \.+ not used")
    c.sec_text("Storage", r"DLDI driver \.+ Acekard AK2")
    c.text(r"No card driver", present=False)


@scenario("flash_dslite_no_driver", "flash", "dslite", card_r4, basic=True,
          args=["--dldi", "Default (No interface)", "DLDI", "0"],
          desc="A flashcart that gave DS Medic no driver: there is no card then, and Setup Check says why and what "
               "to do")
def _(s):
    s.until("msg Basic Health Check").press("A").consent("B")     # nothing to keep the answer on: it asks each time
    s.until("DS Medic").menu("setup").until("setup").shot("setup").press("B")
    return s.exit()


@check
def _(c):
    c.exit_ok()
    c.status("setup", "FAIL")
    c.shot_text("setup", r"No card driver in DS Medic .*Start DS Medic from your card's menu")


@scenario("pico_ds_cold", "pico", "dslite", card_pico, basic=True, args=["--temp", "-5"],
          desc="A cold DS Lite: a temperature just below zero keeps its minus sign in System Info")
def _(s):
    s.boot().menu("gauge").until("power").shot("power").press("B").sysinfo()
    return s.exit()


@check
def _(c):
    c.exit_ok()
    c.sec_text("Battery & Power", r"Temperature", present=False)     # it says nothing about the battery
    c.sec_text("Power", r"Temperature \.+ -0\.5 .C")
    c.text(r"Temperature \.+ 0\.5", present=False)
