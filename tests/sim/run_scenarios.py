#!/usr/bin/env python3
"""DS Medic UI simulator scenarios.

Runs the real DS Medic application code (src/app + src/core, compiled for the
PC together with src/plat/plat_host.c) against simulated consoles: a DSi, a
DSi running in DS mode, a DS Lite, an original DS and a 3DS. A scripted user
presses buttons, taps and drags the stylus, closes the lid, makes noise into
the microphone and answers the questions. Faults are injected (stopped clock,
bad firmware CRC, damaged NAND, offset or dead digitizer, dead camera/mic,
no Wi-Fi, captive portal, worn battery...) and every run is checked: the
section verdicts, the saved report, the files left on the card and the
privacy masking.

    run_scenarios.py BINDIR OUTDIR [--only a,b] [--list] [--jobs N] [--keep]

BINDIR holds dsmedic_sim_twl and dsmedic_sim_pico, OUTDIR receives one folder
per scenario (screenshots, results.tsv, sections.txt, the card folder) plus
summary.txt. The disk images come from tests/tools/mkimages.py and
mknand.py (make testimg).
"""
import argparse
import concurrent.futures
import json
import os
import re
import shutil
import struct
import subprocess
import sys
import time
import zlib

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.abspath(os.path.join(HERE, "..", ".."))
IMG = os.path.join(ROOT, "build", "testimg")

# ---------------------------------------------------------------------------
# fake card contents


def crc16(data, crc=0xFFFF):
    for b in data:
        crc ^= b
        for _ in range(8):
            crc = (crc >> 1) ^ 0xA001 if crc & 1 else crc >> 1
    return crc


def nds_image(title, gamecode, unitcode=0x00, size=0x8000):
    """A small .nds file with a valid header (logo CRC, header CRC)."""
    h = bytearray(0x200)
    h[0:12] = title.encode()[:12].ljust(12, b"\0")
    h[12:16] = gamecode.encode()[:4]
    h[16:18] = b"01"
    h[0x12] = unitcode
    struct.pack_into("<IIII", h, 0x20, 0x4000, 0x02000000, 0x02000000, 0x2000)
    struct.pack_into("<IIII", h, 0x30, 0x6000, 0x02380000, 0x02380000, 0x1000)
    struct.pack_into("<I", h, 0x80, size)
    struct.pack_into("<H", h, 0x15C, 0xCF56)
    struct.pack_into("<H", h, 0x15E, crc16(h[:0x15E]))
    body = bytes((i * 7 + 3) & 0xFF for i in range(size - 0x200))
    return bytes(h) + body


def put(root, rel, data):
    p = os.path.join(root, rel)
    os.makedirs(os.path.dirname(p), exist_ok=True)
    with open(p, "wb") as f:
        f.write(data)


def sparse(root, rel, size):
    p = os.path.join(root, rel)
    with open(p, "wb") as f:
        f.truncate(size)


def card_twl(root):
    """A complete TWiLight Menu++ SD card with a NAND backup."""
    put(root, "_nds/TWiLightMenu/main.srldr", nds_image("TWLMENUPP", "SRLA", 0x02))
    put(root, "_nds/TWiLightMenu/settings.ini", b"[SRLOADER]\nTHEME = 0\n")
    put(root, "_nds/nds-bootstrap-release.nds", nds_image("NDSBOOTSTRAP", "NDSB", 0x02))
    put(root, "_nds/nds-bootstrap-nightly.nds", nds_image("NDSBOOTSTRAP", "NDSB", 0x02))
    put(root, "BOOT.NDS", nds_image("TWLMENUPP", "SRLA", 0x02))
    put(root, "roms/nds/Homebrew.nds", nds_image("HOMEBREW", "HBRW"))
    sparse(root, "nand.bin", 0xF000000)  # NAND backup (sparse: no real disk use)


def card_twl_bare(root):
    """An SD card without TWiLight Menu++ (DS Medic launched from Unlaunch)."""
    put(root, "BOOT.NDS", nds_image("SOMETHING", "XXXX"))


def card_twl_damaged(root):
    """TWiLight installed, but main.srldr has a broken header and no bootstrap."""
    put(root, "_nds/TWiLightMenu/main.srldr", b"\x00" * 0x100 + bytes(range(256)) * 4)
    put(root, "_nds/TWiLightMenu/settings.ini", b"[SRLOADER]\n")


def card_pico(root):
    """A DSpico micro-SD card with Pico Launcher and Pico Loader."""
    put(root, "_picoboot.nds", nds_image("PICOLAUNCHER", "PICO", 0x00, 0x10000))
    put(root, "_pico/picoLoader7.bin", bytes(range(256)) * 32)
    put(root, "_pico/picoLoader9.bin", bytes(range(256)) * 256)
    put(root, "_pico/aplist.bin", b"APLS" + bytes(124))
    put(root, "_pico/savelist.bin", b"SAVE" + bytes(252))
    put(root, "_pico/patchlist.bin", b"PTCH" + bytes(60))
    put(root, "_pico/biosnds7.rom", bytes(0x4000))
    put(root, "_pico/settings.json", b'{"theme":"default"}\n')
    put(root, "_pico/themes/default/theme.json", b"{}\n")
    put(root, "Games/Homebrew.nds", nds_image("HOMEBREW", "HBRW"))


def card_pico_broken(root):
    """Pico Launcher with a corrupt header and a missing Pico Loader ARM9 binary."""
    put(root, "_picoboot.nds", b"\xff" * 0x400)
    put(root, "_pico/picoLoader7.bin", bytes(range(256)) * 32)


def card_empty(root):
    pass


# ---------------------------------------------------------------------------
# scripted user

FULL_MENU = ["quick", "nand", "storage", "speed", "firmware", "power", "clock", "memory", "touch", "buttons",
             "display", "audio", "cameras", "wifi", "network", "setup", "slots", "sysinfo", "report", "settings",
             "about", "exit"]
BASIC_MENU = [m for m in FULL_MENU if m not in ("nand", "cameras")]
TARGETS = [(x, y) for y in (24, 96, 167) for x in (24, 128, 231)]
INFO_PAGES = ["i_console", "i_cpu", "i_fw", "i_wifi", "i_power", "i_clock", "i_storage", "i_nand", "i_slots",
              "i_regs", "i_soft"]


class Script:
    def __init__(self, basic):
        self.lines = []
        self.menu_names = BASIC_MENU if basic else FULL_MENU
        self.basic = basic

    def add(self, *lines):
        self.lines.extend(lines)
        return self

    def wait(self, n):
        return self.add(f"wait {n}")

    def press(self, keys, n=2):
        return self.add(f"press {keys} {n}")

    def tap(self, x, y, n=3):
        return self.add(f"tap {x} {y} {n}")

    def until(self, name, limit=None):
        if limit:
            self.add(f"limit {limit}")
        self.add(f"until {name}")
        if limit:
            self.add("limit 30000")
        return self

    def shot(self, name):
        return self.add(f"shot {name}")

    # -- flows --------------------------------------------------------------
    def boot(self):
        if self.basic:
            self.until("msg Basic Health Check").shot("basic_notice").press("A")
        return self.until("DS Medic").shot("main_menu")

    def menu(self, name):
        idx = self.menu_names.index(name)
        self.until("DS Medic")
        for _ in range(3):
            self.press("LEFT")
        for _ in range(idx):
            self.press("DOWN")
        return self.press("A")

    def view_back(self, sec, shot=None, limit=None):
        self.until(sec, limit)
        if shot:
            self.shot(shot)
        return self.press("B")

    def quick_check(self, shot="quick_results"):
        self.menu("quick").until("results", 200000).shot(shot)
        return self

    def save_report(self, exists=None):
        """From a results screen: START, handle an existing report, confirm."""
        self.press("START")
        if exists:
            self.until("ask3 Report already exists").shot("report_exists").press(exists)
        return self.until("msg Report saved").shot("report_saved").press("A").until("results")

    def full_report(self, thorough=False, exists=None):
        self.menu("report").until("ask Generate Full Report").press("A" if thorough else "B")
        if exists:
            self.until("ask3 Report already exists", 400000).press(exists)
        self.until("msg Report saved", 400000).press("A").until("results").shot("full_report_results")
        return self.press("B")

    def sysinfo(self, shots=True):
        self.menu("sysinfo")
        for i, page in enumerate(INFO_PAGES):
            self.until(page)
            if shots:
                self.shot("sysinfo_" + page[2:])
            if i + 1 < len(INFO_PAGES):
                self.press("R")
        return self.press("B")

    def buttons(self, bounce=None, skip=(), lid=True):
        self.menu("buttons").until("msg Buttons & Hinge").press("A").until("buttons")
        for k in ["A", "B", "SELECT", "START", "RIGHT", "LEFT", "UP", "DOWN", "R", "L", "X", "Y"]:
            if k in skip:
                continue
            if k == bounce:
                self.add(f"bounce {k}")
            self.press(k, 6).wait(4)
        if lid:
            self.add("lid close").wait(30).add("lid open").wait(10)
        self.shot("buttons_live")
        self.tap(210, 155)
        return self

    def touch_all(self, dsi_mode=True, offset=(0, 0)):
        self.menu("touch").until("Touch Screen").press("A")
        for (x, y) in TARGETS:
            self.until("touch_accuracy").tap(x, y, 40)
        self.until("touch_accuracy_result").shot("touch_accuracy").press("A")
        self.until("touch_jitter").tap(128, 96, 200).until("touch_jitter_result").shot("touch_jitter").press("A")
        self.until("touch_hline").add("drag 16 96 240 96 40").press("A")
        self.until("touch_vline").add("drag 128 12 128 180 40").press("A")
        self.until("touch_paint_start").add("scribble").until("touch_paint").shot("touch_paint")
        if not dsi_mode:
            self.until("touch_pressure").tap(128, 80, 250)
        self.until("touch").shot("touch_report").press("B")
        return self.until("Touch Screen").press("B")

    def display(self, answers=("B", "B", "B"), backlight="A", backlight_ok="A"):
        self.menu("display").until("msg Display test").press("A").until("Red").shot("display_red")
        for i in range(10):  # Red -> Green -> ... -> Edges & grid -> questions
            self.press("A")
            if i == 5:
                self.until("Colour bars").shot("display_bars")
            if i == 7:
                self.until("Checkerboard").wait(130).shot("display_checker")  # label hidden after 2 s
            if i == 8:
                self.until("Edges & grid").shot("display_grid")
        for a in answers:
            self.until("ask Display test").press(a)
        self.until("ask Backlight test").press(backlight)
        if backlight == "A":
            self.until("backlight").shot("backlight").until("ask Backlight test", 5000).press(backlight_ok)
        return self.until("display").shot("display_report").press("B")

    def audio(self, loud=6000, answers=("A", "A", "A")):
        self.menu("audio").until("ask Audio test").press("A")
        for title, a in zip(("Left speaker", "Right speaker", "Frequency sweep"), answers):
            self.until(f"ask {title}").press(a)
        self.until("Microphone: stay quiet").shot("mic_quiet")
        self.until("Microphone: make noise").add(f"mic {loud}").wait(100).shot("mic_loud")
        self.until("audio").add("mic 60").shot("audio_report")
        return self.press("B")

    def cameras(self):
        self.menu("cameras").until("camera_inner_start").wait(40).shot("camera_inner").press("A")
        self.until("ask Inner camera").press("A")
        self.until("camera_outer_start").wait(40).shot("camera_outer").press("A")
        self.until("ask Outer camera").press("A")
        return self.until("camera").shot("camera_report").press("B")

    def wifi_scan(self):
        self.menu("wifi").until("wifi_scanning").wait(200).shot("wifi_scanning")
        self.until("wifi_scan", 2000).shot("wifi_scan").press("A")
        return self.until("wifi").shot("wifi_report").press("B")

    def network(self):
        self.menu("network").until("ask Network Test").press("A")
        return self.until("network", 20000).shot("network_report").press("B")

    def simple(self, item, sec, shot=None, limit=200000):
        return self.menu(item).view_back(sec, shot, limit)

    def exit(self):
        self.menu("exit").until("ask Exit").press("A")
        return self

    def text(self):
        return "\n".join(self.lines) + "\n"


# ---------------------------------------------------------------------------
# results


class Run:
    def __init__(self, sc, outdir, code, wall, stderr):
        self.sc = sc
        self.dir = outdir
        self.code = code
        self.wall = wall
        self.stderr = stderr
        self.head = {}
        self.sec = {}
        self.overall = None
        self.overall_fails = None
        res = os.path.join(outdir, "results.tsv")
        if os.path.exists(res):
            for line in open(res, encoding="utf-8", errors="replace"):
                line = line.rstrip("\n")
                if line.startswith("#"):
                    for m in re.finditer(r"(\w+)=(\S+)", line):
                        self.head[m.group(1)] = m.group(2)
                    if " model=" in line:
                        self.head["model"] = line.split(" model=", 1)[1]
                    if line.startswith("# exit="):
                        self.head["why"] = line.split(" ", 2)[2] if line.count(" ") >= 2 else ""
                    continue
                f = line.split("\t")
                if f[0] == "overall":
                    self.overall = int(f[3])
                    self.overall_fails = int(f[7])
                    continue
                self.sec[f[0]] = dict(ran=f[1] == "1", scored=f[2] == "1", score=int(f[3]), status=f[4],
                                      npass=int(f[5]), nwarn=int(f[6]), nfail=int(f[7]), summary=f[8])
        p = os.path.join(outdir, "sections.txt")
        self.sections = open(p, encoding="utf-8", errors="replace").read() if os.path.exists(p) else ""
        self.card = os.path.join(outdir, "card")
        rp = os.path.join(self.card, "DSMedic", "DSMedic_Report.txt")
        self.report = open(rp, encoding="utf-8", errors="replace").read() if os.path.exists(rp) else None
        sp = os.path.join(outdir, "screens.txt")
        self.screens = open(sp).read().split() if os.path.exists(sp) else []


class Checker:
    def __init__(self, run):
        self.r = run
        self.results = []

    def ok(self, cond, what):
        self.results.append((bool(cond), what))
        return cond

    def exit_ok(self):
        return self.ok(self.r.code == 0, f"simulator exit code 0 (got {self.r.code}: {self.r.head.get('why', '')})")

    def head(self, key, value):
        got = self.r.head.get(key)
        return self.ok(got == str(value), f"{key} = {value} (got {got})")

    def status(self, sid, *allowed, min_score=None, max_score=None, summary=None):
        s = self.r.sec.get(sid)
        if not s or not s["ran"]:
            return self.ok(False, f"{sid}: ran (it did not)")
        good = s["status"] in allowed
        desc = f"{sid}: status in {'/'.join(allowed)} (got {s['status']} {s['score']} '{s['summary']}')"
        if min_score is not None:
            good = good and s["score"] >= min_score
            desc += f", score >= {min_score}"
        if max_score is not None:
            good = good and s["score"] <= max_score
            desc += f", score <= {max_score}"
        if summary is not None:
            good = good and re.search(summary, s["summary"], re.I) is not None
            desc += f", summary ~ /{summary}/"
        return self.ok(good, desc)

    def not_ran(self, sid):
        s = self.r.sec.get(sid)
        return self.ok(s is not None and not s["ran"], f"{sid}: not run")

    def overall(self, lo, hi=100):
        o = self.r.overall
        return self.ok(o is not None and lo <= o <= hi, f"overall score in [{lo}, {hi}] (got {o})")

    def text(self, pattern, where="sections", present=True):
        body = self.r.sections if where == "sections" else (self.r.report or "")
        found = re.search(pattern, body, re.I | re.M) is not None
        return self.ok(found == present, f"{where} {'contains' if present else 'lacks'} /{pattern}/")

    def report_saved(self):
        return self.ok(self.r.report is not None and len(self.r.report) > 2000,
                       "DSMedic/DSMedic_Report.txt written (%d bytes)" % len(self.r.report or ""))

    def file(self, rel, present=True):
        p = os.path.join(self.r.card, rel)
        return self.ok(os.path.exists(p) == present, f"card {'has' if present else 'lacks'} {rel}")

    def screen(self, name):
        found = any(re.search(r"^\d+_" + re.escape(name) + r"\.png$", s) for s in self.r.screens)
        return self.ok(found, f"screenshot {name}")

    def no_clipped_text(self):
        p = os.path.join(self.r.dir, "clipped.txt")
        lines = open(p).read().splitlines() if os.path.exists(p) else []
        for l in lines[:6]:
            self.ok(False, "text drawn correctly: " + l.replace("\t", " | "))
        return self.ok(not lines, "no text cut off at the screen edges or drawn with missing glyphs" +
                       (f" ({len(lines)} cases)" if lines else ""))

    def no_sanitizer_errors(self):
        bad = re.search(r"runtime error|AddressSanitizer|LeakSanitizer|UndefinedBehavior", self.r.stderr)
        return self.ok(bad is None, "no sanitizer reports" + ("" if bad is None else f": {bad.group(0)}"))


# ---------------------------------------------------------------------------
# scenarios

SCENARIOS = []


def scenario(name, edition, profile, card, sd="fat32_small.img", nand="dsinand.img", args=(), basic=False,
             seed=None, desc=""):
    def deco(fn):
        SCENARIOS.append(dict(name=name, edition=edition, profile=profile, card=card, sd=sd, nand=nand,
                              args=list(args), basic=basic, script_fn=fn, seed=seed, desc=desc))
        return fn
    return deco


PRIVATE = [r"00:09:BF:12:34:56", r"DS Medic test unit", r"HomeNet", r"12345678", r"192\.168\.1\.50"]


def check_privacy(c, masked=True):
    for p in PRIVATE[:4]:
        c.text(p, "report", present=not masked)


# 1 -------------------------------------------------------------------------
@scenario("twl_dsi_quick", "twl", "dsi", card_twl,
          desc="DSi in DSi mode from TWiLight Menu++: Quick Health Check, report, System Info, Full Report")
def _(s):
    s.boot().quick_check().save_report()
    s.press("A").until("firmware").shot("result_firmware").press("B")  # open the first result
    s.until("results").press("B")
    s.sysinfo()
    s.full_report(exists="A")
    s.simple("about", "msg About DS Medic", "about")
    return s.exit()


def _check(c):
    c.exit_ok()
    c.head("basic", 0)
    c.head("dsi_mode", 1)
    c.head("model", "DSi")
    c.status("nand", "PASS", min_score=95)
    c.status("firmware", "PASS", min_score=95)
    c.status("storage", "PASS", "WARN", min_score=80)
    c.status("power", "PASS", min_score=95)
    c.status("clock", "PASS", min_score=95)
    c.status("memory", "PASS", min_score=100)
    c.status("setup", "PASS", min_score=95)
    c.status("slots", "INFO", "PASS")
    c.overall(90)
    c.report_saved()
    c.file("DSMedic/DSMedic_Report_2.txt", present=False)
    for t in ["Console", "CPU & Memory", "Firmware & User", "Wi-Fi", "Power", "Clock", "Storage", "NAND", "Slots",
              "Registers", "Software"]:
        c.text(r"^\[%s\]" % re.escape(t), "report")
    c.text(r"Unlaunch", "report")
    c.text(r"TWiLight", "report")
    check_privacy(c, masked=True)
    c.text(r"00:09:BF:xx:xx:xx", "report")
    for n in ["quick_results", "report_saved", "sysinfo_console", "sysinfo_regs", "sysinfo_soft", "about"]:
        c.screen(n)


SCENARIOS[-1]["check"] = _check


# 2 -------------------------------------------------------------------------
@scenario("twl_dsi_privacy_off", "twl", "dsi", card_twl,
          desc="Privacy mode switched off: serials, MAC, SSID and message appear in the report")
def _(s):
    s.boot().menu("settings").until("Settings").press("A").until("Settings").shot("settings_privacy_off").press("B")
    s.full_report()
    return s.exit()


def _check(c):
    c.exit_ok()
    c.report_saved()
    check_privacy(c, masked=False)
    c.text(r"Privacy mode: OFF|privacy[^\n]*off", "report")


SCENARIOS[-1]["check"] = _check


# 3 -------------------------------------------------------------------------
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


def _check(c):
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


SCENARIOS[-1]["check"] = _check


# 4 -------------------------------------------------------------------------
@scenario("twl_dsi_faults", "twl", "dsi", card_twl_damaged, nand="dsinand_unl.img",
          args=["--rtc-stopped", "--fw-bad-crc", "--battery", "0x01", "--cam-dead", "--mic-dead"],
          desc="Fault injection: stopped clock, firmware CRC error, damaged NAND with Unlaunch, almost empty "
               "battery, damaged TWiLight files, dead cameras and microphone")
def _(s):
    s.boot().quick_check().save_report()
    s.press("B")
    s.menu("cameras").until("camera_inner_start").until("camera", 2000).shot("camera_dead").press("B")
    s.menu("audio").until("ask Audio test").press("A")
    for t in ("Left speaker", "Right speaker", "Frequency sweep"):
        s.until(f"ask {t}").press("A")
    s.until("Microphone: make noise").add("mic 6000").until("audio").shot("mic_dead").press("B")
    return s.exit()


def _check(c):
    c.exit_ok()
    c.status("clock", "FAIL")
    c.text(r"not ticking|stopped")
    c.status("firmware", "FAIL", "WARN", max_score=90)
    c.text(r"CRC")
    c.status("nand", "WARN", "FAIL", max_score=95)
    c.text(r"Unlaunch")
    c.status("power", "WARN", "FAIL")
    c.status("setup", "FAIL", "WARN", max_score=80)
    c.text(r"main menu is damaged|damaged \(bad header\)")
    c.status("camera", "FAIL")
    c.status("audio", "FAIL")
    c.text(r"no sound|microphone")
    c.overall(0, 79)
    c.report_saved()


SCENARIOS[-1]["check"] = _check


# 5 -------------------------------------------------------------------------
@scenario("twl_dsi_touch_offset", "twl", "dsi", card_twl, args=["--touch-offset", "13", "10"],
          desc="Digitizer that is out of calibration by 16 px")
def _(s):
    s.boot().touch_all(dsi_mode=True)
    return s.exit()


def _check(c):
    c.exit_ok()
    c.status("touch", "WARN", "FAIL", max_score=94)
    c.text(r"calibrat")


SCENARIOS[-1]["check"] = _check


# 6 -------------------------------------------------------------------------
@scenario("twl_dsi_touch_dead", "twl", "dsi", card_twl, args=["--touch-dead", "96", "64", "160", "128"],
          desc="Digitizer with a dead 64x64 px area in the middle")
def _(s):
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


def _check(c):
    c.exit_ok()
    c.status("touch", "WARN", "FAIL", max_score=90)
    c.text(r"dead|gap|not respond")
    c.screen("touch_live")


SCENARIOS[-1]["check"] = _check


# 7 -------------------------------------------------------------------------
@scenario("twl_dsi_battery", "twl", "dsi", card_twl,
          seed={"DSMedic/battery_log.csv": "healthy"},
          desc="Battery health from a previous runtime test (5 h), a new partial runtime test and the LED test")
def _(s):
    s.boot().menu("power").until("Battery & Power").press("A").until("power").shot("power_health").press("B")
    s.until("Battery & Power").press("DOWN").press("A")
    s.until("ask Battery Runtime Test").shot("runtime_intro").press("A")
    s.until("ask Battery Runtime Test").press("A")  # replace the previous result
    s.until("runtime").wait(4000).shot("runtime_running").press("B", 130)
    s.until("msg Battery Runtime Test").shot("runtime_stopped").press("A")
    s.until("power").press("B")
    s.until("Battery & Power").press("DOWN").press("A")
    s.until("ask Power LED test").press("A").until("led").until("ask Power LED test", 3000).press("A")
    s.until("power").shot("power_after").press("B")
    s.until("Battery & Power").press("B")
    return s.exit()


def _check(c):
    c.exit_ok()
    c.status("power", "PASS", "INFO")
    c.text(r"Power LED blinks on request")
    c.text(r"stopped early \(partial result\)")
    log = os.path.join(c.r.card, "DSMedic", "battery_log.csv")
    body = open(log).read() if os.path.exists(log) else ""
    c.ok(body.startswith("# DSMedic battery log v1,DSi,"), "battery log header written")
    c.ok(len([l for l in body.splitlines() if l[:1].isdigit()]) >= 2, "battery log has >= 2 samples")
    c.ok("# end" in body, "battery log closed with '# end'")
    c.screen("power_health")


SCENARIOS[-1]["check"] = _check


# 8 -------------------------------------------------------------------------
@scenario("twl_dsi_battery_worn", "twl", "dsi", card_twl, seed={"DSMedic/battery_log.csv": "worn"},
          desc="Battery that lasted only 1 h 50 min in the runtime test")
def _(s):
    s.boot().quick_check().press("B")
    return s.exit()


def _check(c):
    c.exit_ok()
    c.status("power", "FAIL")
    c.text(r"Battery is worn out")
    c.text(r"Capacity ~\d+%")


SCENARIOS[-1]["check"] = _check


# 9 -------------------------------------------------------------------------
@scenario("twl_dsi_net_faults", "twl", "dsi", card_twl, args=["--net-portal"],
          desc="Hotel Wi-Fi with a captive login page")
def _(s):
    s.boot().network()
    return s.exit()


def _check(c):
    c.exit_ok()
    c.status("network", "WARN")
    c.text(r"captive portal")


SCENARIOS[-1]["check"] = _check


@scenario("twl_dsi_no_internet", "twl", "dsi", card_twl, args=["--net-local"],
          desc="Router reachable, but no internet behind it")
def _(s):
    s.boot().network()
    return s.exit()


def _check(c):
    c.exit_ok()
    c.status("network", "FAIL", "WARN")
    c.text(r"Router|router")
    c.text(r"DNS")


SCENARIOS[-1]["check"] = _check


@scenario("twl_dsi_no_dhcp", "twl", "dsi", card_twl, args=["--dhcp-fail"],
          desc="Joins the access point, but the router hands out no address")
def _(s):
    s.boot().network()
    return s.exit()


def _check(c):
    c.exit_ok()
    c.status("network", "FAIL", "WARN", max_score=75)
    c.text(r"Connected to access point in 1830 ms")
    c.text(r"Signal \d+%")
    c.text(r"No IP address \(DHCP failed\)")
    c.text(r"DHCP timed out")
    c.text(r"HomeNet", present=False)  # privacy mode


SCENARIOS[-1]["check"] = _check


@scenario("twl_dsi_no_wifi", "twl", "dsi", card_twl, args=["--wifi-fail"],
          desc="Wi-Fi hardware that does not start")
def _(s):
    s.boot().menu("wifi").view_back("wifi", "wifi_fail")
    s.network()
    return s.exit()


def _check(c):
    c.exit_ok()
    c.status("wifi", "FAIL")
    c.status("network", "FAIL")


SCENARIOS[-1]["check"] = _check


@scenario("twl_dsi_no_wfc", "twl", "dsi", card_twl, args=["--no-wfc"],
          desc="No saved Wi-Fi connection")
def _(s):
    s.boot().network()
    return s.exit()


def _check(c):
    c.exit_ok()
    c.status("network", "FAIL", "WARN", "INFO", "SKIP")
    c.text(r"No saved Wi-Fi connection|System Settings > Internet")


SCENARIOS[-1]["check"] = _check


# 10 ------------------------------------------------------------------------
@scenario("twl_dsi_exfat", "twl", "dsi", card_twl, sd="exfat.img",
          desc="SD card formatted as exFAT")
def _(s):
    s.boot().simple("storage", "storage", "storage_exfat")
    return s.exit()


def _check(c):
    c.exit_ok()
    c.status("storage", "FAIL", "WARN")
    c.text(r"exFAT")


SCENARIOS[-1]["check"] = _check


@scenario("twl_dsi_fat32_big", "twl", "dsi", card_twl, sd="fat32.img",
          desc="2.2 GB FAT32 SD card with 32 KB clusters and real files")
def _(s):
    s.boot().simple("storage", "storage", "storage_fat32")
    s.menu("settings").until("Settings").press("DOWN").press("A").until("Settings").press("B")  # thorough ON
    s.simple("storage", "storage", "storage_thorough")
    return s.exit()


def _check(c):
    c.exit_ok()
    c.status("storage", "PASS", "WARN", min_score=80)
    c.text(r"FAT32")
    c.text(r"32 KB")


SCENARIOS[-1]["check"] = _check


# 11 ------------------------------------------------------------------------
@scenario("twl_dsi_dsmode", "twl", "dsi-dsmode", card_twl, basic=True,
          desc="DSi running DS Medic in DS mode: Basic Health Check")
def _(s):
    s.boot().quick_check("basic_results").save_report().press("B")
    s.wifi_scan()
    return s.exit()


def _check(c):
    c.exit_ok()
    c.head("basic", 1)
    c.head("dsi_mode", 0)
    c.ok(c.r.head.get("model") == "DSi/3DS", "model is the DSi/3DS family (%s)" % c.r.head.get("model"))
    c.not_ran("nand")
    c.status("firmware", "PASS")
    c.status("clock", "PASS")
    c.status("wifi", "PASS", "INFO")
    c.report_saved()
    c.text(r"DS mode \(Basic Health Check\)", "report")


SCENARIOS[-1]["check"] = _check


# 12 ------------------------------------------------------------------------
@scenario("twl_3ds", "twl", "3ds", card_twl,
          desc="3DS running DS Medic in DSi mode through TWiLight Menu++")
def _(s):
    s.boot().quick_check().press("B")
    s.sysinfo(shots=False)
    return s.exit()


def _check(c):
    c.exit_ok()
    c.ok("3DS" in c.r.head.get("model", ""), "model is a 3DS (%s)" % c.r.head.get("model"))
    c.ok(c.r.sec["nand"]["status"] != "FAIL", "NAND not failed on a 3DS (%s)" % c.r.sec["nand"]["status"])
    c.text(r"3DS")


SCENARIOS[-1]["check"] = _check


# 13 ------------------------------------------------------------------------
@scenario("pico_dslite_basic", "pico", "dslite", card_pico, basic=True,
          desc="DS Lite booting the DSpico: Basic Health Check, slot-2 cartridge, System Info, every test")
def _(s):
    s.boot().quick_check("basic_results").save_report()
    s.press("B")
    s.sysinfo()
    s.buttons()
    s.until("input").press("B")
    s.touch_all(dsi_mode=False)
    s.display()
    s.audio()
    s.wifi_scan()
    s.network()
    s.full_report(exists="Y")
    return s.exit()


def _check(c):
    c.exit_ok()
    c.head("basic", 1)
    c.head("dsi_mode", 0)
    c.ok("Lite" in c.r.head.get("model", ""), "model is a DS Lite (%s)" % c.r.head.get("model"))
    c.not_ran("nand")
    c.not_ran("camera")
    c.status("setup", "PASS", min_score=95)
    c.text(r"Pico Loader ARM9 present")
    c.status("slots", "PASS", "INFO")
    c.text(r"DSMEDIC TEST")
    c.status("input", "PASS", min_score=100)
    c.status("touch", "PASS", min_score=90)
    c.text(r"[Pp]ressure")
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


SCENARIOS[-1]["check"] = _check


# 14 ------------------------------------------------------------------------
@scenario("pico_ds_phat", "pico", "ds", card_pico, basic=True,
          desc="Original DS (phat): Basic Health Check, backlight on/off, pressure test")
def _(s):
    s.boot().quick_check("basic_results").press("B")
    s.display()
    s.touch_all(dsi_mode=False)
    s.sysinfo(shots=False)
    return s.exit()


def _check(c):
    c.exit_ok()
    c.head("basic", 1)
    c.ok(c.r.head.get("model") == "DS", "model is an original DS (%s)" % c.r.head.get("model"))
    c.status("firmware", "PASS")
    c.status("power", "PASS", "INFO")
    c.text(r"only report high/low")
    c.status("display", "PASS")
    c.text(r"Backlight responds to all 2 settings")
    c.status("touch", "PASS")
    c.not_ran("nand")


SCENARIOS[-1]["check"] = _check


# 15 ------------------------------------------------------------------------
@scenario("pico_dsi_dsmode", "pico", "dsi-dsmode", card_pico, basic=True,
          desc="DSi booting the DSpico in DS mode")
def _(s):
    s.boot().quick_check("basic_results").press("B")
    s.simple("slots", "slots", "slots_report")
    return s.exit()


def _check(c):
    c.exit_ok()
    c.head("basic", 1)
    # DS mode cannot tell a DSi from a 3DS for sure: DS Medic says "DSi/3DS family (DS mode)"
    c.ok(c.r.head.get("model") == "DSi/3DS", "model is the DSi/3DS family (%s)" % c.r.head.get("model"))
    c.status("setup", "PASS")
    c.not_ran("nand")
    c.text(r"DSpico")


SCENARIOS[-1]["check"] = _check


@scenario("pico_broken_setup", "pico", "dslite", card_pico_broken, basic=True,
          desc="DSpico card with a corrupt _picoboot.nds and a missing Pico Loader")
def _(s):
    s.boot().simple("setup", "setup", "setup_broken")
    return s.exit()


def _check(c):
    c.exit_ok()
    c.status("setup", "FAIL")
    c.text(r"_picoboot.nds\)? is damaged|Pico Launcher[^\n]*damaged")
    c.text(r"Pico Loader ARM9 missing")


SCENARIOS[-1]["check"] = _check


@scenario("pico_dsi", "pico", "dsi", card_pico,
          desc="DSi with full DSi-mode access through the DSpico: Quick Health Check with NAND")
def _(s):
    s.boot().quick_check().press("B")
    return s.exit()


def _check(c):
    c.exit_ok()
    c.head("basic", 0)
    c.status("nand", "PASS")
    c.status("setup", "PASS")
    c.text(r"DLDI")


SCENARIOS[-1]["check"] = _check


@scenario("twl_no_card", "twl", "dsi", card_empty, sd=None,
          desc="No SD card block device (storage unavailable) and an empty card folder")
def _(s):
    s.boot().quick_check().press("B")
    return s.exit()


def _check(c):
    c.exit_ok()
    c.status("storage", "FAIL")
    c.status("setup", "WARN", "FAIL")


SCENARIOS[-1]["check"] = _check


# ---------------------------------------------------------------------------
# seeds

def battery_log(kind):
    out = ["# DSMedic battery log v1,DSi,3,1"]
    if kind == "healthy":
        levels = [(0, 15), (3600, 15), (7200, 11), (10800, 11), (14400, 7), (16800, 7), (18000, 3)]
    else:
        levels = [(0, 15), (1800, 11), (3600, 7), (5400, 7), (6600, 3)]
    for t, lvl in levels:
        out.append(f"{t},{lvl},0")
    return "\n".join(out) + "\n"


def seed_card(root, seed):
    for rel, kind in (seed or {}).items():
        put(root, rel, battery_log(kind).encode())


# ---------------------------------------------------------------------------
# PNG recompression (the simulator writes uncompressed PNGs)


def recompress_png(path):
    data = open(path, "rb").read()
    if data[:8] != b"\x89PNG\r\n\x1a\n":
        return
    out = [data[:8]]
    pos = 8
    idat = b""
    chunks = []
    while pos < len(data):
        ln = struct.unpack(">I", data[pos:pos + 4])[0]
        typ = data[pos + 4:pos + 8]
        body = data[pos + 8:pos + 8 + ln]
        pos += 12 + ln
        if typ == b"IDAT":
            idat += body
        else:
            chunks.append((typ, body))
    raw = zlib.decompress(idat)
    z = zlib.compress(raw, 9)

    def chunk(t, b):
        return struct.pack(">I", len(b)) + t + b + struct.pack(">I", zlib.crc32(t + b) & 0xFFFFFFFF)

    for typ, body in chunks:
        if typ == b"IEND":
            out.append(chunk(b"IDAT", z))
        out.append(chunk(typ, body))
    open(path, "wb").write(b"".join(out))


# ---------------------------------------------------------------------------
# runner


def run_one(sc, bindir, outroot):
    out = os.path.join(outroot, sc["name"])
    shutil.rmtree(out, ignore_errors=True)
    os.makedirs(out)
    card = os.path.join(out, "card")
    os.makedirs(card)
    sc["card"](card)
    seed_card(card, sc["seed"])
    script = sc["script_fn"](Script(sc["basic"]))
    with open(os.path.join(out, "script.txt"), "w") as f:
        f.write(script.text())
    exe = os.path.join(bindir, "dsmedic_sim_" + sc["edition"])
    cmd = [exe, "--profile", sc["profile"], "--out", out, "--root", card, "--script",
           os.path.join(out, "script.txt")]
    if sc["sd"]:
        cmd += ["--sd", os.path.join(IMG, sc["sd"])]
    if sc["nand"] and sc["profile"] in ("dsi", "3ds"):
        cmd += ["--nand", os.path.join(IMG, sc["nand"])]
    cmd += sc["args"]
    env = dict(os.environ, ASAN_OPTIONS="detect_leaks=0:abort_on_error=0:halt_on_error=1",
               UBSAN_OPTIONS="halt_on_error=1:print_stacktrace=1")
    t0 = time.time()
    try:
        p = subprocess.run(cmd, stdout=subprocess.PIPE, stderr=subprocess.PIPE, env=env, timeout=1800)
        code, err = p.returncode, p.stderr.decode(errors="replace")
    except subprocess.TimeoutExpired:
        code, err = -9, "timeout"
    wall = time.time() - t0
    with open(os.path.join(out, "stderr.txt"), "w") as f:
        f.write(err)
    for name in os.listdir(out):
        if name.endswith(".png"):
            recompress_png(os.path.join(out, name))
    r = Run(sc, out, code, wall, err)
    c = Checker(r)
    c.no_sanitizer_errors()
    c.no_clipped_text()
    try:
        sc["check"](c)
    except Exception as e:  # a broken check is a failed check
        c.ok(False, f"check raised {type(e).__name__}: {e}")
    return r, c


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("bindir")
    ap.add_argument("outdir")
    ap.add_argument("--only", default="")
    ap.add_argument("--list", action="store_true")
    ap.add_argument("--jobs", type=int, default=max(1, min(8, os.cpu_count() or 1)))
    a = ap.parse_args()
    if a.list:
        for sc in SCENARIOS:
            print(f"{sc['name']:24} {sc['edition']:5} {sc['profile']:11} {sc['desc']}")
        return 0
    todo = SCENARIOS
    if a.only:
        want = set(a.only.split(","))
        todo = [s for s in SCENARIOS if s["name"] in want]
        missing = want - {s["name"] for s in todo}
        if missing:
            print("unknown scenario(s):", ", ".join(sorted(missing)))
            return 2
    for need in ("fat32_small.img", "dsinand.img"):
        if not os.path.exists(os.path.join(IMG, need)):
            print(f"missing {IMG}/{need}: run 'make testimg' first")
            return 2
    os.makedirs(a.outdir, exist_ok=True)
    t0 = time.time()
    results = []
    with concurrent.futures.ThreadPoolExecutor(max_workers=a.jobs) as ex:
        futs = {ex.submit(run_one, sc, a.bindir, a.outdir): sc for sc in todo}
        for fut in concurrent.futures.as_completed(futs):
            r, c = fut.result()
            bad = [w for ok, w in c.results if not ok]
            tag = "PASS" if not bad else "FAIL"
            print(f"[{tag}] {r.sc['name']:24} {len(c.results):3} checks  {r.head.get('frames', '?'):>7} frames  "
                  f"{r.wall:5.1f} s", flush=True)
            for w in bad:
                print(f"         x {w}")
            results.append((r, c))
    results.sort(key=lambda rc: [s["name"] for s in SCENARIOS].index(rc[0].sc["name"]))
    total = sum(len(c.results) for _, c in results)
    failed = sum(1 for _, c in results for ok, _ in c.results if not ok)
    nbad = sum(1 for _, c in results if any(not ok for ok, _ in c.results))
    lines = [f"DS Medic simulator scenarios: {len(results) - nbad}/{len(results)} passed, "
             f"{total - failed}/{total} checks OK ({time.time() - t0:.0f} s)", ""]
    summary = []
    for r, c in results:
        bad = [w for ok, w in c.results if not ok]
        lines.append(f"[{'PASS' if not bad else 'FAIL'}] {r.sc['name']} - {r.sc['desc']}")
        lines.append(f"       {r.sc['edition']} edition, profile {r.sc['profile']}, model {r.head.get('model')}, "
                     f"{r.head.get('frames')} frames, overall {r.overall}")
        for sid, s in r.sec.items():
            if s["ran"]:
                lines.append(f"       {sid:9} {s['status']:4} {s['score']:4}  {s['summary']}")
        for ok, w in c.results:
            lines.append(f"       {'ok ' if ok else 'BAD'} {w}")
        lines.append("")
        summary.append(dict(name=r.sc["name"], edition=r.sc["edition"], profile=r.sc["profile"],
                            desc=r.sc["desc"], passed=not bad, checks=len(c.results), failed=bad,
                            frames=r.head.get("frames"), overall=r.overall,
                            sections={k: v for k, v in r.sec.items() if v["ran"]}))
    with open(os.path.join(a.outdir, "summary.txt"), "w") as f:
        f.write("\n".join(lines))
    with open(os.path.join(a.outdir, "summary.json"), "w") as f:
        json.dump(summary, f, indent=1)
    print(lines[0])
    return 1 if nbad else 0


if __name__ == "__main__":
    sys.exit(main())
