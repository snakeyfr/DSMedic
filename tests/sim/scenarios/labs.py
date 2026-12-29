"""Screen Lab, Sound Lab, Chip Test, Stress Test, and the Full Check-Up, which asks for the tests that need the user.

SPDX-License-Identifier: MIT
"""
from cards import card_pico, card_twl
from harness import check, scenario


@scenario("twl_full_checkup", "twl", "dsi", card_twl,
          desc="Full Check-Up: the checks that run by themselves, then the tests with the user. All but two are skipped. "
               "The report is saved as a text and as a web page")
def _(s):
    s.boot().menu("checkup").until("ask Full Check-Up").shot("start").press("A")
    for i in range(9):
        s.until("ask3 *")
        if i in (0, 8):
            s.shot(f"question_{i + 1}")
        if i == 1:  # the hinge
            s.press("A").until("ask Hinge Cable Test").press("A").until("Hinge Cable Test").wait(60).press("A")
            s.until("ask3 Hinge Cable Test").press("A")  # nothing flickered
        else:
            s.press("A" if i == 8 else "Y")
    s.until("results", 20000).shot("results").save_report()
    return s.press("B").exit()


@check
def _(c):
    c.exit_ok()
    c.shot_text("question_1", r"Display Test 1 of 9")
    c.shot_text("question_9", r"Chip Test Test 9 of 9")
    c.shot_text("results", r"Full Check-Up 10:0\d 1 thing to check 10 parts checked")
    c.sec_text("Hinge Cable", r"\[PASS\] Both screens stayed steady while the lid moved")
    c.sec_text("Chip Test", r"Status: PASS")
    c.report_saved()
    c.card_text("DSMedic/DSMedic_Report.html", r"<h2.*Hinge Cable")
    c.card_text("DSMedic/DSMedic_Report.html", r"<script|https?://(?!github\.com)", present=False)  # opens offline


@scenario("twl_full_checkup_stopped", "twl", "dsi", card_twl,
          desc="Full Check-Up stopped at its second question: the results of the checks before it are there")
def _(s):
    s.boot().menu("checkup").until("ask Full Check-Up").press("A").until("ask3 *").press("Y").until("ask3 *").press("B")
    return s.until("results").shot("results").press("B").exit()


@check
def _(c):
    c.exit_ok()
    c.shot_text("results", r"Stopped early\. So far: 1 thing to check 8 parts checked")


@scenario("pico_chip_faults", "pico", "dslite", card_pico, basic=True, args=["--fault", "chip-divider"],
          desc="Chip Test on a DS Lite whose divider gives one wrong answer, then the Stress Test, which counts it each time")
def _(s):
    s.boot().menu("chips").until("chips", 20000).shot("chips").press("B")
    s.menu("stress").until("Stress Test").shot("how_long").press("A").wait(900).shot("running").press("B", 6)
    return s.until("stress").shot("stopped").press("B").exit()


@check
def _(c):
    c.exit_ok()
    c.sec_text("Chip Test", r"\[WARN\] Divisions \.+ 399 of 400 right")
    c.shot_text("chips", r"14 passed 1 warning 0 failed Run it once more")
    c.sec_text("Stress Test", r"\[WARN\] Chips \.+ (\d+) errors")
    c.sec_text("Stress Test", r"\[PASS\] Memory \.+ \d+ times, no error")
    c.shot_text("stopped", r"run the Chip Test, it says which part gave a wrong answer")


PICTURES = ["Black level", "White level", "Gray steps", "Fine lines", "Flicker: dots", "Flicker: columns", "Flicker: rows",
            "Flicker: pairs", "Motion", "Both screens"]


@scenario("twl_screen_lab", "twl", "dsi", card_twl, desc="Screen Lab: all of its pictures, one after the other")
def _(s):
    s.boot().menu("screenlab").until("Screen Lab").press("A")
    for name in PICTURES:
        s.until(name).wait(200).shot(name.replace(" ", "_").replace(":", "").lower()).press("A")
    return s.until("Screen Lab").press("B").exit()


@check
def _(c):
    c.exit_ok()
    for name in PICTURES:
        c.screen(name.replace(" ", "_").replace(":", "").lower())


@scenario("twl_sound_lab", "twl", "dsi", card_twl, args=["--speaker-dead", "left"],
          desc="Sound Lab: what the microphone hears, the tone generator from low to high, and the range of the speakers "
               "of a DSi whose left one is dead")
def _(s):
    s.boot().menu("soundlab").until("Sound Lab").press("A").until("spectrum").wait(60).shot("spectrum").press("B")
    s.until("Sound Lab").press("DOWN").press("A").until("tone").shot("tone").press("A").press("RIGHT").wait(3)
    s.shot("semitone_up").tap(235, 67, 6).wait(3).shot("highest").press("LEFT").wait(3).shot("semitone_down")
    s.press("DOWN").wait(3).shot("ten_down").tap(21, 67, 6).wait(3).shot("lowest").press("X").wait(3).press("B")
    s.until("Sound Lab").press("DOWN").press("A").until("ask Speaker range").press("A")
    return s.until("speaker range", 4000).shot("range").press("B").until("Sound Lab").press("B").exit()


@check
def _(c):
    c.exit_ok()
    c.shot_text("spectrum", r"0 2 kHz 4 kHz 6 kHz")
    c.shot_text("tone", r"440 Hz A4 off")
    c.shot_text("semitone_up", r"466 Hz A#4 playing")
    c.shot_text("highest", r"7788 Hz B8 -25 cents")
    c.shot_text("semitone_down", r"7350 Hz A#8 -25 cents")
    c.shot_text("ten_down", r"7340 Hz")
    c.shot_text("lowest", r"61 Hz B1 -21 cents")
    c.shot_text("range", r"left and right are up to [4-9]\d dB apart")
