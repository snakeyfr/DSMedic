"""The tests that need the user: touch screen, buttons, display, sound, cameras, battery, power LED and More Tests.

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
    s.touch_all(dsi_mode=True)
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
    c.status("input", "WARN", min_score=85, max_score=99)
    c.text(r"bounc|chatter")
    c.text(r"Lid|hinge")
    c.status("touch", "PASS", min_score=90)
    c.status("display", "PASS", min_score=100)
    c.text(r"Backlight responds to all 5 settings")
    c.status("audio", "PASS", min_score=100)
    c.status("camera", "PASS", min_score=90)
    c.status("wifi", "PASS", "INFO")
    c.text(r"Channel|channel")
    c.status("network", "PASS", min_score=90)
    c.text(r"Download")
    c.status("clock", "PASS", min_score=95)
    c.text(r"internet time|web server")
    c.status("speed", "PASS", "INFO", "WARN")
    c.file("DSMedic/speedtest.tmp", present=False)
    c.status("memory", "PASS", min_score=100)
    c.status("nand", "PASS")
    for n in ["buttons_live", "buttons_report", "touch_accuracy", "touch_jitter", "touch_paint", "touch_report",
              "display_bars", "backlight", "mic_loud", "camera_inner", "camera_outer", "wifi_scan", "network_report",
              "speed_report", "nand_report"]:
        c.screen(n)
    # the whole hint is on the pattern, and the label goes away by itself
    c.shot_text("display_bars", r"Eight clean bars: white, yellow, cyan, green, magenta, red, blue, black\.")
    c.shot_text("display_grid", r"The white border must touch every edge\. Lines should be straight\.")
    label = shot_area(c, "display_checker", 8, 192 + 6 + 136, 248, 192 + 6 + 184)   # on the bottom screen
    c.ok(label is not None and set(b"".join(label)) == {0, 255}, "shot display_checker shows only the pattern")
    # the colours are the user's choice, so the instructions name none
    c.shot_text("touch_accuracy", r"Dots: where the touches landed\. Lines show the error from each target")
    c.shot_text("touch_accuracy", r"\bpink\b", present=False)
    c.shot_text("touch_paint_start", r"until every square is filled\. Squares that stay empty are dead spots")


@scenario("twl_dsi_touch_offset", "twl", "dsi", card_twl, args=["--touch-offset", "13", "10"],
          desc="Digitizer that is out of calibration by 16 px")
def _(s):
    s.boot().touch_all(dsi_mode=True)
    return s.exit()


@check
def _(c):
    c.exit_ok()
    c.status("touch", "WARN", "FAIL", max_score=94)
    c.text(r"calibrat")


@scenario("twl_dsi_touch_dead", "twl", "dsi", card_twl, args=["--touch-dead", "96", "64", "160", "128"],
          desc="Digitizer with a dead 64x64 px area in the middle")
def _(s):
    s.dpad = True  # everything can be reached without the touch screen
    s.boot().menu("touch").until("Touch Screen")
    s.press("DOWN").press("DOWN").press("DOWN").press("A")  # Straight lines
    s.until("touch_hline").add("drag 16 96 240 96 40").press("A")
    s.until("touch_vline").add("drag 128 12 128 180 40").press("A")
    s.until("touch").shot("touch_lines_dead").press("B")
    s.until("Touch Screen").press("DOWN").press("A")  # Paint
    s.until("touch_paint_start").add("scribble").wait(30).press("A")
    s.until("touch").shot("touch_paint_dead").press("B")
    s.until("Touch Screen").press("DOWN").press("DOWN").press("A")  # Live view
    s.until("touch_live").add("drag 20 20 230 170 60").shot("touch_live").press("B")
    s.until("Touch Screen").press("B")
    return s.exit()


@check
def _(c):
    c.exit_ok()
    c.status("touch", "WARN", "FAIL", max_score=90)
    c.text(r"dead|gap|not respond")
    c.screen("touch_live")


@scenario("twl_dsi_battery", "twl", "dsi", card_twl,
          seed={"DSMedic/battery_log.csv": "healthy"},
          desc="Battery health from a previous runtime test (5 h 45 min), a new partial runtime test and the LED test")
def _(s):
    s.boot().menu("power").until("Battery & Power").press("A").until("power").shot("power_health").press("B")
    s.until("Battery & Power").press("DOWN").press("A")
    s.until("ask Battery Runtime Test").shot("runtime_intro").press("A")
    s.until("ask Battery Runtime Test").press("A")  # replace the previous result
    s.until("runtime").wait(4000).shot("runtime_running")
    s.add("charger on").wait(400).shot("runtime_charger").add("charger off").wait(400).press("B", 130)
    s.until("msg Battery Runtime Test").shot("runtime_stopped").press("A")
    s.until("power").press("B")
    s.until("Battery & Power").press("DOWN").press("DOWN").press("A")
    s.until("ask Power LED test").shot("led_ask").press("A").until("led").shot("led")
    s.until("ask Power LED test", 3000).shot("led_done").press("A")
    s.until("power").shot("power_after").press("B")
    s.until("Battery & Power").press("B")
    return s.exit()


@check
def _(c):
    c.exit_ok()
    c.status("power", "PASS", "INFO")
    c.shot_text("led_ask", r"The power LED will turn red, then blue, and then go back to normal")
    c.shot_text("led", r"Red\.\.\.")
    c.shot_text("led_done", r"Did the LED turn red, then blue, and then go back to normal\?")
    c.shot_text("runtime_running", r"Leave the console open and running\s+until it turns off\. Then start DS\s+"
                r"Medic again: it shows the result\.")
    c.shot_text("runtime_running", r"Unplug the charger", present=False)
    c.shot_text("runtime_charger", r"Unplug the charger: time on the\s+charger does not count\.")
    c.text(r"The power LED shows its colours")
    c.text(r"stopped early \(partial result\)")
    log = os.path.join(c.r.card, "DSMedic", "battery_log.csv")
    body = open(log).read() if os.path.exists(log) else ""
    c.ok(body.startswith("# DSMedic battery log v1,DSi,"), "battery log header written")
    c.ok(len([l for l in body.splitlines() if l[:1].isdigit()]) >= 2, "battery log has >= 2 samples")
    c.ok("# end" in body, "battery log closed with '# end'")
    c.screen("power_health")


@scenario("flash_lite_led", "flash", "dslite", card_r4, basic=True,
          desc="The LED test on a DS Lite, whose power LED blinks; the answer is No")
def _(s):
    s.boot().menu("power").until("Battery & Power").press("UP").shot("menu").press("A")
    s.until("ask Power LED test").shot("led_ask").press("A").until("led").shot("led")
    s.until("ask Power LED test", 3000).shot("led_done").press("B").until("power").shot("power").press("B")
    s.until("Battery & Power").press("B")
    return s.exit()


@check
def _(c):
    c.exit_ok()
    c.shot_text("menu", r"Power LED test")
    c.shot_text("led_ask", r"The power LED will blink fast, then slowly, then light steadily again")
    c.shot_text("led", r"Blinking fast")
    c.shot_text("led_done", r"Did the LED blink fast, then slowly, then stay on\?")
    c.shot_text("power", r"The power LED did not blink on request")


@scenario("twl_3ds_no_led", "twl", "3ds", card_twl, desc="A 3DS cannot switch its power LED: there is no such test")
def _(s):
    s.boot().menu("power").until("Battery & Power").press("UP").shot("menu").press("B")
    return s.exit()


@check
def _(c):
    c.exit_ok()
    c.shot_text("menu", r"Battery Health Test")
    c.shot_text("menu", r"Power LED test", present=False)


@scenario("twl_dsi_battery_worn", "twl", "dsi", card_twl, seed={"DSMedic/battery_log.csv": "worn"},
          desc="Battery that lasted only 1 h 50 min in the runtime test")
def _(s):
    s.boot().quick_check().press("B")
    return s.exit()


@check
def _(c):
    c.exit_ok()
    c.status("power", "FAIL")
    c.text(r"Battery is worn out")
    c.text(r"Capacity ~\d+%")


def battery_test(s, charger="plug", shots=True):
    """The guided test from the main menu. charger: "plug" (plugged in when asked), "dead" (the user says it is
    plugged in, the console never sees it), "skip"."""
    s.menu("battery").until("ask Battery Health Test")
    if shots:
        s.shot("bh_intro")
    s.press("A").until("1/4")
    if shots:
        s.shot("bh_rest")
    s.until("2/4", 5000)
    if shots:
        s.wait(120).shot("bh_load")
    s.until("3/4", 10000).until("ask Charger test", 5000)
    if charger == "skip":
        s.press("B")
    else:
        s.press("A").until("Waiting for the charger")
        if charger == "plug":
            s.wait(90).add("charger on")
        else:
            s.until("ask Charger test", 3000).press("A")
    s.until("msg Battery health", 3000).shot("bh_verdict").press("A")
    return s.until("power").shot("bh_power").press("B")


@scenario("twl_battery_health", "twl", "dsi", card_twl, seed={"DSMedic/battery_log.csv": "healthy"},
          desc="Battery Health Test on a DSi with a healthy battery: steady under load, the charger is seen, and "
               "the verdict uses the runtime test on the card too")
def _(s):
    s.boot()
    battery_test(s)
    return s.exit()


@check
def _(c):
    c.exit_ok()
    c.status("power", "PASS", "INFO")
    c.sec_text("Battery & Power", r"Holds its voltage under load")
    c.sec_text("Battery & Power", r"Under load \.+ 4/4 bars \(60 s")
    c.sec_text("Battery & Power", r"The console sees the charger")
    c.sec_text("Battery & Power", r"Battery health: Good \(load and runtime tests\)")
    c.shot_text("bh_load", r"Step 2: under load")
    c.shot_text("bh_verdict", r"Battery health.*Good.*charge held steady.*sees the charger")
    c.shot_text("bh_verdict", r"Capacity about \d+% of new")


@scenario("pico_dslite_battery_worn", "pico", "dslite", card_pico, basic=True, args=["--battery-sag", "1"],
          desc="Battery Health Test on a DS Lite whose battery shows LOW under load and HIGH again at rest, and "
               "whose charge port does not see the charger")
def _(s):
    s.boot()
    battery_test(s, charger="dead")
    return s.exit()


@check
def _(c):
    c.exit_ok()
    c.status("power", "FAIL")
    c.sec_text("Battery & Power", r"At rest \.+ HIGH")
    c.sec_text("Battery & Power", r"Under load \.+ LOW")
    c.sec_text("Battery & Power", r"Shows LOW under load, HIGH again at rest")
    c.sec_text("Battery & Power", r"The console did not see the charger")
    c.sec_text("Battery & Power", r"Battery health: Worn \(load test only\)")
    c.shot_text("bh_verdict", r"Worn.*came back at rest.*did NOT see the charger")


@scenario("twl_battery_low_charging", "twl", "dsi", card_twl, args=["--battery", "0x83"],
          desc="Battery Health Test with an almost empty battery on the charger that stays in: no verdict on the "
               "battery, the charger counts as seen")
def _(s):
    s.boot().menu("battery").until("ask Battery Health Test").press("A")
    s.until("ask Battery Health Test").shot("bh_unplug").press("B")  # keep the charger in
    s.until("1/4").until("3/4", 10000)
    s.until("msg Battery health", 3000).shot("bh_verdict").press("A")
    s.until("power").press("B")
    return s.exit()


@check
def _(c):
    c.exit_ok()
    c.shot_text("bh_unplug", r"Unplug the charger first")
    c.sec_text("Battery & Power", r"The charger was in, so the load test could not judge the battery")
    c.sec_text("Battery & Power", r"At rest \.+ not read")
    c.sec_text("Battery & Power", r"Battery level: only known once the charger is unplugged")
    c.sec_text("Battery & Power", r"\d/4 bars|critically low|Charge \(approx", present=False)
    c.sec_text("Battery & Power", r"The console sees the charger")
    c.sec_text("Battery & Power", r"Battery health: not known yet")
    c.shot_text("bh_verdict", r"Unknown.*charger stayed in")


def more_open(s, index):
    """More Tests menu -> item (the cursor is kept between visits)."""
    s.until("More Tests")
    for _ in range(index):
        s.press("DOWN")
    return s.press("A")


@scenario("twl_more_tests", "twl", "dsi", card_twl, args=["--rtc-drift", "400", "--speaker-dead", "right"],
          desc="More Tests on a DSi whose clock runs 400 ppm fast and whose right speaker is dead: clock accuracy "
               "(1 minute), the speaker and microphone auto test, the stability test (1 minute) and the hinge "
               "cable test (a screen flickered)")
def _(s):
    s.boot().menu("moretests").until("More Tests").shot("more_menu")
    s.press("A").until("ask3 Clock Accuracy").shot("clock_ask").press("A")
    s.until("work").wait(300).shot("clock_running")
    s.until("extra", 20000).shot("clock_result").press("B")
    more_open(s, 1).until("ask Speaker & Mic Auto Test").press("A")
    s.until("Left speaker").wait(30).shot("loop_left")
    s.until("extra", 2000).shot("loop_result").press("B")
    more_open(s, 1).until("ask3 Stability Test").press("A")
    s.until("Stability Test").wait(400).shot("stability_running")
    s.until("extra", 20000).shot("stability_result").press("B")
    more_open(s, 1).until("ask Hinge Cable Test").press("A")
    s.until("Hinge Cable Test").wait(30).shot("hinge_bars").press("A")
    s.until("ask3 Hinge Cable Test").press("Y")
    s.until("extra").shot("more_results").press("B")
    more_open(s, 1).until("extra").shot("results_item").press("B")
    s.until("More Tests").press("B")
    s.until("All Tests").shot("main_after")
    return s.exit()


@check
def _(c):
    c.exit_ok()
    c.status("extra", "FAIL")
    c.sec_text("More Tests", r"Clock rate \.+ \+(39[6-9]|40[0-4]) ppm")
    c.sec_text("More Tests", r"Clock gains about 35 s a day")
    c.sec_text("More Tests", r"Timed for \.+ 60 s")
    c.sec_text("More Tests", r"Only the left speaker reached the microphone")
    c.sec_text("More Tests", r"Right speaker \.+ level \d+ \(not heard\)")
    c.sec_text("More Tests", r"No errors under full load")
    c.sec_text("More Tests", r"Ran for \.+ 1 min 00 s")
    c.sec_text("More Tests", r"A screen flickered while the lid moved")
    c.sec_text("More Tests", r"Temperature", present=False)  # DSi mode: no reading
    c.shot_text("clock_running", r"Timing the clock: \d+ s left")
    c.shot_text("stability_running", r"rounds over 2048 KB")
    c.shot_text("results_item", r"Clock accuracy.*Clock rate \+(39[6-9]|40[0-4]) ppm Per day.*Speakers to microphone")
    c.shot_text("main_after", r"More Tests")


@scenario("pico_dslite_more_tests", "pico", "dslite", card_pico, basic=True, args=["--rtc-drift", "-900"],
          desc="More Tests on a DS Lite (DS mode): a clock 900 ppm slow fails, both speakers work, the stability "
               "test shows the temperature; Repair Mode then has tips for the clock and the hinge")
def _(s):
    s.boot().menu("moretests")
    s.until("More Tests").press("A").until("ask3 Clock Accuracy").press("A")
    s.until("extra", 20000).press("B")
    more_open(s, 1).until("ask Speaker & Mic Auto Test").press("A")
    s.until("extra", 2000).press("B")
    more_open(s, 1).until("ask3 Stability Test").press("A")
    s.until("Stability Test").wait(200).press("B")  # stopped early: too short to tell
    s.until("extra", 2000).shot("stability_stopped").press("B")
    more_open(s, 1).until("ask Hinge Cable Test").press("A")
    s.until("Hinge Cable Test").press("A").until("ask3 Hinge Cable Test").press("A")
    s.until("extra").shot("more_results").press("B")
    s.until("More Tests").press("B")
    s.menu("repair").until("msg Repair Mode").press("A")
    s.until("repair list").shot("repair_list").press("B")
    return s.exit()


@check
def _(c):
    c.exit_ok()
    c.status("extra", "FAIL")
    c.sec_text("More Tests", r"Clock rate \.+ -(89[6-9]|90[0-4]) ppm")
    c.sec_text("More Tests", r"Clock loses 78 s a day: far off")
    c.sec_text("More Tests", r"Per month \.+ loses about 3[89] min")
    c.sec_text("More Tests", r"Both speakers and the microphone work")
    c.sec_text("More Tests", r"too short to tell")
    c.sec_text("More Tests", r"Both screens stayed steady while the lid moved")
    c.shot_text("repair_list", r"Clock loses 78 s a day")


@scenario("twl_touch_redone", "twl", "dsi", card_twl,
          desc="Touch tests done again but stopped with B, or with a stroke that is too short, leave the earlier "
               "results alone; a first line stays when the second one is not drawn")
def _(s):
    at = [0]                                    # the selected row

    def item(row):
        s.until("Touch Screen")
        for _i in range(abs(row - at[0])):
            s.press("DOWN" if row > at[0] else "UP")
        at[0] = row
        return s.press("A")

    def results(shot):
        item(7).until("touch").shot(shot).press("B")

    s.boot().menu("touch")
    item(3).until("touch_hline").add("drag 16 96 240 96 40").until("touch_vline").press("B")
    results("only_horizontal")
    item(3).until("touch_hline").add("drag 16 96 240 96 40").press("A")
    s.until("touch_vline").add("drag 128 12 128 180 40").press("A").until("touch").shot("both_lines").press("B")
    item(3).until("touch_hline").add("drag 16 100 60 100 6").wait(120).press("B")
    results("lines_kept")
    item(4).until("touch_paint_start").add("scribble").until("touch").shot("painted").press("B")
    item(4).until("touch_paint_start").add("drag 16 96 60 96 10").press("B")
    results("paint_kept")
    # another test makes the report again: what was stopped must not have changed what it is made of
    item(2).until("touch_jitter").tap(128, 96, 200).until("touch_jitter_result").press("A")
    s.until("touch").press("DOWN", 30).shot("made_again").press("B")
    return s.until("Touch Screen").press("B").exit()


@check
def _(c):
    c.exit_ok()
    c.shot_text("only_horizontal", r"Horizontal line \(\d+ samples\)")
    c.shot_text("only_horizontal", r"Vertical line", present=False)
    for shot in ("both_lines", "lines_kept", "painted", "paint_kept"):
        c.shot_text(shot, r"Horizontal line \(\d+ samples\).*Vertical line \(\d+ samples\)")
        c.shot_text(shot, r"wavy|dead strip|dead zone", present=False)
    c.screen("made_again")
    c.sec_text("Touch Screen", r"192 of 192 cells")
    c.sec_text("Touch Screen", r"Every area of the screen responds")
    c.sec_text("Touch Screen", r"Horizontal line \(\d+ samples\)[^[]*Length \.+ 224 px")
    c.sec_text("Touch Screen", r"Vertical line \(\d+ samples\)[^[]*Length \.+ 168 px")
