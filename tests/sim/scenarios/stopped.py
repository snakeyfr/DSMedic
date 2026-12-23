"""Checks and tests that are stopped with B: they say so, and nothing half done counts as a result.

SPDX-License-Identifier: MIT
"""
import re

from cards import card_twl
from config import VERSION
from harness import check, scenario


@scenario("twl_nand_check_stopped", "twl", "dsi", card_twl, nand="dsinand_unl.img", args=["--io-us", "2000"],
          desc="A second NAND check stopped with B among the titles: it says so, instead of calling the titles it did "
               "not get to damaged, and the Setup Check and System Info don't use it")
def _(s):
    s.boot().menu("nand").until("nand", 200000)
    for _ in range(12):  # to the titles
        s.press("DOWN")
    s.shot("nand_first").press("X").until("work").press("B")
    s.until("nand", 200000).shot("nand_stopped").press("B")
    s.simple("setup", "setup", "setup_after")
    s.sysinfo()
    return s.exit()


@check
def _(c):
    c.exit_ok()
    c.shot_text("nand_first", r"Unlaunch installed \(1\.8\)")
    c.shot_text("nand_first", r"1 installed, 1 OK, 0 damaged")
    c.shot_text("nand_stopped", r"INFO - Cancelled")
    c.shot_text("nand_stopped", r"/100|missing|damaged| Done ", present=False)
    c.status("nand", "INFO", summary=r"^Cancelled$")
    c.sec_text("NAND Health", r"Cancelled")
    c.shot_text("setup_after", r"not installed", present=False)
    c.sec_text("Setup Check", r"Unlaunch is|Unlaunch not", present=False)          # unknown: nothing is claimed
    c.shot_text("sysinfo_nand", r"All Tests > NAND adds partitions")
    c.sec_text("NAND", r"twln free|Unlaunch", present=False)


@scenario("twl_checks_stopped", "twl", "dsi", card_twl, sd="fat32.img", args=["--io-us", "2000", "--cpu-us", "20000"],
          desc="The SD card check, the speed test and the memory test stopped with B: they say so, with no score and "
               "no fault, and nothing takes them for finished")
def _(s):
    s.boot().menu("storage").until("storage", 200000).shot("storage_first").press("X").until("work").press("B")
    s.until("storage", 200000).shot("storage_stopped").press("B")
    s.menu("speed").until("work").press("B").until("Memory Card", 200000).shot("menu_speed")   # straight back to it
    s.menu("memory").until("work").press("B").until("System", 200000)
    s.sysinfo()
    return s.exit()


@check
def _(c):
    c.exit_ok()
    c.shot_text("storage_first", r"File system is FAT32")
    c.shot_text("storage_stopped", r"INFO - Cancelled")
    c.shot_text("storage_stopped", r"/100|POOR", present=False)
    c.shot_text("menu_speed", r"Speed test Writes, checks and reads .*INFO Cancelled")
    for sec in ("storage", "speed", "memory"):
        c.status(sec, "INFO", summary=r"^Cancelled$")
    c.text(r"Speed test failed", present=False)
    c.sec_text("CPU & Memory", r"Last RAM test", present=False)
    c.shot_text("sysinfo_storage", r"All Tests > SD Card > Check the card\s+adds partition")
    c.file("DSMedic/speedtest.tmp", present=False)


@scenario("twl_quick_stopped", "twl", "dsi", card_twl,
          desc="The Quick Check stopped with B: both views say so and list the check that was stopped as not done, "
               "without a word on the console as a whole; run to its end, everything is as usual")
def _(s):
    s.boot().menu("quick").until("work").press("B").until("results", 200000).shot("stopped_plain").press("Y")
    s.until("results scores").shot("stopped").press("Y").until("results").press("B").until("DS Medic")
    s.quick_check(shot="finished_plain").press("Y").until("results scores").shot("finished").press("Y")
    s.until("results").press("B")
    return s.exit()


@check
def _(c):
    c.exit_ok()
    c.shot_text("stopped", r"HEALTH SO FAR .* Stopped early: not every check was done")
    c.shot_text("stopped", r"great shape|OVERALL HEALTH", present=False)
    c.shot_text("stopped", r"Clock \(RTC\) .*INFO")
    c.shot_text("stopped", r"Memory Test|NAND Health", present=False)
    c.shot_text("stopped_plain", r"Stopped early\. No problems found so far\.")
    c.shot_text("stopped_plain", r"Clock . Not run")
    c.shot_text("stopped_plain", r"great shape", present=False)
    c.shot_text("finished", r"OVERALL HEALTH .* great shape")
    c.shot_text("finished_plain", r"Stopped early|Not run", present=False)
    c.status("clock", "PASS", min_score=100)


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
        c.shot_text(shot, r"INFO - Camera test stopped early")
        c.shot_text(shot, r"No picture|slow frame rate|black|/100|0 passed .* [1-9]\d* (warnings|failed)", present=False)
    c.shot_text("inner", r"Camera Test Inner camera .* fps")
    c.shot_text("after_a_fault", r"You reported a bad picture")
    c.shot_text("after_a_fault", r"Outer camera - Not tested - Camera test stopped early")
    c.status("camera", "FAIL", max_score=69)


@scenario("twl_audio_stopped", "twl", "dsi", card_twl,
          desc="The audio test stopped with B after one good speaker: no 100/100 for the rest. After a silent speaker: "
               "that fault stays")
def _(s):
    s.boot().menu("audio").until("ask Audio test").press("A").until("ask Left speaker").press("A")
    s.until("Right speaker").press("B").until("audio").shot("after_one").press("X")
    s.until("ask Audio test").press("A").until("ask Left speaker").press("B")
    s.until("Right speaker").press("B").until("audio").shot("after_a_fault").press("B")
    return s.exit()


@check
def _(c):
    c.exit_ok()
    c.shot_text("after_one", r"INFO - Audio test stopped early")
    c.shot_text("after_one", r"/100|EXCELLENT|1 passed", present=False)
    c.shot_text("after_a_fault", r"Left speaker: no sound reported")
    c.shot_text("after_a_fault", r"- Audio test stopped early")
    c.status("audio", "FAIL", max_score=69)


@scenario("twl_wifi_stopped", "twl", "dsi", card_twl,
          desc="A second Wi-Fi scan stopped with B: its half list is not System Info's \"Last scan\"")
def _(s):
    s.boot().wifi_scan().sysinfo()
    s.menu("wifi").until("wifi_scanning").wait(30).press("B").until("wifi").shot("stopped").press("B")
    s.sysinfo(shots=False)
    return s.exit()


@check
def _(c):
    c.exit_ok()
    c.shot_text("sysinfo_wifi", r"Last scan .*7 networks?")
    c.shot_text("stopped", r"INFO - Scan cancelled")
    c.status("wifi", "INFO", summary=r"^Scan cancelled$")
    c.sec_text("Wi-Fi", r"Last scan", present=False)


@scenario("twl_battery_stopped", "twl", "dsi", card_twl,
          desc="Battery Health Test: B stops it while it waits for the charger to be unplugged; while it looks for "
               "the charger B skips that step only")
def _(s):
    s.boot().add("charger on").menu("battery").until("ask Battery Health Test").press("A")
    s.until("ask Battery Health Test").press("A").until("Waiting for unplugging").shot("unplug_wait").press("B")
    s.until("DS Medic").shot("stopped")
    s.add("charger off").menu("battery").until("ask Battery Health Test").press("A")
    s.until("1/4").until("ask Charger test", 20000).press("A").until("Waiting for the charger").press("B")
    s.until("msg Battery health", 3000).shot("bh_verdict").press("A")
    s.until("power").press("B")
    return s.exit()


@check
def _(c):
    c.exit_ok()
    c.shot_text("unplug_wait", r"Waiting for the charger to be unplugged")
    c.shot_text("unplug_wait", r"B: stop")
    c.shot_text("stopped", r"Battery Health Test .* DS Medic " + re.escape(VERSION))    # back in the menu, no verdict
    c.shot_text("bh_verdict", r"Battery health")
    c.text(r"charger was not|did not see the charger|charger is not seen", present=False)
