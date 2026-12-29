"""Checks and tests that are stopped with B: they say so, and nothing half done counts as a result.

SPDX-License-Identifier: MIT
"""
from cards import card_twl
from harness import check, scenario
from steps import enter_from_offer


@scenario("twl_nand_check_stopped", "twl", "dsi", card_twl, nand="dsinand_unl.img", args=["--io-us", "2000"],
          desc="A second NAND check stopped with B among the titles: it says so, instead of calling the titles it did "
               "not get to damaged, and the Setup Check and System Info don't use it")
def _(s):
    s.boot().menu("nand").until("nand", 200000)
    s.pages("nand_first", 9).press("X").until("work").press("B")
    s.until("nand", 200000).shot("nand_stopped").press("B")
    s.simple("setup", "setup", "setup_after")
    s.sysinfo()
    return s.exit()


@check
def _(c):
    c.exit_ok()
    c.shot_text("nand_first", r"Unlaunch 1\.8 is installed")
    c.shot_text("nand_first", r"1 installed, 1 OK, 0 damaged")
    c.shot_text("nand_stopped", r"NAND Health Not run .* Cancelled")
    c.shot_text("nand_stopped", r"missing|damaged| Done |Good", present=False)
    c.status("nand", "INFO", summary=r"^Cancelled$")
    c.sec_text("NAND Health", r"Cancelled")
    c.shot_text("setup_after", r"not installed", present=False)
    c.sec_text("Setup Check", r"Unlaunch is|Unlaunch not", present=False)          # unknown: nothing is claimed
    c.shot_text("sysinfo_nand", r"All Tests > NAND adds partitions")
    c.sec_text("NAND", r"twln free|Unlaunch", present=False)


@scenario("twl_checks_stopped", "twl", "dsi", card_twl, sd="fat32.img", args=["--io-us", "2000", "--cpu-us", "100000"],
          desc="The SD card check, the speed test and the memory test stopped with B: they say so, without "
               "a fault, and nothing takes them for finished")
def _(s):
    s.boot().menu("storage").until("storage", 200000).shot("storage_first").press("X").until("work").press("B")
    s.until("storage", 200000).shot("storage_stopped").press("B")
    s.menu("speed").until("work").press("B").until("Memory Card", 200000).shot("menu_speed")   # straight back to it
    s.menu("memory").until("work").press("B").until("Chips & Memory", 200000)
    s.sysinfo()
    return s.exit()


@check
def _(c):
    c.exit_ok()
    c.shot_text("storage_first", r"File system is FAT32")
    c.shot_text("storage_stopped", r"Storage / SD Card Not run .* Cancelled")
    c.shot_text("menu_speed", r"Speed test Writes, checks and reads .* Cancelled")
    for sec in ("storage", "speed", "memory"):
        c.status(sec, "INFO", summary=r"^Cancelled$")
    c.text(r"Speed test failed", present=False)
    c.sec_text("CPU & Memory", r"Last RAM test", present=False)
    c.sec_text("Storage", r"All Tests > Card > Check the card\s+adds partition")
    c.file("DSMedic/speedtest.tmp", present=False)


@scenario("twl_clock_stopped", "twl", "dsi", card_twl, args=["--rtc-reset"],
          desc="A second clock check stopped with B: Repair Mode does not go by the first one any more")
def _(s):
    s.boot().menu("clock").until("clock").shot("clock_first").press("X").until("work").press("B")
    s.until("clock").shot("clock_stopped").press("B")
    s.menu("repair")
    enter_from_offer(s).shot("repair")
    return s.exit()


@check
def _(c):
    c.exit_ok()
    c.shot_text("clock_first", r"The clock was reset")
    c.shot_text("clock_stopped", r"Clock \(RTC\) Not run .* Cancelled")
    c.shot_text("repair", r"Clock: wrong or reset", present=False)


@scenario("twl_quick_stopped", "twl", "dsi", card_twl,
          desc="The Quick Check stopped with B: the results say so and list the check that was stopped as not done; run "
               "to its end, everything is as usual")
def _(s):
    s.boot().menu("quick").until("work").press("B").until("results", 200000).shot("stopped").press("B")
    s.until("DS Medic").shot("home")
    s.quick_check(shot="finished").press("B")
    return s.exit()


@check
def _(c):
    c.exit_ok()
    c.shot_text("stopped", r"Stopped early\. So far: Nothing wrong was found 2 parts checked")
    c.shot_text("stopped", r"Clock Not run")
    c.shot_text("stopped", r"RAM|Internal memory", present=False)
    c.shot_text("finished", r"8 parts checked")
    c.shot_text("finished", r"Stopped early|Not run", present=False)
    c.status("clock", "PASS")


@scenario("twl_camera_stopped", "twl", "dsi", card_twl,
          desc="The camera test stopped with B before the first picture, then in the second camera, then after a bad "
               "picture: no made-up fault and no good marks, but the fault that was seen stays. A before the first "
               "picture does nothing")
def _(s):
    s.boot().menu("cameras").until("camera_inner_start").press("B").until("camera").shot("at_once").press("X")
    s.until("camera_inner_start").press("A").wait(90).shot("inner").press("A").until("ask Inner camera").press("A")
    s.until("camera_outer_start").wait(20).press("B").until("camera").shot("in_the_second").press("X")
    s.until("camera_inner_start").wait(80).press("A").until("ask Inner camera").press("B")
    s.until("camera_outer_start").wait(20).press("B").until("camera").shot("after_a_fault").press("B")
    return s.exit()


@check
def _(c):
    c.exit_ok()
    for shot in ("at_once", "in_the_second"):
        c.shot_text(shot, r"Camera test stopped early")
        c.shot_text(shot, r"No picture|completely black|[1-9]\d* (warnings?|failed)", present=False)
    c.shot_text("at_once", r"Cameras Not run .* Camera test stopped early")
    c.shot_text("inner", r"Inner camera .* \d+ pictures, [\d.]+ fps")
    c.shot_text("after_a_fault", r"You said the picture looks wrong")
    c.shot_text("after_a_fault", r"Outer camera Not tested Camera test stopped early")
    c.status("camera", "FAIL")


@scenario("twl_audio_stopped", "twl", "dsi", card_twl,
          desc="The audio test stopped with B after one good speaker: no good marks for the rest. After a silent "
               "speaker: that fault stays")
def _(s):
    s.boot().menu("audio").until("ask Audio test").press("A").until("ask Left speaker").press("A")
    s.until("Right speaker").press("B").until("audio").shot("after_one").press("X")
    s.until("ask Audio test").press("A").until("ask Left speaker").press("B")
    s.until("Right speaker").press("B").until("audio").shot("after_a_fault").press("B")
    return s.exit()


@check
def _(c):
    c.exit_ok()
    c.shot_text("after_one", r"Audio Not run .* Audio test stopped early")
    c.shot_text("after_one", r"Good|1 passed", present=False)
    c.shot_text("after_a_fault", r"Left speaker: no sound reported")
    c.shot_text("after_a_fault", r"Audio test stopped early")
    c.status("audio", "FAIL")


@scenario("twl_wifi_stopped", "twl", "dsi", card_twl,
          desc="A second Wi-Fi scan stopped with B: its half list is not System Info's \"Last scan\"")
def _(s):
    s.boot().wifi_scan().menu("i_wifi").until("i_wifi").pages("info_first").press("B")
    s.menu("wifi").until("wifi_scanning").wait(30).press("B").until("Wi-Fi")  # back in the menu
    s.menu("results").until("results").shot("results").press("B")
    s.sysinfo(shots=False)
    return s.exit()


@check
def _(c):
    c.exit_ok()
    c.shot_text("info_first", r"Last scan .*7 networks?")
    c.shot_text("results", r"Wi-Fi Not run")
    c.status("wifi", "INFO", summary=r"^Scan cancelled$")
    c.sec_text("Wi-Fi", r"Last scan", present=False)


@scenario("twl_battery_stopped", "twl", "dsi", card_twl,
          desc="The Battery Test needs a full battery: with less it does not start. Started and stopped with B, it "
               "leaves no result")
def _(s):
    s.add("battery 0x0B").boot().menu("battery").until("battery").press("A")
    s.until("msg Battery Test").shot("not_full").press("A").add("battery 0x0F").wait(60).press("A")
    s.until("runtime").wait(300).press("B", 20).wait(60).shot("still_running").press("B", 130)
    s.until("battery").shot("page_after").press("B")
    return s.menu("gauge").until("power").press("B").exit()


@check
def _(c):
    c.exit_ok()
    c.shot_text("not_full", r"First charge the console until the charge light goes out")
    c.shot_text("still_running", r"0:00:0\d .* Hold to stop B")       # a short press does not stop it
    c.shot_text("page_after", r"Last test", present=False)
    c.sec_text("Battery & Power", r"\[INFO\] No result: it ended before the battery was low")
    c.sec_text("Battery & Power", r"New, says Nintendo", present=False)
