"""The pictures in README.md and on the website. tools/make_doc_shots.py takes them from here: every screenshot whose
name starts with a number goes to docs/screenshots under that name. SPDX-License-Identifier: MIT"""
from cards import card_twl
from harness import SETTINGS_OFF, check, scenario
from pretend_server import BUILTIN
from steps import diag_settings


def checked(*names):
    """What is checked of each: DS Medic ends as it should, and no text on a picture is cut off."""
    @check
    def _(c):
        c.exit_ok()
        for name in names:
            c.shot_text(name, r"\w")


@scenario("doc_checks", "twl", "dsi", card_twl, args=["--nand-bad", "300000:1", "--nand-bad", "480000:200",
                                                      "--nand-shaky", "350000"],
          desc="Pictures: a Quick Health Check with two bad blocks, and the five tabs after it")
def _(s):
    s.boot().quick_check("02_results")
    for _ in range(5):
        s.press("DOWN")
    s.press("A").until("nand").shot("07_nand").press("Y").until("block map").shot("08_nand_map").press("B")
    s.until("nand").press("B").until("results").press("B").until("DS Medic").shot("01_check")
    for tab, name in (("tests", "03_tests"), ("repair", "04_repair"), ("info", "05_info"), ("more", "06_more")):
        s.go(tab).shot(name)
    return s.exit()


checked("01_check", "02_results", "03_tests", "04_repair", "05_info", "06_more", "07_nand")


@scenario("doc_tests", "twl", "dsi", card_twl, args=["--cpu-us", "2"],
          desc="Pictures: the test pictures, the sound, chip and stress tests, the Live Monitor and the buttons")
def _(s):
    s.boot().menu("screenlab").until("Screen Lab").press("A").until("Black level").press("A").until("White level")
    s.press("A").until("Gray steps").wait(200).shot("10_screen_lab").press("B").until("Screen Lab").press("B")
    s.menu("soundlab").until("Sound Lab").press("DOWN").press("DOWN").press("A").until("ask Speaker range").press("A")
    s.until("speaker range", 4000).shot("11_sound_lab").press("B").until("Sound Lab").press("B")
    s.menu("chips").until("chips", 20000).shot("12_chip_test").press("B")
    s.menu("live").until("live monitor").wait(100).shot("13_live_monitor").press("B", 130)
    s.menu("buttons").until("msg Buttons & Hinge").press("A").until("buttons").add("bounce A").press("A").press("B")
    s.press("X").press("LEFT").press("L").wait(5).shot("09_buttons").press("START+SELECT", 130)
    s.until("ask Buttons not detected").press("B").until("ask Lid switch").press("B").until("input").press("B")
    s.menu("stress").until("Stress Test").press("A").wait(1900).shot("14_stress_test").press("B", 6)
    s.until("stress").press("B")
    return s.exit()


checked("09_buttons", "11_sound_lab", "12_chip_test", "13_live_monitor", "14_stress_test")


@scenario("doc_settings", "twl", "dsi", card_twl, seed={"DSMedic/battery_log.csv": "healthy"}, settings=SETTINGS_OFF,
          args=BUILTIN, desc="Pictures: the Battery Test, Updates and the switch for the experimental tools")
def _(s):
    s.boot().menu("runtime").until("battery").shot("16_battery_test").press("B")
    s.menu("updates").until("Updates").shot("17_updates").press("B")
    s.setting("experimental").until("experimental").shot("18_experimental").press("B").until("Settings").press("B")
    return s.exit()


checked("16_battery_test", "17_updates", "18_experimental")


@scenario("doc_first_start", "twl", "dsi", card_twl, settings=None, args=BUILTIN,
          desc="Pictures: the question at the first start, where the data goes, and Delete my data")
def _(s):
    s.consent("A", shot="19_first_start").until("DS Medic")
    diag_settings(s, 2).until("msg Where your data goes").shot("20_your_data").press("A").until("Diagnostics")
    s.press("DOWN").press("DOWN").press("A").until("ask Delete my data").shot("21_delete_my_data").press("B")
    s.until("Diagnostics").press("B").until("Settings").press("B")
    return s.exit()


checked("19_first_start", "20_your_data", "21_delete_my_data")
