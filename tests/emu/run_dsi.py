#!/usr/bin/env python3
"""The real ROMs in DSi mode, in the emulator.

    python3 tests/emu/run_dsi.py HARNESS ROMDIR OUTDIR [--only a,b] [--list] [--jobs N]

No file of a real console is needed. melonDS starts with its own free boot ROMs, and the NAND is the one that
tests/tools/mknand.py makes up, encrypted by tests/tools/nandcrypt.py the way a DSi does it. After each run the NAND
is compared with the one before, sector by sector: DS Medic may only have changed what it said it would.

SPDX-License-Identifier: MIT
"""
import filecmp
import os
import re
import sys

from emulator import FW_MAC, FW_NICK, card_dsi, check, hidden_pico, main, scenario, second_start  # first
import nandcrypt
from cards import card_pico, card_r4
from images import nand_image, photo_fs
from screens import INFO_PAGES
from steps import (SETTINGS_NAND, card_bytes, check_twlcfg_fixed, check_twlm_settings_kept, enter_from_offer,
                   repair_open)

# what the made-up console must not give away: its serial number, console ID, NAND chip's ID and Wi-Fi address
SECRETS = ["TW1234567890", "%016X" % nandcrypt.MADE_UP[1], nandcrypt.MADE_UP[1].to_bytes(8, "little").hex().upper(),
           nandcrypt.MADE_UP[0].hex().upper(), nandcrypt.MADE_UP[0][::-1].hex().upper(), FW_MAC]


TWL = ("DSMedic_TWL.nds", card_dsi)
PICO = ("DSMedic_DSpico.nds", card_pico)
FLASH = ("DSMedic_Flashcart.nds", card_r4)


def common(c, build, root="sd:/"):
    """How every run in DSi mode ends: as it should, with a report that tells no secrets."""
    c.exit_ok("console restarted")  # leaving DS Medic leads back to the console's menu
    c.no_emulator_errors()
    c.report_saved()
    c.text(r"^Build     : " + build + "$")
    c.text(r"^Console   : Nintendo DSi .*emulator: melonDS")
    c.text(r"^Run from  : " + root + r"DSMedic_\w+\.nds$")
    c.durations_sane()
    text = re.sub(r"[ :-]", "", c.r.report or "").upper()
    c.ok(not [x for x in SECRETS if x.replace(":", "") in text], "no serial number, ID or address in the report")
    c.text(r"Nickname \.+ \(hidden, %d chars\)" % len(FW_NICK))


# ---------------------------------------------------------------------------

@scenario("dsi_health_check", *TWL, dsi="dsinand.img",
          desc="Quick Health Check of a DSi with a good NAND, its report, and every page of System Info")
def _(s):
    s.boot().add("charger off", "battery 11").quick_check().save_report()
    s.press("B").sysinfo().exit()


@check
def _(c):
    common(c, r"TWiLight Menu\+\+ build")
    c.nand_unchanged()
    c.reached("results", "msg Report saved", *INFO_PAGES, "ask Exit")
    c.no_problems()
    c.section("NAND Health", "PASS")
    c.section("Firmware & Settings", "PASS")
    c.section("Battery & Power", "PASS")
    c.section("Clock (RTC)", "PASS")
    c.section("Memory Test", "PASS")
    c.section("Setup Check", "WARN")  # there is no NAND backup on the card
    c.sec_text("NAND Health", r"\[PASS\] Partition table matches the DSi layout")
    c.sec_text("NAND Health", r"\[PASS\] All 6 essential files are fine")
    c.sec_text("NAND Health", r"\[PASS\] HWINFO_S: region USA")
    c.sec_text("NAND Health", r"\[PASS\] 11 system titles OK")
    c.sec_text("NAND Health", r"\[PASS\] Photo partition mounts \(3 photos\)")
    c.sec_text("NAND Health", r"\[PASS\] Bad blocks: 0 of 1920")
    c.sec_text("NAND Health", r"Read \.+ 240\.0 MB, 1920 blocks of 128 KB\n")  # each with one command, not in parts
    c.text(r"System version \.+ 1\.4\.5U")
    c.text(r"Serial \.+ TW\*{10}")
    c.text(r"Running in \.+ DSi \(TWL\) mode")
    c.text(r"Main RAM \.+ 16 MB")
    c.text(r"Device \.+ DSi SD card")
    c.text(r"\[PASS\] Battery: 3 of 4 bars")
    c.text(r"Charger \.+ not connected")
    c.text(r"BPTWL version \.+ 33")


@scenario("dsi_jailbreak", *TWL, dsi="dsinand_new.img",
          desc="A DSi with the newer Unlaunch installer's second System Menu folder and a homebrew title: no fault")
def _(s):
    s.boot().quick_check().save_report().press("B").exit()


@check
def _(c):
    common(c, r"TWiLight Menu\+\+ build")
    c.nand_unchanged()
    c.section("NAND Health", "PASS")
    c.sec_text("NAND Health", r"\[PASS\] Unlaunch 2\.0 is installed")
    c.sec_text("NAND Health", r"\[INFO\] 1 homebrew title, not signed by Nintendo")


@scenario("dsi_bad_blocks", *TWL, dsi="dsinand.img", args=["--nand-bad", "7875:1", "--nand-bad", "300000:1"],
          desc="Two places of the NAND cannot be read any more, one of them in a game: two bad blocks are normal, and "
               "the game's file is named")
def _(s):
    s.boot().quick_check().save_report().press("B").exit()


@check
def _(c):
    common(c, r"TWiLight Menu\+\+ build")
    c.nand_unchanged()
    c.sec_text("NAND Health", r"\[PASS\] Bad blocks: 2 of 1920")
    c.sec_text("NAND Health", r"That is normal: flash memory has a few bad blocks")
    c.sec_text("NAND Health", r"\[WARN\] A file is on a bad block")
    c.sec_text("NAND Health", r"^ +Block \d+: /title/00030004/4b475545/content/00000000\.app$")


@scenario("dsi_tests", *TWL, dsi="dsinand.img",
          desc="The tests that need the user: cameras, touch screen, buttons, display, sound, Wi-Fi, then the Full Report")
def _(s):
    s.boot()
    s.cameras()
    s.touch_all()
    s.buttons()
    s.until("input").press("B")
    s.display()
    s.audio()
    s.wifi_scan()
    s.full_report()
    s.exit()


@check
def _(c):
    common(c, r"TWiLight Menu\+\+ build")
    c.nand_unchanged()
    c.reached("camera", "touch_paint", "touch", "buttons", "display", "audio", "wifi", "msg Report saved", "ask Exit")
    c.section("Cameras", "PASS")
    for camera in ("Inner", "Outer"):  # the emulated cameras deliver 15 pictures a second
        c.number(camera + r" camera --\n\s+Frame rate \.+ ([\d.]+) fps", 14.5, 15.5)
    c.section("Touch Screen", "PASS")
    c.section("Buttons & Hinge", "PASS")
    c.section("Display", "PASS")
    c.section("Audio", "PASS", "WARN")
    c.section("Wi-Fi Scan", "PASS", "WARN", "INFO")
    c.text(r"Wi-Fi receives: 1 network found")


@scenario("dsi_battery", *TWL, dsi="dsinand.img",
          desc="Battery Test: with the charger in it does not start; then the battery is low after some minutes, and "
               "holding B stops it")
def _(s):
    s.boot().add("battery 15", "charger on").menu("battery").until("battery").press("A")
    s.until("msg Battery Test").shot("not_yet").press("A").add("charger off").wait(90).press("A")
    s.until("runtime").wait(7400).add("battery 3").wait(7400).shot("running").press("B", 150)
    s.until("battery").shot("page_after").press("B")
    s.full_report()
    s.exit()


@check
def _(c):
    common(c, r"TWiLight Menu\+\+ build")
    c.nand_unchanged()
    c.reached("battery", "msg Battery Test", "runtime", "battery", "msg Report saved")
    c.section("Battery & Power", "WARN")
    c.sec_text("Battery & Power", r"\[WARN\] Battery: 1 of 4 bars")
    c.sec_text("Battery & Power", r"Until the battery was low \.+ 0 h 04 min")
    c.sec_text("Battery & Power", r"\[INFO\] To compare it, let the test run until the console is off")


@scenario("dsi_tools", *TWL, dsi="dsinand.img", tester="gamecard readtest space",
          desc="Card speed, the fake card test, the Read Test of the files, Card Space, the game card test, and Save your "
               "photos; then the Full Report")
def _(s):
    s.boot()
    s.simple("speed", "speed", "speed")
    s.menu("fakecard").until("ask Fake card test").press("A").until("msg Only a part was tested", 9000).shot("fakecard")
    s.press("A")
    s.menu("readtest").until("ask3 Read Test").press("A").until("msg All your files can be read", 9000).press("A")
    s.menu("space").until("card_space", 9000).shot("space").press("B")
    s.menu("gamecard").until("ask Game Card Test").press("A").until("msg The card reads fine", 9000).shot("gamecard")
    s.press("A").until("ask Game Card Test").press("B")
    s.menu("repair")
    s.repair_tool("photos").until("ask Save your photos").press("A")
    s.until("msg Photos saved", 60000).shot("photos").press("A")
    s.full_report()
    s.exit()


@check
def _(c):
    common(c, r"TWiLight Menu\+\+ build")
    c.nand_unchanged()
    c.text(r"\[PASS\] The first 64\.0 MB are real: \d+ places in it kept their data")
    c.text(r"The card says it has 1022\.8 GB\. The rest is not in use")
    c.text(r"\[PASS\] Game card test: all \d+ reads were right")
    c.text(r"\[PASS\] Everything in use could be read")
    photo = photo_fs(nand_image("dsinand.img"))[2]
    for i in (1, 2, 3):
        name = f"HNI_{i:04d}.JPG"
        c.ok(card_bytes(c, "DSMedic/Photos/100NIN02/" + name) == photo(name)[1], f"{name} is on the card, whole")


# ---------------------------------------------------------------------------
# Repairs that write to the NAND

REPAIR = dict(dsi="dsinand_unl.img", settings=SETTINGS_NAND, args=["--sd-size", "512"])


def good_backup(ctx):
    """prep: a whole NAND backup of this console on the card, as other tools make one."""
    os.link(ctx["nand_before"], os.path.join(ctx["sd"], "nand_dsi_backup.bin"))


def check_repaired(c):
    """TWLCFG1.dat was rebuilt from its twin, and nothing else was touched."""
    n = c.nand_changes()
    c.ok(len(n) == 32 and n[-1] - n[0] == 31, f"only the 32 sectors of the damaged file changed ({len(n)} did)")
    c.decrypt_nand()
    check_twlcfg_fixed(c)
    c.log_text(r"Boot protection: TWiLight Menu\+\+ autorun on for sd:/DSMedic_TWL\.nds", count=1)
    c.log_text(r"PASS  NAND: TWLCFG1\.dat blank: repaired and verified \(32 sectors changed\)", count=1)
    c.log_text(r"Boot protection: TWiLight Menu\+\+'s settings put back", count=1)
    check_twlm_settings_kept(c)


@scenario("dsi_repair_nand", *TWL, **REPAIR,
          desc="A damaged file on the NAND: refused while the battery is low, then a NAND backup is made and checked, "
               "then the file is rebuilt from its twin")
def _(s):
    s.boot().add("charger off", "battery 3").quick_check(offer="A")
    enter_from_offer(s)
    repair_open(s)
    s.until("ask Battery too low").shot("too_low").add("charger on").press("A")
    s.until("ask NAND backup needed", 200000).shot("needed").press("A")
    s.until("msg NAND backup saved", 390000).shot("saved").press("A")
    s.until("warning strong").shot("warning").press("L+R+A")
    s.until("msg Repaired", 200000).shot("repaired").press("A")
    s.until("Repair Mode").press("B").until("results").save_report().press("B").exit()


@check
def _(c):
    common(c, r"TWiLight Menu\+\+ build")
    check_repaired(c)
    c.log_text(r"PASS  NAND backup saved and verified \(240 MB, with no\$gba footer\)", count=1)
    c.ok(filecmp.cmp(os.path.join(c.r.sd, "DSMedic", "nand_backup.bin"), c.r.nand_before, shallow=False),
         "the backup is byte for byte what the NAND was before the repair")
    c.sec_text("NAND Health", r"Blank/erased: /shared1/TWLCFG1\.dat", present=False)


@scenario("dsi_repair_power_button", *TWL, **REPAIR, prep=good_backup, again=["--sd-size", "512"],
          desc="The POWER button is pressed while a repair writes to the NAND: the repair is finished first, then the "
               "console restarts. At the next start all is well")
def _(s):
    s.boot().quick_check(offer="A")
    enter_from_offer(s)
    repair_open(s)
    s.until("warning strong", 200000).press("L+R+A").until("work repair").add("power 10").wait(3000)


@second_start
def _(s):
    s.boot().quick_check().save_report().press("B").exit()


@check
def _(c):
    c.ok("restarted" in c.r.first.result.get("reason", ""), "the POWER button restarted the console")
    common(c, r"TWiLight Menu\+\+ build")
    c.ok(not any("Interrupted" in x or "Boot protection" in x for x in c.r.snaps), "nothing had to be undone")
    check_repaired(c)
    c.sec_text("NAND Health", r"Blank/erased: /shared1/TWLCFG1\.dat", present=False)


@scenario("dsi_repair_power_cut", *TWL, dsi=REPAIR["dsi"], settings=REPAIR["settings"], prep=good_backup,
          args=REPAIR["args"] + ["--cut-nand-write", "17"], again=REPAIR["args"],
          desc="The power fails in the middle of writing to the NAND. The next start notices it and puts everything back")
def _(s):
    s.boot().quick_check(offer="A")
    enter_from_offer(s)
    repair_open(s)
    s.until("warning strong", 200000).press("L+R+A").wait(3000)


@second_start
def _(s):
    s.until("ask Interrupted repair").shot("interrupted").press("A")
    s.until("msg Repair undone", 20000).shot("undone").press("A")
    s.until("msg Boot protection").shot("settings_back").press("A")
    s.boot().quick_check(offer="B").save_report().press("B").exit()


@check
def _(c):
    c.ok("power cut" in c.r.first.result.get("reason", ""), "the first run ends with the power cut")
    common(c, r"TWiLight Menu\+\+ build")
    c.nand_unchanged()
    c.log_text(r"Interrupted repair undone", count=1)
    c.log_text(r"settings put back at start-up", count=1)
    check_twlm_settings_kept(c)


# ---------------------------------------------------------------------------
# The other builds, started from a flashcart

@scenario("dsi_pico", *PICO, dsi="dsinand.img", dldi=True,
          desc="DSpico build in DSi mode: it checks the NAND and the cameras, too")
def _(s):
    s.boot().quick_check().save_report().press("B")
    s.cameras()
    s.exit()


@check
def _(c):
    common(c, "DSpico build", "fat:/")
    c.nand_unchanged()
    c.reached("results", "camera", "ask Exit")
    c.section("NAND Health", "PASS")
    c.section("Setup Check", "PASS", "WARN")
    c.text(r"\[PASS\] Pico Launcher \(_picoboot\.nds\) OK")


@scenario("dsi_pico_two_cards", "DSMedic_DSpico.nds", sd_image="fat16.img", sd_prep=hidden_pico, dsi="dsinand.img",
          dldi=True, slot=card_dsi,
          desc="A DSpico with hidden files, and TWiLight Menu++ on the card in the DSi's own slot: the DSpico's is checked")
def _(s):
    s.boot().quick_check().save_report().press("B").exit()


@check
def _(c):
    common(c, "DSpico build", "fat:/")
    c.nand_unchanged()
    c.section("Setup Check", "PASS")
    c.text(r"\[PASS\] Pico Launcher \(_picoboot\.nds\) OK")
    c.sec_text("Setup Check", "missing", present=False)
    c.ok(not os.path.exists(os.path.join(c.r.dir, "slot", "DSMedic")), "nothing was written to the card in the DSi")


@scenario("dsi_flash", *FLASH, dsi="dsinand.img", dldi=True,
          desc="Flashcart build in DSi mode: it says that another build does more here, and checks what a DS has")
def _(s):
    s.boot().quick_check().save_report().press("B").exit()


@check
def _(c):
    common(c, "Flashcart build", "fat:/")
    c.nand_unchanged()
    c.reached("ask3 DSi mode detected", "DS Medic", "results", "ask Exit")
    c.section_absent("NAND Health")
    c.section("Firmware & Settings", "PASS")


if __name__ == "__main__":
    sys.exit(main(__doc__))
