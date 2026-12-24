#!/usr/bin/env python3
"""DS Medic emulator integration tests.

Boots the real ROMs (DSMedic_TWL.nds, DSMedic_DSpico.nds and DSMedic_Flashcart.nds)
in melonDS through tests/emu/emu_harness: DS mode on an emulated DS Lite (FreeBIOS, generated
firmware, direct boot) with a DLDI SD card that is synced with a folder. The
same scripted user as the simulator scenarios (tests/sim/screens.py)
drives the ROMs: the ROM names every screen it draws on the no$gba debug
port, so the script can wait for screens. Each run is checked: the screens
reached, the report the ROM wrote to the SD card, the section verdicts and
the privacy masking.

    run_emu.py HARNESS ROMDIR OUTDIR [--only a,b] [--list] [--jobs N]

The same in DSi mode is in run_dsi.py, and with a network in run_online.py.
How a scenario is run and what can be checked is in emulator.py.
"""
import os
import re
import sys
import urllib.parse

from emulator import FW_NICK, SERVER, check, hidden_pico, main, scenario  # first: it knows where the others are
from cards import card_pico, card_r4, card_twl
from config import VERSION
from harness import settings_with
from images import card_faults
from pictures import decode_qr
from screens import INFO_PAGES
from steps import KB_DONE, SETTINGS_NAND, kb_tap, kb_type


def common_basic(c, build, storage="PASS"):
    c.exit_ok("powered off")
    c.no_emulator_errors()
    c.reached("splash", "DS Medic", "work", "results", "msg Report saved")
    c.ok(not any(n.startswith(("msg Basic", "ask3 DSi")) for n in c.r.snaps), "after the first start it says no more")
    c.report_saved()
    c.text(r"^Build     : " + re.escape(build) + "$")
    c.text(r"^Console   : Nintendo DS Lite / emulator: melonDS \(DS mode \(Basic Health Check\)\)")
    c.text(r"^Generated : 2026-12-20 12:0\d \(console clock\)")
    c.no_problems()
    c.section("Firmware & Settings", "PASS")
    c.section("Storage / SD Card", storage)
    c.section("Battery & Power", "PASS")
    c.section("Clock (RTC)", "PASS")
    c.section("Memory Test", "PASS")
    c.durations_sane()
    c.text(r"\[PASS\] The clock runs \(\d s in \d+ ms\)")
    c.section_absent("NAND Health")
    c.text(r"Device \.+ Flashcart \(melonDS DLDI driver\)")
    # it finds its own file: the card's root and the path it was started with fit together
    c.text(r"^\s+Root \.+ fat:/$")
    c.text(r"^Run from  : fat:/DSMedic_(TWL|DSpico|Flashcart)\.nds$")
    c.text(r"Model \.+ Nintendo DS Lite")
    c.text(r"Emulator \.+ melonDS detected")
    c.text(r"^\s+ITCM \.+ 32 KB, window 32 MB @ 00000000")
    c.text(r"NAND \.+ none \(DS/DS Lite\)")
    c.privacy()


@scenario("flash_dslite_basic", "DSMedic_Flashcart.nds", card_r4,
          desc="Flashcart build on a DS Lite: Basic Health Check, report, every System Info page, exit")
def _(s):
    s.boot().quick_check().save_report()
    s.press("B").sysinfo().exit()


@check
def _(c):
    common_basic(c, "Flashcart build")
    c.reached(*INFO_PAGES, "ask Exit")
    c.section("Setup Check", "PASS", "INFO")
    c.text(r"Pico Launcher|_pico", present=False)  # this card is no DSpico, so it needs none of its files


@scenario("pico_dslite_basic", "DSMedic_DSpico.nds", card_pico,
          desc="DSpico build on a DS Lite: Basic Health Check, report, every System Info page, exit")
def _(s):
    s.boot().quick_check().save_report()
    s.press("B").sysinfo().exit()


@check
def _(c):
    common_basic(c, "DSpico build")
    c.reached(*INFO_PAGES, "ask Exit")
    c.section("Setup Check", "PASS")
    c.text(r"\[PASS\] Pico Launcher \(_picoboot\.nds\) OK")
    c.text(r"Card \.+ in use by your .+ \(running from\s+it\)")  # long card names wrap
    for page in INFO_PAGES:
        c.ok(any(re.match(r"\d+_sysinfo_" + page[2:] + r"\.png$", f) for f in c.r.screens),
             f"screenshot sysinfo_{page[2:]}")


@scenario("pico_dslite_hidden", "DSMedic_DSpico.nds", sd_image="fat16.img", sd_prep=hidden_pico,
          desc="A DSpico whose Pico Launcher files are hidden: they are found")
def _(s):
    s.boot().quick_check().save_report()
    s.press("B").exit()


@check
def _(c):
    common_basic(c, "DSpico build")
    c.section("Setup Check", "PASS")
    c.text(r"\[PASS\] Pico Launcher \(_picoboot\.nds\) OK")
    c.text(r"\[PASS\] Pico Loader ARM9 present")
    c.text(r"Hidden files \.+ _picoboot\.nds, _pico \(that is fine\)")
    c.sec_text("Setup Check", "missing", present=False)


@scenario("pico_dslite_new_tools", "DSMedic_DSpico.nds", sd_image="fat16.img",
          settings=settings_with("signal", "readtest", "space"),
          desc="The Signal Meter with the emulator's access point, the Read Test of a whole card, and Card Space")
def _(s):
    s.boot()
    s.menu("signal").until("signal_meter", 3000).wait(240).shot("signal").press("B")
    s.menu("readtest").until("ask3 Read Test").press("Y").until("msg The whole card can be read", 30000).shot("readtest")
    s.press("A").menu("space").until("card_space", 6000).shot("space").press("DOWN").press("A").wait(90).shot("folder")
    s.press("B").wait(30).press("B")
    s.full_report()
    s.exit()


@check
def _(c):
    c.exit_ok("powered off")
    c.no_emulator_errors()
    c.reached("signal_meter", "ask3 Read Test", "card_space", "ask Exit")
    c.sec_text("Storage / SD Card", r"\[PASS\] Every sector up to the end of the file system could be\s+read")
    c.sec_text("Storage / SD Card", r"Read \.+ 64\.0 MB")
    c.durations_sane()
    c.privacy()


@scenario("flash_dslite_german", "DSMedic_Flashcart.nds", card_r4, args=["--fw-language", "3"],
          desc="A DS Lite set to German: DS Medic is in German, its report in English")
def _(s):
    s.boot().quick_check().save_report()
    s.press("B").exit()


@check
def _(c):
    common_basic(c, "Flashcart build")
    c.text(r"Language \.+ German")  # the console's
    c.text(r"Language \.+ de$")     # DS Medic's


@scenario("pico_dslite_basic_interp", "DSMedic_DSpico.nds", card_pico, jit=False,
          desc="the same on melonDS's interpreter (no JIT): slower, closer timing")
def _(s):
    s.boot().quick_check().save_report()
    s.press("B").exit()


@check
def _(c):
    common_basic(c, "DSpico build")


@scenario("twl_dslite_basic", "DSMedic_TWL.nds", card_twl,
          desc="TWiLight Menu++ build on a DS Lite flashcart: basic check, Setup Check, slots")
def _(s):
    s.boot().quick_check().save_report()
    s.press("B")
    s.simple("setup", "setup", "setup_check")
    s.simple("slots", "slots", "slots")
    s.exit()


@check
def _(c):
    # melonDS's own 64 MB card is FAT16 with 4 KB clusters
    common_basic(c, "TWiLight Menu++ build")
    c.text(r"Cluster size 4\.0 KB \(dsi\.cfw\.guide recommends 32 KB\)")
    c.reached("setup", "slots", "ask Exit")
    c.section("Setup Check", "PASS", "WARN")
    c.text(r"TWiLight Menu\+\+")
    c.text(r"nds-bootstrap")


@scenario("twl_dslite_fat32", "DSMedic_TWL.nds", sd_image="fat32.img",
          desc="TWiLight Menu++ build on a well-prepared 2.2 GB FAT32 card: checks, storage speed test, fsck")
def _(s):
    s.boot().quick_check().save_report()
    s.press("B")
    s.simple("speed", "speed", "speed")
    s.simple("setup", "setup", "setup_check")
    s.exit()


@check
def _(c):
    common_basic(c, "TWiLight Menu++ build")
    c.text(r"File system \.+ FAT32")
    c.text(r"\[PASS\] Cluster size 32 KB, as dsi\.cfw\.guide recommends")
    c.text(r"\[PASS\] The backup boot sector matches")
    c.text(r"\[PASS\] The FAT copies are identical")
    c.text(r"Partition 1 \.+ 0C FAT32 \(LBA\) @8192")
    c.text(r"\[INFO\] No NAND on this console: nothing to back up")
    c.text(r"\[PASS\] BOOT\.NDS \(TWiLight launcher\) OK")
    c.reached("speed", "setup", "ask Exit")
    c.section("Setup Check", "PASS")
    c.fsck_clean()


@scenario("pico_dslite_interactive", "DSMedic_DSpico.nds", card_pico,
          desc="digitizer suite, buttons and hinge, display, speakers and mic, Wi-Fi scan, full report")
def _(s):
    s.boot()
    s.touch_all()
    # "hold START+SELECT for 2 s": 120 frames, however long the DS takes to draw this screen
    s.menu("buttons").until("msg Buttons & Hinge").press("A").until("buttons").press("START+SELECT", 130)
    s.until("ask Buttons not detected").press("B").until("ask Lid switch").press("B").until("input").press("B")
    s.buttons()
    s.until("input").press("B")
    s.display()
    s.audio()
    s.wifi_scan()
    s.full_report(thorough=True)
    s.exit()


@check
def _(c):
    c.exit_ok("powered off")
    c.no_emulator_errors()
    c.reached("touch_accuracy_result", "touch_jitter_result", "touch_paint", "touch", "buttons", "buttons_done",
              "input", "buttons", "input", "display", "audio", "wifi_scan", "wifi", "msg Report saved", "ask Exit")
    c.report_saved()
    c.section("Touch Screen", "PASS")
    c.section("Buttons & Hinge", "PASS")
    c.section("Display", "PASS")
    c.section("Audio", "PASS", "WARN")
    c.section("Wi-Fi Scan", "PASS", "WARN", "INFO")
    c.text(r"Wi-Fi receives: 1 network found")  # melonDS's built-in access point
    # DSWiFi takes ARM9 timer 3: the clock must survive the Wi-Fi scan
    c.number(r"Scan time \.+ (\d+) ms", 500, 30000)
    c.section("Clock (RTC)", "PASS")
    c.text(r"\[PASS\] The clock runs")
    c.durations_sane()
    c.no_problems()
    c.privacy()


@scenario("flash_dslite_network", "DSMedic_Flashcart.nds", card_r4,
          desc="Network test: melonDS's access point lets the DS join but hands out no address")
def _(s):
    s.boot()
    s.network()
    s.full_report()
    s.exit()


@check
def _(c):
    c.exit_ok("powered off")
    c.no_emulator_errors()
    c.reached("ask Network Test", "network", "msg Report saved", "ask Exit")
    c.report_saved()
    c.section("Network", "FAIL", "WARN")
    c.number(r"Connected to access point in (\d+) ms", 1, 30000)
    c.text(r"\[FAIL\] No IP address \(DHCP failed\)")
    c.text(r"DHCP timed out")
    c.text(r"Signal \.+ 0 ", present=False)  # not measured is not 0
    c.durations_sane()
    c.privacy()


@scenario("flash_dslite_first_start", "DSMedic_Flashcart.nds", card_r4, settings=None,
          desc="a first start on a DS Lite: the diagnostics question (opt out), the results, "
               "the clock accuracy test against the clock chip, Install Tools (cancelled), the changelog, "
               "Show IDs and hiding them again; settings.ini written through the card's FAT driver")
def _(s):
    s.until("splash").shot("splash").until("msg Basic Health Check").shot("basic_notice").press("A")
    s.consent("B").until("DS Medic").shot("main_menu")
    s.quick_check().press("B")
    s.menu("moretests").until("More Tests").press("A").until("ask3 Clock Accuracy").press("A")
    s.until("extra", 20000).shot("clock_result").press("B")
    s.until("More Tests").press("B")
    if SERVER:
        s.menu("tools").until("ask Install Tools").shot("tools_ask").press("B")
    else:
        s.menu("tools").until("msg Install Tools").shot("tools_no_server").press("A")
    s.menu("changelog").until("changelog").shot("changelog").press("B")
    s.menu("sysinfo").until("i_console").press("Y").until("ask Show IDs?").shot("ask_show").press("A")
    s.until("i_console").shot("ids_shown").press("Y").until("i_console").shot("ids_hidden").press("B")
    s.menu("report").until("ask Generate Full Report").press("B")
    s.until("msg Report saved", 400000).press("A")
    s.until("results").shot("report_results").press("B")
    s.exit()


@check
def _(c):
    c.exit_ok("powered off")
    c.no_emulator_errors()
    c.reached("splash", "msg Basic Health Check", "ask Diagnostics", "DS Medic", "results",
              "ask3 Clock Accuracy", "extra", ("ask" if SERVER else "msg") + " Install Tools", "changelog",
              "ask Show IDs?", "msg Report saved", "results", "ask Exit")
    c.ok(not any(n.startswith("msg What's new") for n in c.r.snaps), "no \"What's new\" at a first start")
    st = c.r.settings or ""
    c.ok("diagnostics=off" in st, "settings.ini: diagnostics=off (opted out)")
    c.ok("last_version=" + VERSION in st, f"settings.ini: last_version={VERSION}")
    c.file("DSMedic/settings.tmp", present=False)
    c.file("DSMedic/outbox", present=False)  # opted out: nothing waits to be sent
    c.report_saved()
    c.section("More Tests", "PASS", "INFO")
    c.number(r"Clock rate \.+ ([+-]?\d+) ppm", -60, 60)  # the clock chip and the CPU agree
    c.durations_sane()
    c.privacy()  # the IDs were hidden again before the report


EMU_FEEDBACK = "Hi from melonDS! 2 ideas: (a) more tests, (b) a faster scan?"
EMU_FEEDBACK_SENT = EMU_FEEDBACK.replace(FW_NICK, "(hidden)")  # the console's nickname is hidden


@scenario("flash_dslite_feedback", "DSMedic_Flashcart.nds", card_r4,
          desc="Send Feedback on the real ROM, which cannot reach a server here: an idea typed with the stylus "
               "on the on-screen keyboard (Shift, symbols; the console's nickname in it is hidden), the QR code "
               "for a GitHub issue, and a copy saved through the card's FAT driver")
def _(s):
    s.boot().menu("feedback").until("Send Feedback").press("DOWN").press("A")
    s.until("How is DS Medic?")
    for _ in range(5):  # to "Skip the rating"
        s.press("DOWN")
    s.press("A").until("keyboard").shot("keyboard")
    kb_type(s, EMU_FEEDBACK).shot("typed")
    kb_tap(s, KB_DONE)
    s.until("ask3 Send Feedback").shot("review").press("A")
    if SERVER:  # sending fails, which saves the copy; the QR code is the second choice
        s.until("msg Not sent", 20000).shot("not_sent").press("A").until("ask3 Send Feedback").press("Y")
    s.until("qr").shot("issue_qr").press("B")
    s.until("ask Send Feedback").press("A" if SERVER else "B")
    if not SERVER:
        s.until("ask3 Send Feedback").press("Y")
        s.until("msg Feedback saved").shot("saved").press("A")
    s.until("DS Medic")
    s.exit()


@check
def _(c):
    c.exit_ok("powered off")
    c.no_emulator_errors()
    if SERVER:
        c.reached("keyboard", "ask3 Send Feedback", "msg Not sent", "ask3 Send Feedback", "qr", "ask Send Feedback",
                  "ask Exit")
    else:
        c.reached("keyboard", "ask3 Send Feedback", "qr", "ask Send Feedback", "ask3 Send Feedback",
                  "msg Feedback saved", "ask Exit")
    p = os.path.join(c.r.sd, "DSMedic", "feedback", "feedback_0001.txt")
    f = open(p, encoding="utf-8", errors="replace").read() if os.path.exists(p) else None
    c.ok(f is not None, "DSMedic/feedback/feedback_0001.txt written")
    if f:
        c.ok(EMU_FEEDBACK_SENT in f, "every tap on the keyboard arrived: the message as typed, nickname hidden")
        c.ok(EMU_FEEDBACK not in f, "the console's nickname is not in the copy's message")
        for want in ("Kind: Idea", "Rating: not given", "Console: Nintendo DS Lite, DS mode", "Flashcart: ",
                     "Test results: not included"):
            c.ok(want in f, f"the copy holds {want!r}")
    text = decode_qr(c, "issue_qr")
    if text is not None:
        c.ok(text.startswith("https://github.com/snakeyfr/DSMedic/issues/new?title=Feedback%3A+Idea+"),
             f"the QR code on the real ROM opens a new issue ({text[:80]!r})")
        body = (urllib.parse.parse_qs(urllib.parse.urlsplit(text).query).get("body") or [""])[0]
        c.ok(body.startswith(EMU_FEEDBACK_SENT + "\n\n---\n"), f"the issue body starts with the message ({body[:70]!r})")
        c.ok(EMU_FEEDBACK not in body, "the console's nickname is not in the QR code's message")


# The damage that is made on the card's copy, and what the check says about it
CARD_FAULTS = {"lost": r"lost cluster", "fatdiff": r"FAT copies differ", "dirty": r"not safely removed"}


def damaged_card(img):
    card_faults(dict(sd=img), list(CARD_FAULTS))


def card_repairs(s):
    """Full Report (thorough), then all repairs of the card from Repair Mode, then the report again."""
    s.boot().menu("report").until("ask Generate Full Report").press("A")
    s.until("msg Report saved", 400000).press("A")
    s.until("ask Problems found").shot("offer").press("A")
    s.until("msg Repair Mode").press("A")
    for i in range(len(CARD_FAULTS)):
        s.until("repair list").press("A").until("repair detail").press("A")
        s.until("warning").press("A")
        s.until("msg Repaired", 200000).shot(f"repaired_{i + 1}").press("A")
    s.until("repair list").shot("repair_list_after").press("B")
    s.until("results").save_report(exists="A")
    return s.press("B").exit()


def check_card_repairs(c):
    n = len(CARD_FAULTS)
    c.exit_ok("powered off")
    c.no_emulator_errors()
    c.reached("ask Problems found", "msg Repair Mode", "repair list", *(["msg Repaired"] * n), "results",
              "msg Report saved", "ask Exit")
    c.report_saved()
    c.text(r"^\[Repair Mode\]")
    c.log_text(r"Card: .*: repaired and verified", count=n)
    c.log_text(r"put back|failed", count=0)
    for t in CARD_FAULTS.values():
        c.sec_text("Storage / SD Card", t, present=False)
    c.fsck_clean()
    c.files_intact()
    c.privacy()


# fat32.img: melonDS's own FAT driver cannot mount fat32_small.img (too few clusters for FAT32, the
# quirk DS Medic warns about) and would format a new card instead
@scenario("twl_dslite_repair_card", "DSMedic_TWL.nds", sd_image="fat32.img", sd_prep=damaged_card, settings=SETTINGS_NAND,
          desc="Repair Mode on a FAT32 card with three faults, through the DLDI driver: each repair is written, read back "
               "and checked, and fsck.fat agrees afterwards")
def _(s):
    card_repairs(s)


@check
def _(c):
    check_card_repairs(c)


@scenario("flash_dslite_repair_fat16", "DSMedic_Flashcart.nds", sd_image="fat16.img", sd_prep=damaged_card,
          settings=SETTINGS_NAND, desc="Flashcart build: the same on a FAT16 card with files; no file may change")
def _(s):
    card_repairs(s)


@check
def _(c):
    check_card_repairs(c)


@scenario("flash_dslite_clock_power", "DSMedic_Flashcart.nds", card_r4, args=["--rtc-reset"], again=["--rtc-low"],
          then=lambda s: s.boot().quick_check(offer="B").save_report(exists="A").press("B").exit(),
          desc="A clock chip that had no power, and at the second start one whose power was only low: DS Medic sees both "
               "signs although reading them clears them, and the date that is still right stays")
def _(s):
    s.boot().quick_check(offer="B").save_report().press("B").exit()


@check
def _(c):
    c.exit_ok("powered off")
    c.no_emulator_errors()
    c.report_saved()
    first, now = c.r.first.report or "", c.r.report or ""
    c.ok("(POC flag)" in first and "The clock was reset (it shows 2000-01-01)" in first,
         "first start: the clock had no power and shows its first day")
    c.ok("(BLD flag)" not in first, "first start: no other sign")
    c.ok("(BLD flag)" in now and "Date/time valid: 2026-12-20" in now, "second start: low power, the date is still there")
    c.ok("(POC flag)" not in now, "second start: no other sign")


def keep_firmware(ctx):
    ctx["args"] += ["--save-firmware", os.path.join(ctx["out"], "firmware.bin")]


@scenario("pico_dslite_repair_fw_clock", "DSMedic_DSpico.nds", card_pico, args=["--fw-bad-copy", "--rtc-reset"],
          prep=keep_firmware, settings=SETTINGS_NAND,
          desc="Repair Mode on the real firmware flash and clock chip (emulated): damaged settings copy rebuilt "
               "(after the L+R+A warning and a firmware backup), reset clock set, Stuck Pixel Fixer run")
def _(s):
    s.boot().display(answers=("A", "B", "B"))
    s.quick_check(offer="A")
    s.until("msg Repair Mode").press("A")
    # all three are warnings: listed in the order firmware, clock, pixels
    s.until("repair list").shot("repair_list").press("A").until("repair detail").press("A")
    s.until("warning strong").shot("warning_fw").press("L+R+A")
    s.until("msg Repaired", 30000).shot("fw_repaired").press("A")
    s.until("repair list").press("A").until("repair detail").press("A")
    s.until("clock editor").shot("clock_editor").press("A")
    s.until("ask Set the clock").press("A")
    s.until("msg Clock set", 30000).shot("clock_set").press("A")
    s.until("repair list").press("A").until("repair detail").press("A")
    s.until("pixel warning").press("A")
    s.until("pixel settings").press("A")
    s.until("pixel run").wait(180).shot("pixel_run").press("B")
    s.until("ask Stuck Pixel Fixer").press("B")
    s.until("msg Still there").press("A")
    s.until("repair list").shot("repair_list_after").press("B")
    s.until("results").save_report()
    s.press("B").exit()


@check
def _(c):
    c.exit_ok("powered off")
    c.no_emulator_errors()
    c.reached("ask Problems found", "warning strong", "msg Repaired", "clock editor", "msg Clock set",
              "pixel run", "msg Still there", "results", "msg Report saved", "ask Exit")
    c.report_saved()
    c.section("Clock (RTC)", "PASS")
    c.section("Firmware & Settings", "PASS")
    c.text(r"One settings copy is damaged", present=False)
    c.log_text(r"Clock: wrong or reset: clock set to \d{4}-\d\d-\d\d \d\d:\d\d and checked", count=1)
    c.log_text(r"settings copy B rebuilt from copy A and verified", count=1)
    c.log_text(r"Stuck Pixel Fixer: Both screens, whole screen for \d+ min: the dot is still there", count=1)
    p = os.path.join(c.r.sd, "DSMedic", "firmware_backup.bin")
    size = os.path.getsize(p) if os.path.exists(p) else 0
    c.ok(size in (0x20000, 0x40000, 0x80000), f"SD card has DSMedic/firmware_backup.bin (got {size} bytes)")
    if size:  # the backup is the chip as it was before (the emulated one repeats itself after its 128 KB)
        chip, before = (open(f, "rb").read() for f in (os.path.join(c.r.dir, "firmware.bin"), p))
        at = int.from_bytes(chip[0x20:0x22], "little") * 8
        changed = [i for i in range(len(chip)) if chip[i] != before[i]]
        c.ok(changed and at + 0x100 <= changed[0] and changed[-1] < at + 0x200, "only settings copy B was written")
        c.ok(chip[at:at + 0x70] == chip[at + 0x100:at + 0x170], "both copies in the chip hold the same settings")
    c.privacy()


if __name__ == "__main__":
    sys.exit(main(__doc__))
