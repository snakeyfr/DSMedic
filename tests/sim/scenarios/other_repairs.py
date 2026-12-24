"""The other repairs: clock, firmware settings, stuck pixels, and tips for what DS Medic does not repair.

SPDX-License-Identifier: MIT
"""
import re

from cards import card_pico, card_r4, card_twl
from harness import check, scenario
from pictures import decode_qr
from pretend_server import uploads
from steps import SETTINGS_NAND, enter_from_offer, repair_from_menu, repair_open


@scenario("twl_repair_clock", "twl", "dsi", card_twl, args=["--rtc-reset"],
          desc="Clock reset to 2000-01-01: the date is set in the clock editor, written, read back and checked "
               "that it keeps counting")
def _(s):
    s.boot().quick_check(offer="A")
    enter_from_offer(s)
    repair_open(s)
    s.until("clock editor").shot("clock_editor")
    for k in ["RIGHT", "RIGHT", "RIGHT", "UP", "UP"]:  # hour + 2
        s.press(k)
    s.until("clock editor").shot("clock_editor_changed").press("A")
    s.until("ask Set the clock").press("A")
    s.until("msg Clock set", 200000).shot("clock_set").press("A")
    s.until("repair list").press("B")
    s.until("results").press("B")
    return s.exit()


@check
def _(c):
    c.exit_ok()
    c.status("clock", "PASS", "INFO")
    c.card_text("DSMedic/repair_log.txt", r"clock set to \d{4}-\d\d-\d\d 14:00 and checked", count=1)
    c.screen("clock_editor")
    c.screen("clock_set")


@scenario("twl_repair_clock_fail", "twl", "dsi", card_twl, args=["--rtc-reset", "--rtc-write-fail"],
          desc="The clock chip ignores the new time: DS Medic notices on read-back and puts the old settings back")
def _(s):
    s.boot().quick_check(offer="A")
    enter_from_offer(s)
    repair_open(s)
    s.until("clock editor").press("A")
    s.until("ask Set the clock").press("A")
    s.until("msg Failed - put back", 200000).shot("clock_put_back").press("A")
    s.until("repair list").press("B")
    s.until("results").press("B")
    return s.exit()


@check
def _(c):
    c.exit_ok()
    c.card_text("DSMedic/repair_log.txt", r"setting the clock failed .*old settings put back", count=1)
    c.screen("clock_put_back")


@scenario("pico_dslite_repair_firmware", "pico", "dslite", card_pico, basic=True, args=["--fw-bad-copy"],
          settings=SETTINGS_NAND,
          desc="A DS Lite with one damaged copy of its settings in the firmware, and the experimental tools switched on: "
               "L+R+A warning, firmware backup on the card, the copy is rebuilt from the good one and both read back "
               "intact")
def _(s):
    s.boot().quick_check(offer="A")
    enter_from_offer(s)
    repair_open(s)
    s.until("warning strong").shot("warning_fw").press("L+R+A")
    s.until("msg Repaired", 200000).shot("fw_repaired").press("A")
    s.until("repair list").press("B")
    s.until("results").press("B")
    return s.exit()


@check
def _(c):
    c.exit_ok()
    c.sec_text("Firmware & Settings", r"One settings copy is damaged", present=False)
    c.status("firmware", "PASS", "INFO", "WARN")
    c.file("DSMedic/firmware_backup.bin")
    c.card_text("DSMedic/repair_log.txt", r"settings copy . rebuilt from copy . and verified", count=1)
    c.screen("warning_fw")


@scenario("pico_dslite_firmware_advice", "pico", "dslite", card_pico, basic=True, args=["--fw-bad-copy"],
          desc="The same console with the experimental tools switched off, as DS Medic comes: the advice names the "
               "console's own menu, and nothing is written")
def _(s):
    s.boot().quick_check().press("B")
    s.menu("repair").until("msg Repair Mode").press("A").until("repair list").press("A")
    s.until("repair detail").shot("advice").press("B")
    s.until("repair list").press("B")
    return s.exit()


@check
def _(c):
    c.exit_ok()
    c.status("firmware", "WARN")
    c.shot_text("advice", r"Write the settings anew .*change any setting in the console's menu and save it")
    c.shot_text("advice", r"A: Repair|EXPERIMENTAL", present=False)
    c.file("DSMedic/firmware_backup.bin", present=False)
    c.file("DSMedic/repair_log.txt", present=False)


@scenario("flash_dslite_repair_firmware_fail", "flash", "dslite", card_r4, basic=True, args=["--fw-bad-copy", "--fw-write-fail"],
          settings=SETTINGS_NAND,
          desc="The flash chip fails the page write half-way: the damaged copy is put back as it was and the good "
               "copy is never touched")
def _(s):
    s.boot().quick_check(offer="A")
    enter_from_offer(s)
    repair_open(s)
    s.until("warning strong").press("L+R+A")
    s.until("msg Failed - put back", 200000).shot("fw_put_back").press("A")
    s.until("repair list").press("B")
    s.until("results").press("B")
    return s.exit()


@check
def _(c):
    c.exit_ok()
    c.status("firmware", "WARN")  # the console still has a good copy
    c.sec_text("Firmware & Settings", r"One settings copy is damaged")
    c.card_text("DSMedic/repair_log.txt", r"write failed .*old data put back", count=1)
    c.screen("fw_put_back")


@scenario("twl_firmware_copies_tip", "twl", "dsi", card_twl, args=["--fw-bad-copies", "--fw-chip", "20580C"],
          desc="A newer DSi (4 KB firmware chip) with both copies of the settings for DS games damaged: a warning, and "
               "advice instead of a repair, because the DSi writes them anew itself")
def _(s):
    s.boot().quick_check().press("B")
    s.menu("repair").until("msg Repair Mode").press("A")
    s.until("repair list").shot("list").press("A")
    s.until("repair detail").shot("tip").press("A")  # A only goes back: there is nothing to start
    s.until("repair list").press("B")
    return s.exit()


@check
def _(c):
    c.exit_ok()
    c.status("firmware", "WARN")
    c.sec_text("Firmware & Settings", r"Both user settings copies are corrupt")
    c.sec_text("Firmware & Settings", r"one copy at each start")
    c.sec_text("Firmware & Settings", r"Capacity \.+ 4 KB")
    c.shot_text("quick_results", r"Write the settings anew")
    c.shot_text("tip", r"DSi: its own menu writes one copy at each start, so start it twice")
    c.shot_text("tip", r"EXPERIMENTAL|A: Repair", present=False)


@scenario("twl_3ds_firmware_tip", "twl", "3ds", card_twl, args=["--fw-bad-copy"],
          desc="A 3DS with a damaged copy of the settings for DS games: the advice names the 3DS's own settings")
def _(s):
    s.boot().quick_check().press("B")
    s.menu("repair").until("msg Repair Mode").press("A")
    s.until("repair list").press("A").until("repair detail").shot("tip").press("B")
    s.until("repair list").press("B")
    return s.exit()


@check
def _(c):
    c.exit_ok()
    c.status("firmware", "WARN")
    c.sec_text("Firmware & Settings", r"they use the good copy")
    c.sec_text("Firmware & Settings", r"A DSi writes", present=False)
    c.shot_text("tip", r"Nintendo DS Profile")


@scenario("twl_repair_pixels", "twl", "dsi", card_twl,
          desc="A dot reported in the display test: Repair Mode offers the Stuck Pixel Fixer (warning, settings, square "
               "placed over the dot, flashing, stopped early with B)")
def _(s):
    s.boot().display(answers=("A", "B", "B"))
    s.menu("repair")
    enter_from_offer(s).shot("pixel_list")
    repair_open(s)
    s.until("pixel warning").shot("pixel_warning").press("A")
    s.until("pixel settings").press("DOWN").press("RIGHT").until("pixel settings").shot("pixel_settings").press("A")
    s.until("pixel place").press("RIGHT").press("RIGHT").press("X").wait(20).shot("pixel_place").press("A")
    s.until("pixel run").wait(30).shot("pixel_run").wait(120).press("B")
    s.until("ask Stuck Pixel Fixer").shot("pixel_ask").press("A")
    s.until("msg The dot is gone").press("A")
    s.until("repair list").shot("pixel_done").press("B")
    # the display test again, stopped at once: nothing from the first run is left
    s.display(answers=("A", "B", "B"))
    s.menu("display").until("msg Display test").press("A").until("Red").press("B")
    s.until("display").shot("display_stopped").press("B")
    s.menu("repair").until("repair list").shot("pixel_none").press("B")
    return s.exit()


@check
def _(c):
    c.exit_ok()
    c.card_text("DSMedic/repair_log.txt", r"Stuck Pixel Fixer: Top screen, small square .*the dot is gone", count=1)
    for n in ["pixel_list", "pixel_warning", "pixel_settings", "pixel_place", "pixel_run", "pixel_ask", "pixel_done"]:
        c.screen(n)
    c.shot_text("pixel_list", r"Display: stuck or dark dots")
    c.shot_text("pixel_place", r"Move the frame on the top screen over the stuck pixel")
    c.shot_text("pixel_done", r"Display: stuck or dark dots . Done")
    c.shot_text("display_stopped", r"Pattern test stopped early")
    c.shot_text("pixel_none", r"Nothing left to repair")


@scenario("pico_dslite_repair", "pico", "dslite", card_pico, basic=True,
          desc="Repair Mode on a DS Lite before any check: it offers to run the checks first, then lists what "
               "applies (no NAND on a DS Lite)")
def _(s):
    s.boot().menu("repair")
    s.until("ask Repair Mode").shot("run_checks_first").press("A")
    s.until("msg Repair Mode", 200000).press("A")
    s.until("repair list").shot("dslite_list").press("B")
    return s.exit()


@check
def _(c):
    c.exit_ok()
    c.status("firmware", "PASS", "INFO", "WARN")
    c.not_ran("nand")
    c.screen("run_checks_first")
    c.screen("dslite_list")


@scenario("twl_search_online", "twl", "dsi", card_twl,
          desc="Repair Mode: Search online shows a QR code of a web search for the problem (the model and the "
               "problem only), for the phone to open")
def _(s):
    s.boot()
    repair_from_menu(s).press("A").until("repair detail").shot("tip").press("Y")
    s.until("qr").shot("search_qr").press("B")
    s.until("repair detail").press("B")
    s.until("repair list").press("B")
    return s.exit()


@check
def _(c):
    c.exit_ok()
    c.shot_text("tip", r"Y: Search online")
    c.shot_text("search_qr", r"search the web for this problem")
    c.shot_text("search_qr", r"Nothing is sent from the DS")
    text = decode_qr(c, "search_qr")
    if text is not None:
        c.ok(text.startswith("https://duckduckgo.com/?q=Nintendo+DSi+"), f"the QR code is a web search ({text!r})")
        c.ok(not re.search(r"TW\d{10}|00%3A09|HomeNet|192\.168", text), "nothing private in the search")
    c.ok(not uploads(c.r.dir), "nothing was sent from the DS")
