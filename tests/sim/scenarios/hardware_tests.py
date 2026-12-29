"""The tests that need the user: touch screen, buttons, display, sound, cameras, battery, power LED, hinge and clock.

SPDX-License-Identifier: MIT
"""
import os

from cards import card_pico, card_r4, card_twl
from harness import check, scenario
from pictures import shot_area


@scenario("twl_dsi_interactive", "twl", "dsi", card_twl,
          desc="Every interactive test on a healthy DSi: buttons (one bouncing switch), touch suite, display, "
               "audio, cameras, Wi-Fi scan, network test, clock vs. internet time")
def _(s):
    s.boot()
    s.buttons(bounce="A").until("input").shot("buttons_report").press("B")
    s.touch_all()
    s.display()
    s.audio()
    s.cameras()
    s.wifi_scan()
    s.network()
    s.simple("clock", "clock", "clock_report")
    s.simple("firmware", "firmware", "firmware_report")
    s.simple("storage", "storage", "storage_report")
    s.simple("speed", "speed", "speed_report")
    s.simple("memory", "memory", "memory_report", limit=400000)
    s.simple("slots", "slots", "slots_report")
    s.simple("setup", "setup", "setup_report")
    s.simple("nand", "nand", "nand_report")
    return s.exit()


@check
def _(c):
    c.exit_ok()
    c.status("input", "WARN")
    c.sec_text("Buttons & Hinge", r"\[WARN\] A \.+ 1 press, 1 double contact")
    c.text(r"Lid|hinge")
    c.status("touch", "PASS")
    c.status("display", "PASS")
    c.text(r"Backlight responds to all 5 settings")
    c.status("audio", "PASS")
    c.status("camera", "PASS")
    c.status("wifi", "PASS", "INFO")
    c.status("network", "PASS")
    c.text(r"Download")
    c.status("clock", "PASS")
    c.text(r"internet time|web server")
    c.status("speed", "PASS", "INFO", "WARN")
    c.file("DSMedic/speedtest.tmp", present=False)
    c.status("memory", "PASS")
    c.status("nand", "PASS")
    for n in ["buttons_live", "buttons_report", "touch_accuracy", "touch_jitter", "touch_paint", "touch_report",
              "display_bars", "backlight", "mic_loud", "camera_inner", "camera_outer", "wifi_scan", "network_report",
              "speed_report", "nand_report"]:
        c.screen(n)
    # the whole hint is on the pattern, and the label goes away by itself
    c.shot_text("display_bars", r"Eight clean bars: white, yellow, cyan, green, magenta, red, blue, black\.")
    c.shot_text("display_grid", r"The white frame must touch every edge, and the lines must be straight\.")
    label = shot_area(c, "display_checker", 8, 192 + 6 + 136, 248, 192 + 6 + 184)   # on the bottom screen
    c.ok(label is not None and set(b"".join(label)) == {0, 255}, "shot display_checker shows only the pattern")
    # the colours are the user's choice, so the instructions name none
    c.shot_text("touch_accuracy", r"Dots: where the touches landed\. Lines show the error from each target")
    c.shot_text("touch_accuracy", r"\bpink\b", present=False)
    c.shot_text("touch_paint_start", r"Scribble over the whole bottom screen until every square is filled\.")


@scenario("twl_dsi_touch_offset", "twl", "dsi", card_twl, args=["--touch-offset", "13", "10"],
          desc="Digitizer that is out of calibration by 16 px")
def _(s):
    s.boot().touch_all()
    return s.exit()


@check
def _(c):
    c.exit_ok()
    c.status("touch", "WARN", "FAIL")
    c.text(r"calibrat")


@scenario("twl_dsi_touch_dead", "twl", "dsi", card_twl, args=["--touch-dead", "96", "64", "160", "128"],
          desc="Digitizer with a dead 64x64 px area in the middle")
def _(s):
    s.dpad = True  # everything can be reached without the touch screen
    s.boot().menu("paint").until("touch_paint_start").add("scribble").wait(30).press("A")
    s.until("touch").shot("touch_paint_dead").press("B")
    s.menu("touch live").until("touch_live").add("drag 20 20 230 170 60").shot("touch_live").press("B")
    return s.exit()


@check
def _(c):
    c.exit_ok()
    c.status("touch", "WARN")
    c.sec_text("Touch Screen", r"\[WARN\] 16 squares do not answer, but those around do")
    c.shot_text("touch_live", r"Live view")


@scenario("twl_dsi_battery", "twl", "dsi", card_twl,
          seed={"DSMedic/battery_log.csv": "healthy"},
          desc="A battery that lasted 7 hours, as Nintendo says for a new one; then a new test that is stopped too early "
               "to say anything, and the power LED test")
def _(s):
    s.boot().menu("gauge").until("power").shot("power_first").press("B")
    s.menu("runtime").until("battery").shot("page").press("A").until("ask Battery Test").shot("replace").press("A")
    s.until("runtime").wait(8000).shot("running")
    s.add("charger on").wait(400).shot("charger").add("charger off").wait(400).press("B", 130)
    s.until("battery").shot("page_after").press("B")
    s.menu("led").until("ask Power LED test").shot("led_ask").press("A").until("led").shot("led")
    s.until("ask Power LED test", 3000).shot("led_done").press("A")
    s.until("power").shot("power_after").press("B")
    return s.exit()


@check
def _(c):
    c.exit_ok()
    c.status("power", "PASS", "INFO")
    c.shot_text("power_first", r"Until the battery was low 5 h 45 min Until it was off 7 h 00 min New, says Nintendo "
                r"6 to 9 hours .*It lasts as long as Nintendo says for a new one")
    c.shot_text("page", r"Last test: 5 h 45 min until the battery was low, 7 h 00 min until the console was off\. A new "
                r"battery: 6 to 9 hours at this brightness, says Nintendo\.")
    c.shot_text("replace", r"The new test replaces the last result\. Start it\?")
    c.shot_text("running", r"Leave the console open until it turns off by itself, and leave the brightness as it is\. "
                r"Then charge it and start DS Medic again: this page shows the result\.")
    c.shot_text("charger", r"Unplug the charger: with it, the test has no result\.")
    c.shot_text("page_after", r"A console cannot tell how worn its battery is")
    c.shot_text("led_ask", r"The power LED will turn red, then blue, and then go back to normal")
    c.shot_text("led", r"Red\.\.\.")
    c.shot_text("led_done", r"Did the LED turn red, then blue, and then go back to normal\?")
    c.sec_text("Battery & Power", r"The power LED shows its colours")
    c.sec_text("Battery & Power", r"\[INFO\] No result: the charger was plugged in")
    log = os.path.join(c.r.card, "DSMedic", "battery_log.csv")
    body = open(log).read() if os.path.exists(log) else ""
    c.ok(body.startswith("# DSMedic battery log v1,DSi,"), "battery log header written")
    c.ok(len([l for l in body.splitlines() if l[:1].isdigit()]) >= 2, "battery log has >= 2 samples")
    c.ok("# end" in body, "battery log closed with '# end'")


@scenario("flash_lite_led", "flash", "dslite", card_r4, basic=True,
          desc="The LED test on a DS Lite, whose power LED blinks; the answer is No")
def _(s):
    s.boot().menu("led").until("ask Power LED test").shot("led_ask").press("A").until("led").shot("led")
    s.until("ask Power LED test", 3000).shot("led_done").press("B").until("power").shot("power").press("B")
    return s.exit()


@check
def _(c):
    c.exit_ok()
    c.shot_text("led_ask", r"The power LED will blink fast, then slowly, then light steadily again")
    c.shot_text("led", r"Blinking fast")
    c.shot_text("led_done", r"Did the LED blink fast, then slowly, then stay on\?")
    c.shot_text("power", r"The power LED did not blink on request")


@scenario("twl_3ds_no_led", "twl", "3ds", card_twl, desc="A 3DS cannot switch its power LED: there is no such test")
def _(s):
    s.boot().menu("power tests").until("Battery & Power").press("UP").shot("menu").press("B")
    return s.exit()


@check
def _(c):
    c.exit_ok()
    c.shot_text("menu", r"Check battery & power.*Battery Test")
    c.shot_text("menu", r"Power LED test", present=False)


@scenario("twl_dsi_battery_worn", "twl", "dsi", card_twl, seed={"DSMedic/battery_log.csv": "worn"},
          desc="A battery that was empty after 2 h 10 min: a warning, and Repair Mode has a tip")
def _(s):
    s.boot().quick_check().press("B")
    s.menu("repair").shot("tips").press("DOWN").press("A").until("repair detail").shot("tip").press("B")
    return s.exit()


@check
def _(c):
    c.exit_ok()
    c.status("power", "WARN")
    c.sec_text("Battery & Power", r"Until it was off \.+ 2 h 10 min")
    c.sec_text("Battery & Power", r"\[WARN\] It lasts shorter than Nintendo says for a new one")
    c.shot_text("tip", r"The battery may be worn")


@scenario("pico_dslite_battery", "pico", "dslite", card_pico, basic=True,
          desc="The Battery Test's page on a DS Lite: what it can know, and that it wants a full battery first")
def _(s):
    s.add("charger on").boot().menu("battery").until("battery").shot("charging").press("A")
    s.until("msg Battery Test").shot("not_yet").press("A")
    s.add("charger off").wait(60).shot("ready").press("A").until("runtime").wait(200).press("B", 130)
    s.until("battery").press("B")
    return s.menu("gauge").until("power").shot("power").press("B").exit()


@check
def _(c):
    c.exit_ok()
    c.shot_text("charging", r"Let it charge until the charge light goes out\. Then unplug the charger and start")
    c.shot_text("not_yet", r"Let it charge until the charge light goes out")
    c.shot_text("ready", r"Ready when the charge light went out before you unplugged the charger")
    c.sec_text("Battery & Power", r"\[PASS\] Battery: OK")
    c.sec_text("Battery & Power", r"A DS or DS Lite only tells OK from low")
    c.sec_text("Battery & Power", r"\[INFO\] No result: it ended before the battery was low")


@scenario("twl_battery_low_charging", "twl", "dsi", card_twl, args=["--battery", "0x83"],
          desc="An almost empty battery on the charger: the DSi's gauge says nothing true then, so no level is shown")
def _(s):
    s.boot().menu("battery").until("battery").shot("page").press("B")
    return s.menu("gauge").until("power").shot("power").press("B").exit()


@check
def _(c):
    c.exit_ok()
    c.status("power", "INFO", "PASS")
    c.shot_text("page", r"not known while charging")
    c.sec_text("Battery & Power", r"\[INFO\] Battery: not known while the charger is connected")
    c.sec_text("Battery & Power", r"\d of 4 bars|nearly empty", present=False)


@scenario("twl_clock_sound_hinge", "twl", "dsi", card_twl, args=["--rtc-drift", "400", "--speaker-dead", "right"],
          desc="A DSi whose clock runs 400 ppm fast and whose right speaker is dead: clock accuracy (1 minute), the "
               "speaker and microphone auto test and the hinge cable test (a screen flickered)")
def _(s):
    s.boot().menu("drift").until("ask3 Clock Accuracy").shot("clock_ask").press("A")
    s.until("work*").wait(300).shot("clock_running")
    s.until("drift", 20000).shot("clock_result").press("B")
    s.menu("loop").until("ask Speaker & Mic Auto Test").press("A")
    s.until("Left speaker").wait(30).shot("loop_left")
    s.until("loop", 2000).shot("loop_result").press("B")
    s.menu("hinge").until("ask Hinge Cable Test").press("A")
    s.until("Hinge Cable Test").wait(30).shot("hinge_bars").press("A")
    s.until("ask3 Hinge Cable Test").press("Y")
    s.until("hinge").shot("hinge_result").press("B")
    s.menu("results").until("results").shot("all_results").press("B")
    s.menu("tests").shot("parts")
    return s.exit()


@check
def _(c):
    c.exit_ok()
    c.status("drift", "WARN")
    c.sec_text("Clock Accuracy", r"Clock rate \.+ \+(39[6-9]|40[0-4]) ppm")
    c.sec_text("Clock Accuracy", r"\[WARN\] The clock gains about 35 s a day")
    c.sec_text("Clock Accuracy", r"Timed for \.+ 60 s")
    c.status("loop", "WARN")
    c.sec_text("Speakers & Microphone", r"\[WARN\] Only the left speaker reached the microphone")
    c.sec_text("Speakers & Microphone", r"Right speaker \.+ level \d+ \(not heard\)")
    c.status("hinge", "FAIL")
    c.sec_text("Hinge Cable", r"\[FAIL\] A screen flickered while the lid moved")
    c.shot_text("clock_running", r"Timing the clock: \d+ s left")
    c.shot_text("all_results", r"3 parts checked|Clock Accuracy.*Hinge Cable Test")


@scenario("pico_dslite_clock_sound_hinge", "pico", "dslite", card_pico, basic=True, args=["--rtc-drift", "-900"],
          desc="The same on a DS Lite (DS mode): a clock 900 ppm slow, and both speakers and the hinge cable work; "
               "Repair Mode then has a tip for the clock")
def _(s):
    s.boot().menu("drift").until("ask3 Clock Accuracy").press("A").until("drift", 20000).press("B")
    s.menu("loop").until("ask Speaker & Mic Auto Test").press("A").until("loop", 2000).press("B")
    s.menu("hinge").until("ask Hinge Cable Test").press("A")
    s.until("Hinge Cable Test").press("A").until("ask3 Hinge Cable Test").press("A").until("hinge").press("B")
    s.menu("repair").shot("repair_list")
    return s.exit()


@check
def _(c):
    c.exit_ok()
    c.status("drift", "WARN")
    c.sec_text("Clock Accuracy", r"Clock rate \.+ -(89[6-9]|90[0-4]) ppm")
    c.sec_text("Clock Accuracy", r"\[WARN\] The clock loses about 78 s a day")
    c.sec_text("Speakers & Microphone", r"\[PASS\] Both speakers and the microphone work")
    c.sec_text("Hinge Cable", r"\[PASS\] Both screens stayed steady while the lid moved")
    c.shot_text("repair_list", r"loses about 78 s a day|Set the clock")


@scenario("twl_live_monitor", "twl", "dsi", card_twl,
          desc="The Live Monitor on a DSi: the battery's bars until it charges, buttons, the stylus, and B held to leave")
def _(s):
    s.boot().menu("live").until("live monitor").wait(100).shot("battery")
    s.add("charger on").wait(100).shot("charging").press("A+X", 40).shot("buttons").tap(100, 60, 40).shot("touch")
    s.press("B", 40).wait(100).shot("still_there").press("B", 130)  # let go too early the first time
    return s.exit()


@check
def _(c):
    c.exit_ok()
    c.shot_text("battery", r"Battery 4/4 .*Charger no .*Backlight \d")
    c.shot_text("charging", r"Battery \? .*Charger yes")
    c.shot_text("still_there", r"Hold to leave")


@scenario("pico_live_monitor", "pico", "dslite", card_pico, basic=True,
          desc="The Live Monitor on a DS Lite that charges, until the clock's minute changes: the time in the title bar "
               "is drawn again beside the charger's sign")
def _(s):
    s.add("charger on").boot().menu("live").until("live monitor").wait(3700).shot("a_minute_later").press("B", 130)
    return s.exit()


@check
def _(c):
    c.exit_ok()
    c.shot_text("a_minute_later", r"Live Monitor 10:01 Battery OK .*Charger yes")
    c.shot_text("a_minute_later", r"Touch chip \d+\.\d")


@scenario("twl_steady_not_steady", "twl", "dsi", card_twl,
          desc="Steady hold with a stylus that wanders over the whole screen and is lifted again and again")
def _(s):
    s.boot().menu("steady").until("touch_jitter").add("drag 5 5 250 180 40")
    for _ in range(6):
        s.wait(8).add("drag 250 10 6 185 10")
    return s.until("touch_jitter_result").shot("result").press("A").until("touch").press("B").exit()


@check
def _(c):
    c.exit_ok()
    c.shot_text("result", r"Spread \d{3} x \d{3} px, touch lost \d+ times")


@scenario("twl_touch_redone", "twl", "dsi", card_twl,
          desc="Touch tests done again but stopped with B leave the earlier results alone")
def _(s):
    def results(shot):
        s.menu("results").until("results").press("A").until("touch").shot(shot).press("B").until("results").press("B")

    s.boot().menu("paint").until("touch_paint_start").add("scribble").until("touch").shot("painted").press("B")
    s.menu("paint").until("touch_paint_start").add("drag 16 96 60 96 10").press("B")
    results("paint_kept")
    s.menu("accuracy").until("touch_accuracy").tap(24, 24, 40).press("B")
    results("no_accuracy")
    # another test makes the report again: what was stopped must not have changed what it is made of
    s.menu("steady").until("touch_jitter").tap(128, 96, 200).until("touch_jitter_result").press("A")
    return s.until("touch").press("DOWN", 30).shot("made_again").press("B").exit()


@check
def _(c):
    c.exit_ok()
    for shot in ("painted", "paint_kept", "no_accuracy"):
        c.shot_text(shot, r"192 of 192 squares")
        c.shot_text(shot, r"Accuracy \(9 targets\)", present=False)
    c.sec_text("Touch Screen", r"192 of 192 squares")
    c.sec_text("Touch Screen", r"\[PASS\] Every square answers")
    c.sec_text("Touch Screen", r"\[PASS\] The position stays put while held")
