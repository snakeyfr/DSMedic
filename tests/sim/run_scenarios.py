#!/usr/bin/env python3
"""DS Medic UI simulator scenarios.

Runs the real DS Medic application code (src/app + src/core, compiled for the
PC together with src/plat/sim) against simulated consoles: a DSi, a
DSi running in DS mode, a DS Lite, an original DS and a 3DS. A scripted user
presses buttons, taps and drags the stylus, closes the lid, makes noise into
the microphone and answers the questions. Faults are injected (stopped clock,
bad firmware CRC, damaged NAND, offset or dead digitizer, dead camera/mic,
no Wi-Fi, captive portal, worn battery...) and every run is checked: the
section verdicts, the saved report, the files left on the card and the
privacy masking.

    run_scenarios.py BINDIR OUTDIR [--only a,b] [--list] [--jobs N] [--keep]

BINDIR holds the three builds (dsmedic_sim_twl, _pico for the DSpico and _flash
for the Flashcart build), OUTDIR receives one folder per scenario (screenshots,
results.tsv, sections.txt, the card folder) plus summary.txt. The disk images
come from tests/tools/mkimages.py and mknand.py (make testimg). What the
scripted user can do is in screens.py.
"""
import argparse
import concurrent.futures
import filecmp
import hashlib
import json
import os
import re
import shutil
import struct
import subprocess
import sys
import threading
import time
import urllib.parse
import zlib

from screens import INFO_PAGES, MENUS, SETTINGS_LINES, TARGETS, Script, start_notice

HERE = os.path.dirname(os.path.abspath(__file__))
KEEP = False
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


def card_r4(root):
    """An original R4 card: the R4 kernel's boot file and system folder, and a game folder."""
    put(root, "_DS_MENU.DAT", bytes(range(256)) * 64)
    put(root, "_system_/_sys_data/r4_icon.bmp", b"BM" + bytes(62))
    put(root, "Games/Homebrew.nds", nds_image("HOMEBREW", "HBRW"))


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

    def wifi_log(self):
        p = os.path.join(self.dir, "wifi_log.txt")
        return open(p).read().splitlines() if os.path.exists(p) else []


class Checker:
    def __init__(self, run):
        self.r = run
        self.results = []

    def ok(self, cond, what):
        self.results.append((bool(cond), what))
        return cond

    def exit_ok(self):
        first = self.r.first
        if first and "--cut-power" not in self.r.sc["args"]:
            self.ok(first.code == 0, f"first start: exit code 0 (got {first.code}: {first.head.get('why', '')})")
        for run in (first, self.r):
            log = run.wifi_log() if run and run.code == 0 else []
            if log:
                self.ok("left on" not in log and "kept awake" not in log,
                        f"the connection is closed, and the console may sleep again ({log[-2:]})")
        return self.ok(self.r.code == 0, f"simulator exit code 0 (got {self.r.code}: {self.r.head.get('why', '')})")

    def wifi(self, want, run=None):
        """The connection: when it went "on" and "off", what was asked for meanwhile, and what went wrong
        (--net-trouble), in this order."""
        got = (run or self.r).wifi_log()
        return self.ok(got == want, f"the connection: {got} == {want}")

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

    def sec_text(self, title, pattern, present=True):
        """Like text(), but only inside one section of sections.txt ("[Title] ..." up to the next section)."""
        m = re.search(r"^\[" + re.escape(title) + r"\].*?(?=^\[|\Z)", self.r.sections, re.M | re.S)
        body = m.group(0) if m else ""
        found = re.search(pattern, body, re.I | re.M) is not None
        return self.ok(m is not None and found == present,
                       f"[{title}] {'contains' if present else 'lacks'} /{pattern}/" + ("" if m else " (no section)"))

    def report_saved(self):
        return self.ok(self.r.report is not None and len(self.r.report) > 2000,
                       "DSMedic/DSMedic_Report.txt written (%d bytes)" % len(self.r.report or ""))

    def file(self, rel, present=True):
        p = os.path.join(self.r.card, rel)
        return self.ok(os.path.exists(p) == present, f"card {'has' if present else 'lacks'} {rel}")

    def screen(self, name):
        found = any(re.search(r"^\d+_" + re.escape(name) + r"\.png$", s) for s in self.r.screens)
        return self.ok(found, f"screenshot {name}")

    def shot_body(self, name, run=None):
        """The pictures of shot `name`, and the text on them."""
        r = run or self.r
        shots = [s for s in r.screens if re.search(r"^\d+_" + re.escape(name) + r"\.png$", s)]
        body = ""
        for fn in shots:
            p = os.path.join(r.dir, fn[:-4] + ".txt")
            if os.path.exists(p):
                body += " ".join(re.sub(r"^\s*-?\d+,\s*-?\d+ ", "", line)
                                 for line in open(p, encoding="utf-8", errors="replace")
                                 if not line.startswith("[")) + "\n"
        return shots, re.sub(r"\s+", " ", body)

    def shot_text(self, name, pattern, present=True, run=None):
        """The text on the screens when shot `name` was taken (NNN_name.txt, lines joined).
        run: the run to look in (default the last; c.r.first for the first start)."""
        shots, body = self.shot_body(name, run)
        if LANG != "en":  # other words, but the same screens
            return self.ok(bool(shots), f"shot {name}")
        found = re.search(pattern, body, re.I) is not None
        return self.ok(bool(shots) and found == present,
                       f"shot {name} {'shows' if present else 'lacks'} /{pattern}/" + ("" if shots else " (no shot)"))

    def accent(self, name, hue, tol=20, run=None):
        """The main colour of the top screen in shot `name` has about this hue (degrees)."""
        r = run or self.r
        shots = [fn for fn in r.screens if re.search(r"^\d+_" + re.escape(name) + r"\.png$", fn)]
        got = accent_hue(os.path.join(r.dir, shots[0])) if shots else None
        near = got is not None and min(abs(got - hue), 360 - abs(got - hue)) <= tol
        return self.ok(near, f"shot {name} is coloured hue {hue}" +
                       (" (no shot)" if not shots else f" (measured {got:.0f})" if got is not None else
                        " (no colour found)"))

    def no_clipped_text(self):
        p = os.path.join(self.r.dir, "clipped.txt")
        lines = open(p).read().splitlines() if os.path.exists(p) else []
        for l in lines[:6]:
            self.ok(False, "text drawn correctly: " + l.replace("\t", " | "))
        return self.ok(not lines, "no text cut off, drawn with missing glyphs or drawn over other text" +
                       (f" ({len(lines)} cases)" if lines else ""))

    def card_text(self, rel, pattern, present=True, count=None):
        p = os.path.join(self.r.card, rel)
        body = open(p, encoding="utf-8", errors="replace").read() if os.path.exists(p) else ""
        n = len(re.findall(pattern, body, re.I | re.M))
        if count is not None:
            return self.ok(n == count, f"{rel} has /{pattern}/ {count} time(s) (got {n})")
        return self.ok((n > 0) == present, f"{rel} {'contains' if present else 'lacks'} /{pattern}/")

    def fsck(self, key):
        """The FAT volume in a disk image passes fsck.fat -n (dosfstools)."""
        img = self.r.imgs.get(key)
        if not img:
            return self.ok(False, f"fsck {key}: no image")
        rc, out = fsck_fat(img, os.path.join(self.r.dir, "img", key + ".part"))
        if rc != 0:
            with open(os.path.join(self.r.dir, f"fsck_{key}.txt"), "w") as f:
                f.write(out)
        return self.ok(rc == 0, f"fsck.fat finds no problem in the {key} image" +
                       ("" if rc == 0 else f" (exit {rc}: {out.strip().splitlines()[-1] if out.strip() else ''})"))

    def image_unchanged(self, key):
        """The disk image is byte for byte what it was before the run (after a rollback)."""
        img, ref = self.r.imgs.get(key), self.r.imgs.get(key + "_orig")
        same = img and ref and files_equal(img, ref)
        return self.ok(same, f"{key} image identical to before the repair")

    def no_sanitizer_errors(self):
        bad = re.search(r"runtime error|AddressSanitizer|LeakSanitizer|UndefinedBehavior", self.r.stderr)
        return self.ok(bad is None, "no sanitizer reports" + ("" if bad is None else f": {bad.group(0)}"))


# ---------------------------------------------------------------------------
# scenarios

SCENARIOS = []


# DSMedic/settings.ini of most scenarios: diagnostics already answered (off),
# so the question at the first start and "Upload info?" stay out of the way.
VERSION = re.search(r'DM_VERSION_STR "([^"]+)"', open(os.path.join(ROOT, "src", "core", "common", "dm_common.h")).read()).group(1)
# a card that has seen this version (no diagnostics question, no "What's new")
SETTINGS_OFF = f"diagnostics=off\r\nask_after_tests=on\r\nlast_version={VERSION}\r\n"
SERVER = "http://diag.example/dsmedic/"


def scenario(name, edition, profile, card, sd="fat32_small.img", nand="dsinand.img", args=(), basic=False,
             seed=None, desc="", writable=False, prep=None, args2=None, settings=SETTINGS_OFF):
    """writable: the scenario works on copies of the disk images (repairs write to them).
    prep(ctx): makes faults in those copies or adds files to the card before the run. ctx holds out, card, sd and
    nand; what prep adds to it can be named in args, like {out} (the scenario's folder), and is c.r.ctx for the
    checks. ctx["stop"], if set, is called after them.
    args2: options of a second run on the same card and images (set "script2" on the scenario).
    settings: contents of DSMedic/settings.ini before the run (None: no file, a first start)."""
    def deco(fn):
        SCENARIOS.append(dict(name=name, edition=edition, profile=profile, card=card, sd=sd, nand=nand,
                              args=list(args), basic=basic, script_fn=fn, seed=seed, desc=desc,
                              writable=writable, prep=prep, args2=None if args2 is None else list(args2),
                              settings=settings))
        return fn
    return deco


def png_rows(path):
    """Width, height and RGB rows of a simulator screenshot (8-bit RGB, filter 0)."""
    data = open(path, "rb").read()
    pos, w, h, idat = 8, 0, 0, b""
    while pos + 8 <= len(data):
        n, typ = struct.unpack(">I4s", data[pos:pos + 8])
        body = data[pos + 8:pos + 8 + n]
        if typ == b"IHDR":
            w, h = struct.unpack(">II", body[:8])
        elif typ == b"IDAT":
            idat += body
        pos += 12 + n
    raw = zlib.decompress(idat)
    stride = 1 + 3 * w
    rows = [raw[y * stride:(y + 1) * stride] for y in range(h)]
    assert all(r[0] == 0 for r in rows), "the simulator writes unfiltered rows"
    return w, h, [r[1:] for r in rows]


def shot_area(c, name, x0, y0, x1, y1):
    """The pixels of an area of shot `name`: rows 0..191 are the top screen, 198..389 the bottom one (None: no shot)."""
    fn = next((s for s in c.r.screens if re.search(r"^\d+_" + re.escape(name) + r"\.png$", s)), None)
    if not fn:
        return None
    rows = png_rows(os.path.join(c.r.dir, fn))[2]
    return [row[3 * x0:3 * x1] for row in rows[y0:y1]]


def accent_hue(path, y0=0, y1=192):
    """The mean hue (degrees) of the strongly coloured pixels in rows y0..y1-1 (the top screen by
    default), or None when there are too few."""
    import colorsys
    import math
    w, h, rows = png_rows(path)
    sx = sy = 0.0
    n = 0
    for y in range(y0, min(y1, h)):
        row = rows[y]
        for x in range(w):
            hh, ss, vv = colorsys.rgb_to_hsv(row[3 * x] / 255, row[3 * x + 1] / 255, row[3 * x + 2] / 255)
            if ss > 0.45 and vv > 0.45:
                sx += math.cos(hh * 2 * math.pi)
                sy += math.sin(hh * 2 * math.pi)
                n += 1
    return math.degrees(math.atan2(sy, sx)) % 360 if n >= 50 else None


PRIVATE = [r"00:09:BF:12:34:56", r"DS Medic test unit", r"HomeNet", r"12345678", r"192\.168\.1\.50"]


def check_privacy(c, masked=True):
    for p in PRIVATE[:4]:
        c.text(p, "report", present=not masked)


# 1 -------------------------------------------------------------------------
@scenario("twl_dsi_quick", "twl", "dsi", card_twl,
          desc="DSi in DSi mode from TWiLight Menu++: Quick Health Check, report, System Info, Full Report")
def _(s):
    s.boot().quick_check().save_report()
    s.press("A").until("firmware").shot("result_firmware")             # open the first result
    s.press("X").until("firmware").shot("result_again").press("B")     # and run its check again
    s.until("results").press("B")
    s.menu("tests").until("All Tests").press("DOWN").press("DOWN").press("RIGHT").shot("menu_nand").press("B")
    s.sysinfo()
    s.full_report(exists="A")
    s.simple("about_app", "about", "about")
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
    for t in ["Console", "CPU & Memory", "Firmware", "Wi-Fi", "Power", "Clock", "Storage", "NAND", "Slots",
              "Registers", "Software"]:
        c.text(r"^\[%s\]" % re.escape(t), "report")
    c.text(r"Unlaunch", "report")
    c.text(r"TWiLight", "report")
    check_privacy(c, masked=True)
    c.text(r"00:09:BF:xx:xx:xx", "report")
    # the DSi system version from the Version Data title, on two System Info pages
    c.sec_text("Console", r"System version \.+ 1\.4\.5U$")
    c.sec_text("Console", r"Serial \.+ TW\*{10} \(masked\)")
    c.sec_text("Software", r"DSi System Menu \.+ 1\.4\.5U$")
    for n in ["quick_results", "report_saved", "sysinfo_console", "sysinfo_regs", "sysinfo_soft", "about"]:
        c.screen(n)
    c.shot_text("full_report_saved", r"Report saved")
    c.shot_text("full_report_saved", r"Running diagnostics", present=False)     # the checks are done
    c.shot_text("result_firmware", r"Run again")
    c.shot_text("result_again", r"checked again at 10:0\d:\d\d")
    c.shot_text("menu_nand", r"NAND Health The DSi's internal .* PASS 100/100 EXCELLENT All Tests")   # the score once
    c.shot_text("sysinfo_cpu", r"CPU & Memory 2/11 Console CPU & Memory Firmware Wi-Fi Power Clock Storage NAND Slots "
                               r"Registers Software")   # a button for every page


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
    # the whole hint is on the pattern, and the label goes away by itself
    c.shot_text("display_bars", r"Eight clean bars: white, yellow, cyan, green, magenta, red, blue, black\.")
    c.shot_text("display_grid", r"The white border must touch every edge\. Lines should be straight\.")
    label = shot_area(c, "display_checker", 8, 192 + 6 + 136, 248, 192 + 6 + 184)   # on the bottom screen
    c.ok(label is not None and set(b"".join(label)) == {0, 255}, "shot display_checker shows only the pattern")
    # the colours are the user's choice, so the instructions name none
    c.shot_text("touch_accuracy", r"Dots: where the touches landed\. Lines show the error from each target")
    c.shot_text("touch_accuracy", r"\bpink\b", present=False)
    c.shot_text("touch_paint_start", r"until every square is filled\. Squares that stay empty are dead spots")


SCENARIOS[-1]["check"] = _check


# 4 -------------------------------------------------------------------------
@scenario("twl_dsi_faults", "twl", "dsi", card_twl_damaged, nand="dsinand_unl.img",
          settings=SETTINGS_OFF + "nand_tools=on\r\n",
          args=["--rtc-stopped", "--fw-bad-crc", "--battery", "0x01", "--cam-dead", "--mic-dead"],
          desc="Fault injection: stopped clock, firmware CRC error, damaged NAND with Unlaunch, almost empty "
               "battery, damaged TWiLight files, dead cameras and microphone")
def _(s):
    s.boot().quick_check(offer="A")
    s.until("msg Repair Mode").shot("repair_intro").press("A")
    s.until("repair list").shot("repair_list")
    s.press("A").until("repair detail").shot("repair_detail").press("B")
    s.until("repair list").press("DOWN").press("DOWN").press("DOWN").shot("repair_list_tip")
    s.press("B").until("results").shot("quick_results").save_report()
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
    for n in ["quick_results_offer", "repair_intro", "repair_list", "repair_detail", "repair_list_tip"]:
        c.screen(n)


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


def _check(c):
    c.exit_ok()
    c.status("touch", "WARN", "FAIL", max_score=90)
    c.text(r"dead|gap|not respond")
    c.screen("touch_live")


SCENARIOS[-1]["check"] = _check


# 7 -------------------------------------------------------------------------
@scenario("twl_dsi_battery", "twl", "dsi", card_twl,
          seed={"DSMedic/battery_log.csv": "healthy"},
          desc="Battery health from a previous runtime test (5 h 45 min), a new partial runtime test and the LED test")
def _(s):
    s.boot().menu("power").until("Battery & Power").press("A").until("power").shot("power_health").press("B")
    s.until("Battery & Power").press("DOWN").press("A")
    s.until("ask Battery Runtime Test").shot("runtime_intro").press("A")
    s.until("ask Battery Runtime Test").press("A")  # replace the previous result
    s.until("runtime").wait(4000).shot("runtime_running").press("B", 130)
    s.until("msg Battery Runtime Test").shot("runtime_stopped").press("A")
    s.until("power").press("B")
    s.until("Battery & Power").press("DOWN").press("DOWN").press("A")
    s.until("ask Power LED test").shot("led_ask").press("A").until("led").shot("led").until("ask Power LED test", 3000).shot("led_done").press("A")
    s.until("power").shot("power_after").press("B")
    s.until("Battery & Power").press("B")
    return s.exit()


def _check(c):
    c.exit_ok()
    c.status("power", "PASS", "INFO")
    c.shot_text("led_ask", r"The power LED will turn red, then blue, and then go back to normal")
    c.shot_text("led", r"Red\.\.\.")
    c.shot_text("led_done", r"Did the LED turn red, then blue, and then go back to normal\?")
    c.text(r"The power LED shows its colours")
    c.text(r"stopped early \(partial result\)")
    log = os.path.join(c.r.card, "DSMedic", "battery_log.csv")
    body = open(log).read() if os.path.exists(log) else ""
    c.ok(body.startswith("# DSMedic battery log v1,DSi,"), "battery log header written")
    c.ok(len([l for l in body.splitlines() if l[:1].isdigit()]) >= 2, "battery log has >= 2 samples")
    c.ok("# end" in body, "battery log closed with '# end'")
    c.screen("power_health")


SCENARIOS[-1]["check"] = _check


# 7b ------------------------------------------------------------------------
@scenario("flash_lite_led", "flash", "dslite", card_r4, basic=True, desc="The LED test on a DS Lite, whose power LED blinks; the answer is No")
def _(s):
    s.boot().menu("power").until("Battery & Power").press("UP").shot("menu").press("A")
    s.until("ask Power LED test").shot("led_ask").press("A").until("led").shot("led")
    s.until("ask Power LED test", 3000).shot("led_done").press("B").until("power").shot("power").press("B")
    s.until("Battery & Power").press("B")
    return s.exit()


def _check(c):
    c.exit_ok()
    c.shot_text("menu", r"Power LED test")
    c.shot_text("led_ask", r"The power LED will blink fast, then slowly, then light steadily again")
    c.shot_text("led", r"Blinking fast")
    c.shot_text("led_done", r"Did the LED blink fast, then slowly, then stay on\?")
    c.shot_text("power", r"The power LED did not blink on request")


SCENARIOS[-1]["check"] = _check


# 7c ------------------------------------------------------------------------
@scenario("twl_3ds_no_led", "twl", "3ds", card_twl, desc="A 3DS cannot switch its power LED: there is no such test")
def _(s):
    s.boot().menu("power").until("Battery & Power").press("UP").shot("menu").press("B")
    return s.exit()


def _check(c):
    c.exit_ok()
    c.shot_text("menu", r"Battery Health Test")
    c.shot_text("menu", r"Power LED test", present=False)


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
    # DS mode has no serial number, but the firmware's Wi-Fi module byte (01, DWM-W015) only came in a DSi
    c.ok(c.r.head.get("model") == "DSi", "model is a DSi (%s)" % c.r.head.get("model"))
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
    c.text(r"A DS or DS Lite can only report high or low")
    c.status("display", "PASS")
    c.text(r"Backlight responds to both settings")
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
    # DS mode has no serial number, but the firmware's Wi-Fi module byte (01, DWM-W015) only came in a DSi
    c.ok(c.r.head.get("model") == "DSi", "model is a DSi (%s)" % c.r.head.get("model"))
    c.status("setup", "PASS")
    c.not_ran("nand")
    c.text(r"DSpico")


SCENARIOS[-1]["check"] = _check


# ---------------------------------------------------------------------------
# Other flashcarts: DS Medic finds the card by its DLDI driver and says what
# can't be done with it ("Use a supported card: ...")

R4_DLDI = ["--dldi", "R4(DS) - Revolution for DS (v3)", "R4TF", "0x23"]


# FC1 -----------------------------------------------------------------------
@scenario("pico_dsi_dsmode_r4", "pico", "dsi-dsmode", card_r4, basic=True, args=R4_DLDI,
          desc="The DSpico build on an original R4 in a DSi (DS mode only): NAND Health and Cameras are listed dimmed "
               "and explain which cards can; Setup Check names the card, finds the R4 kernel's files and says which "
               "build is made for it")
def _(s):
    s.boot()
    s.menu("nand").until("msg NAND Health").shot("nand_not_possible").press("A")
    s.menu("cameras").until("msg Cameras").press("A")
    s.simple("setup", "setup", "setup_r4")
    return s.exit()


def _check(c):
    c.exit_ok()
    c.shot_text("nand_not_possible", r"Not possible on your Original R4 / M3 Simply")
    c.shot_text("nand_not_possible", r"Use a supported card: a DSpico")
    c.sec_text("Setup Check", r"The Flashcart build of DS Medic is the one for\s+this card")
    c.not_ran("nand")
    c.not_ran("camera")
    c.sec_text("Setup Check", r"Card \.+ Original R4 / M3 Simply")
    c.sec_text("Setup Check", r"Driver \.+ R4\(DS\) - Revolution for DS \(v3\) \('R4TF'\)")
    c.sec_text("Setup Check", r"Menu files \.+ _DS_MENU\.DAT, _system_/")
    c.sec_text("Setup Check", r"Reports, repairs \.+ yes")
    c.sec_text("Setup Check", r"NAND and cameras: not possible on this start")
    c.sec_text("Setup Check", r"Pico Launcher", present=False)  # no DSpico checks on an R4
    c.status("setup", "PASS", "INFO")


SCENARIOS[-1]["check"] = _check


# FC2 -----------------------------------------------------------------------
@scenario("flash_dslite_supercard", "flash", "dslite", card_r4, basic=True,
          args=["--dldi", "SuperCard (SD Card)", "SCSD", "0x13"],
          desc="A SuperCard in the GBA slot of a DS Lite: the GBA slot can't be tested while DS Medic runs from it")
def _(s):
    s.boot()
    s.simple("slots", "slots", "slots_supercard")
    s.simple("setup", "setup")
    return s.exit()


def _check(c):
    c.exit_ok()
    c.sec_text("Slot-1 / Slot-2", r"GBA slot test: not possible with this card")
    c.sec_text("Slot-1 / Slot-2", r"Use a supported card: a flashcart\s+for the DS game card slot")
    c.sec_text("Slot-1 / Slot-2", r"Title \.+ DSMEDIC TEST", present=False)
    c.sec_text("Setup Check", r"Card \.+ SuperCard \(slot-2\)")
    c.sec_text("Setup Check", r"NAND, cameras \.+ not on a DS / DS Lite")


SCENARIOS[-1]["check"] = _check


# FC3 -----------------------------------------------------------------------
@scenario("flash_dslite_readonly", "flash", "dslite", card_r4, basic=True,
          args=["--dldi", "NEO Flash MK5 (NAND Flash)", "MK5N", "0x21"],
          desc="A card whose driver can only read: the report and the speed test say so instead of failing")
def _(s):
    s.boot()
    s.menu("report").until("msg Report not saved").shot("report_not_saved").press("A")
    s.until("DS Medic")
    s.simple("speed", "speed")
    s.simple("setup", "setup")
    return s.exit()


def _check(c):
    c.exit_ok()
    c.shot_text("report_not_saved", r"Neoflash MK5 \(NEO Flash MK5 \(NAND Flash\)\) can only read")
    c.shot_text("report_not_saved", r"Use a supported card")
    c.file("DSMedic/DSMedic_Report.txt", present=False)
    c.sec_text("Storage Speed", r"Not possible on this card")
    c.sec_text("Setup Check", r"Reports and repairs: not possible on this card")
    c.sec_text("Setup Check", r"built-in flash")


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
# Repair Mode scenarios (they write to copies of the disk images)


def repair_from_menu(s):
    """Main menu -> Repair Mode with no results yet: run the Quick Check, read the intro."""
    s.menu("repair").until("ask Repair Mode").press("A")
    s.until("msg Repair Mode", 200000).press("A")
    return s.until("repair list")


def repair_open(s, index=0):
    """Repair Mode list -> item -> detail -> go ahead."""
    s.until("repair list")
    for _ in range(index):
        s.press("DOWN")
    return s.press("A").until("repair detail").press("A")


def card_repair(s, shot=None, result="Repaired"):
    """A card repair from its detail screen: the one question before it, and the result."""
    s.until("warning").press("A")
    s.until(f"msg {result}", 200000)
    if shot:
        s.shot(shot)
    return s.press("A")


def enter_from_offer(s):
    s.until("msg Repair Mode").shot("repair_intro").press("A")
    return s.until("repair list")


def nand_backup_prep(ctx):
    nand_backup(ctx)


# the tools that write to the NAND are turned on (they are off until the user does that)
SETTINGS_SERVER = SETTINGS_OFF + f"server={SERVER}\r\n"
# the public key of the simulator's pretend server (src/plat/sim/server.c)
SERVER_KEY = "13be4feaeaf204c7fd3358fc9c00721881d174278128227ec674f37f7fe97b6d"
SETTINGS_NAND = SETTINGS_OFF + "nand_tools=on\r\n"
NAND_REPAIR = dict(nand="dsinand_unl.img", writable=True, settings=SETTINGS_NAND)


TWLM_SETTINGS = b"[SRLOADER]\nTHEME = 0\n"  # as card_twl writes it


def check_twlm_settings_kept(c):
    p = os.path.join(c.r.card, "_nds", "TWiLightMenu", "settings.ini")
    c.ok(open(p, "rb").read() == TWLM_SETTINGS, "TWiLight Menu++'s settings.ini is byte for byte as before")
    c.file("DSMedic/twlm_settings.bak", present=False)


def check_twlcfg_fixed(c):
    fi = FatImage(c.r.imgs["nand"], NAND_MAIN)
    a, b = fi.read_file("/shared1/TWLCFG0.dat"), fi.read_file("/shared1/TWLCFG1.dat")
    c.ok(a is not None and a == b and any(b), "TWLCFG1.dat on the NAND image now equals TWLCFG0.dat")
    rc, out = fsck_fat(c.r.imgs["nand"], os.path.join(c.r.dir, "img", "nand.part"), lba=NAND_MAIN)
    c.ok(rc == 0, "fsck.fat finds no problem in the NAND's main partition" + ("" if rc == 0 else f": {out[-300:]}"))


# R1 ------------------------------------------------------------------------
@scenario("twl_repair_nand", "twl", "dsi", card_twl, **NAND_REPAIR, prep=nand_backup_prep,
          desc="Repair Mode: blank TWLCFG1.dat on the NAND. The backups on the card are checked first (one is no good, "
               "the other is). Then one question, with the NOT-responsible warning: it needs L+R+A (A alone does "
               "nothing). The file is rebuilt from its twin and checked again")
def _(s):
    s.boot().quick_check(offer="A")
    enter_from_offer(s).shot("repair_list")
    s.press("A").until("repair detail").shot("repair_detail").press("A")
    s.until("warning strong", 200000).shot("warning_nand").press("A").wait(5).shot("warning_hint")
    s.press("B").until("msg Repair cancelled").press("A")
    repair_open(s)  # the backup is not checked a second time
    s.until("warning strong", 600).press("L+R+A")
    s.until("msg Repaired", 200000).shot("repaired").press("A")
    s.until("repair list").shot("repair_list_after")
    s.repair_tool("log", "repair_tools").until("repairs").shot("repair_log").press("B")
    s.repair_tools_leave().press("B")
    s.until("results").save_report()
    s.press("B")
    return s.exit()


def _check(c):
    c.exit_ok()
    c.sec_text("NAND Health", r"Blank/erased: /shared1/TWLCFG1\.dat", present=False)
    c.sec_text("NAND Health", r"Missing: /sys/TWLFontTable\.dat")  # no twin: advice only, left alone
    c.text(r"^\[Repair Mode\]", "report")
    c.text(r"TWLCFG1\.dat blank: repaired and verified", "report")
    c.card_text("DSMedic/repair_log.txt", r"TWLCFG1\.dat blank: repaired and verified", count=1)
    c.file("DSMedic/undo.jnl")
    check_twlcfg_fixed(c)
    c.shot_text("warning_nand", r"DS Medic is NOT responsible")
    c.shot_text("warning_nand", r"Not tested on a real DSi yet\. This writes 32 sectors of the NAND")
    c.shot_text("warning_nand", r"Checked backup: nand_dsi_backup\.bin")  # not nand.bin, which holds only zeros
    c.shot_text("warning_nand", r"TWiLight Menu\+\+ starts DS Medic at the next power-on.*hold B")
    c.shot_text("warning_hint", r"Hold L and R, then press A")
    # boot protection: TWiLight Menu++ autorun during the repair, then its settings exactly as before
    c.card_text("DSMedic/repair_log.txt", r"Boot protection: TWiLight Menu\+\+ autorun on for sd:/_nds/DSMedic\.nds",
                count=1)
    c.card_text("DSMedic/repair_log.txt", r"Boot protection: TWiLight Menu\+\+'s settings put back", count=1)
    check_twlm_settings_kept(c)
    for n in ["repair_list", "repair_detail", "warning_nand", "warning_hint", "repaired", "repair_list_after",
              "repair_log"]:
        c.screen(n)


SCENARIOS[-1]["check"] = _check


# R1b -----------------------------------------------------------------------
@scenario("twl_repair_nand_powercut", "twl", "dsi", card_twl, **NAND_REPAIR, prep=nand_backup_prep,
          args=["--cut-power", "1"], args2=["--battery", "0x07"],
          desc="Boot protection: the power fails during a NAND repair while TWiLight Menu++'s autorun is on. The "
               "next start undoes the repair, then puts TWiLight's settings back byte for byte. That works with the "
               "switch for the NAND tools off, but the battery is at half: it waits for the charger")
def _(s):
    s.boot().quick_check(offer="A")
    enter_from_offer(s)
    repair_open(s)
    s.until("warning strong", 200000).press("L+R+A")
    return s.wait(2000)  # the power cut ends the run


def _second(s):
    s.until("ask Interrupted repair").shot("interrupted").press("A")
    s.until("ask Battery too low").shot("too_low").press("A")
    s.until("ask Battery too low").add("charger on").press("A")
    s.until("msg Repair undone").press("A")
    s.until("msg Boot protection").shot("settings_back").press("A")
    s.until("DS Medic")
    return s.exit()


def nand_tools_off(ctx):
    p = os.path.join(ctx["card"], "DSMedic", "settings.ini")
    ini = open(p, newline="").read()
    assert "nand_tools=on" in ini
    open(p, "w", newline="").write(ini.replace("nand_tools=on\r\n", ""))


SCENARIOS[-1]["script2"] = _second
SCENARIOS[-1]["between"] = nand_tools_off


def _check(c):
    c.ok(c.r.first is not None and c.r.first.code == 3, "first run ends with the power cut (exit 3, got %s)" %
         (c.r.first.code if c.r.first else None))
    c.exit_ok()
    c.image_unchanged("nand")
    c.card_text("DSMedic/repair_log.txt", r"Interrupted repair undone", count=1)
    c.card_text("DSMedic/repair_log.txt", r"settings put back at start-up", count=1)
    c.shot_text("settings_back", r"back as they were")
    c.shot_text("too_low", r"at 70% or more, or the charger connected\. It is at about 50% now")
    check_twlm_settings_kept(c)


SCENARIOS[-1]["check"] = _check


# R1c -----------------------------------------------------------------------
@scenario("pico_dsi_repair_nand", "pico", "dsi", card_pico, **NAND_REPAIR, prep=nand_backup_prep,
          desc="DSpico build in DSi mode: no TWiLight autorun from a flashcart, so the question says what to do when "
               "the power fails (Unlaunch is installed: hold A+B), then the NAND repair")
def _(s):
    s.boot().quick_check(offer="A")
    enter_from_offer(s)
    repair_open(s)
    s.until("warning strong", 200000).shot("boot_advice").press("L+R+A")
    s.until("msg Repaired", 200000).press("A")
    s.until("repair list").press("B")
    s.until("results").press("B")
    return s.exit()


def _check(c):
    c.exit_ok()
    c.shot_text("boot_advice", r"If the DSi does not start, hold A and B while switching on \(Unlaunch\)")
    c.card_text("DSMedic/repair_log.txt", r"repaired and verified", count=1)
    c.card_text("DSMedic/repair_log.txt", r"Boot protection", count=0)
    check_twlcfg_fixed(c)


SCENARIOS[-1]["check"] = _check


# R2 ------------------------------------------------------------------------
@scenario("twl_repair_nand_backup", "twl", "dsi", card_twl, **NAND_REPAIR,
          desc="NAND repair without a good NAND backup on the card (the one there holds only zeros): DS Medic says why "
               "and makes one first (read back and checked), then repairs. The new backup passes the check")
def _(s):
    s.boot().quick_check(offer="A")
    enter_from_offer(s)
    repair_open(s)
    s.until("ask NAND backup needed", 200000).shot("backup_needed").press("A")
    s.until("msg NAND backup saved", 390000).shot("backup_saved").press("A")
    s.until("warning strong").shot("warning_nand").press("L+R+A")
    s.until("msg Repaired", 200000).press("A")
    s.until("repair list").repair_tool("check").until("Which backup?").shot("which").press("A")
    s.until("msg Good backup", 200000).shot("checked").press("A")
    s.repair_tools_leave().press("B")
    s.until("results").press("B")
    return s.exit()


def _check(c):
    c.exit_ok()
    p = os.path.join(c.r.card, "DSMedic", "nand_backup.bin")
    ok = os.path.exists(p) and os.path.getsize(p) == 0xF000040
    c.ok(ok, "DSMedic/nand_backup.bin is a complete no$gba-style backup (0xF000040 bytes)")
    if ok:
        with open(p, "rb") as f:
            want = nand_backup(dict(c.r.ctx, card=os.path.join(c.r.dir, "img")), "other_tool.bin")
            c.ok(filecmp.cmp(p, want, shallow=False), "it is the same as another tool's backup, byte for byte")
            f.seek(0xF000000)
            c.ok(f.read(16) == b"DSi eMMC CID/CPU", "the backup ends with the no$gba footer")
    sha1 = open(p + ".sha1").read() if os.path.exists(p + ".sha1") else ""
    c.ok(re.fullmatch(r"[0-9A-F]{40} \*nand_backup\.bin\n", sha1) is not None, "its SHA-1 is saved next to it")
    c.shot_text("backup_needed", r"nand\.bin cannot be used:.*It is not from this console, or not a NAND backup")
    c.shot_text("warning_nand", r"Checked backup: nand_backup\.bin")
    # it was made before the repair, so the fault is in it
    c.shot_text("checked", r"exactly as it was made\. The NAND had a fault then: The system file /shared1/TWLCFG1\.dat")
    c.card_text("DSMedic/repair_log.txt", r"NAND backup saved and verified \(240 MB", count=1)
    c.card_text("DSMedic/repair_log.txt", r"NAND backup nand_backup\.bin checked", count=1)
    c.card_text("DSMedic/repair_log.txt", r"repaired and verified", count=1)
    c.sec_text("NAND Health", r"Blank/erased: /shared1/TWLCFG1\.dat", present=False)
    check_twlcfg_fixed(c)
    c.screen("backup_needed")
    c.screen("backup_saved")


SCENARIOS[-1]["check"] = _check


# the files that the test server offers
TOOLS_TEST = os.path.join(HERE, "tools_test.in")
TOOLS_ARGS = ["--tools", "{out}/server"]


def tool_files():
    """The files of the test server, by their name under <data>/tools/."""
    return {
        "godmode9i/GodMode9i.nds": nds_image("GODMODE9I", "GM9I", 0x00, 0x18000),
        "nds-bootstrap/nds-bootstrap-release.nds": nds_image("NDSBOOTSTRAP", "NDSB", 0x02, 0x24000),
        "twlmenu/main.srldr": nds_image("TWLMENUPP", "SRLA", 0x02, 0x30000),
        "unlaunch/UNLAUNCH.DSI": bytes((i * 13 + 5) & 0xFF for i in range(0x9000)),
        "pico/picoLoader7.bin": bytes((i * 3 + 1) & 0xFF for i in range(0x2400)),
        "broken.nds": nds_image("BROKEN", "BRKN", 0x00, 0x10000),
        "cutoff.nds": nds_image("CUTOFF", "CUTF", 0x00, 0x10000),
        "dsitool.nds": nds_image("DSITOOL", "DSIT", 0x03, 0x10000),
    }


def tools_server(ctx):
    """The test server's data folder, set up like a real one: the files in tools/, then
    tools/make_tools_list.py writes tools.txt."""
    data = os.path.join(ctx["out"], "server")
    for rel, blob in tool_files().items():
        put(os.path.join(data, "tools"), rel, blob)
    p = subprocess.run([sys.executable, os.path.join(ROOT, "tools", "make_tools_list.py"), "--data", data,
                        "--template", TOOLS_TEST, "--date", "2026-12-20"], stdout=subprocess.PIPE,
                       stderr=subprocess.PIPE)
    with open(os.path.join(ctx["out"], "make_tools_list.txt"), "wb") as f:
        f.write(p.stdout + p.stderr)


# R2b -----------------------------------------------------------------------
def tools_and_cut_backup(ctx):
    tools_server(ctx)
    os.remove(os.path.join(ctx["card"], "nand.bin"))
    nand_backup(ctx, "DT0123456789ABCDEF/nand.bin", lambda f: f.truncate(200 << 20))


@scenario("twl_nand_tools_switch", "twl", "dsi", card_twl, nand="dsinand_unl.img", writable=True,
          settings=SETTINGS_SERVER, prep=tools_and_cut_backup, args=TOOLS_ARGS + ["--battery", "0x07"],
          desc="What writes to the NAND is hidden until it is turned on: a repair is only advice, and Unlaunch is not in "
               "Install Tools. The switch warns first (A alone does nothing, B leaves it off). Turned on: the battery is at "
               "half, so the charger is needed, and the backup on the card is not complete, so nothing is written")
def _(s):
    s.boot().quick_check().press("B").until("DS Medic")  # no offer: advice only
    enter_from_offer(s.menu("repair")).shot("off_list").press("DOWN").press("A")
    s.until("repair detail").shot("off_detail").press("B")
    s.until("repair list").press("B")
    s.menu("tools").until("ask Install Tools").press("A")
    s.until("Install Tools", 20000).press("RIGHT").shot("off_tools").press("B")
    s.setting("nand").until("nand switch").shot("switch").press("A").wait(5).shot("switch_hint").press("B")
    s.until("Settings").shot("still_off").press("A").until("nand switch").press("L+R+A")
    s.until("Settings").shot("on").press("B")
    s.menu("tools").until("Install Tools").press("LEFT").press("DOWN").press("DOWN").press("DOWN").shot("on_tools")
    s.press("B")
    s.menu("repair").until("repair list").shot("on_list").press("A").until("repair detail").shot("on_detail").press("A")
    s.until("ask Battery too low").shot("too_low").press("A").until("ask Battery too low").add("charger on").press("A")
    s.until("ask NAND backup needed", 20000).shot("backup_needed").press("B")
    s.until("repair list").press("B")
    s.setting("nand").until("Settings").shot("off_again").press("B")  # turning it off needs no question
    return s.exit()


def _check(c):
    c.exit_ok()
    c.image_unchanged("nand")
    c.shot_text("off_list", r"TWLCFG1\.dat blank")
    c.shot_text("off_detail", r"Open System Settings in the DSi's own menu once")
    c.shot_text("off_detail", r"turned off: Settings > Experimental NAND tools")
    c.shot_text("off_detail", r"A: Repair", present=False)
    c.shot_text("off_tools", r"Unlaunch", present=False)
    c.shot_text("off_tools", r"Tools that change the NAND are hidden: Settings > Experimental NAND tools")
    c.shot_text("switch", r"Not tested\s+on real hardware\s+as of December 23, 2026")
    c.shot_text("switch", r"We recommend leaving these tools off")
    c.shot_text("switch_hint", r"Hold L and R, then press A")
    c.shot_text("still_off", r"Experimental NAND tools: OFF")
    c.shot_text("on", r"Experimental NAND tools: ON")
    c.shot_text("on_tools", r"Unlaunch installer")
    c.shot_text("on_detail", r"EXPERIMENTAL")
    c.shot_text("on_detail", r"A: Repair")
    c.shot_text("too_low", r"at 70% or more, or the charger connected\. It is at about 50% now")
    c.shot_text("backup_needed", r"nand\.bin cannot be used: It is not complete: it has 200\.0 MB of 240\.0 MB")
    c.shot_text("backup_needed", r"DT0123", present=False)  # the folder's name is the console's
    c.shot_text("off_again", r"Experimental NAND tools: OFF")
    c.card_text("DSMedic/settings.ini", r"nand_tools", present=False)
    c.file("DSMedic/undo.jnl", present=False)
    for n in ["off_list", "off_detail", "off_tools", "switch", "still_off", "on", "on_tools", "on_list", "too_low",
              "backup_needed"]:
        c.screen(n)


SCENARIOS[-1]["check"] = _check


# R2c -----------------------------------------------------------------------
def many_backups(ctx):
    """One backup for each thing that the check can find."""
    os.remove(os.path.join(ctx["card"], "nand.bin"))
    nand_backup(ctx, "a_good.bin")
    nand_backup(ctx, "b_nand_cut.bin", lambda f: f.truncate(100 << 20))

    def boot_loader(f):
        f.seek(0x1000)
        f.write(b"\0" * 512)

    nand_backup(ctx, "c_boot_nand.bin", boot_loader)

    def zeros(f):
        for i in range(240):
            f.seek(i << 20)
            f.write(b"\0" * (1 << 20))

    nand_backup(ctx, "d_zeros.bin", zeros)


@scenario("twl_nand_backup_check", "twl", "dsi", card_twl, prep=many_backups,
          desc="Repair Mode > More repair tools > Check a NAND backup: a good one, one that is cut off, one with a damaged "
               "boot loader and one that is no backup of this console. It only reads")
def _(s):
    repair_from_menu(s.boot())
    for i, name in enumerate(["good", "boot", "zeros", "cut"]):  # the cut one is listed last: not the right size
        s.repair_tool("check").until("Which backup?")
        for _ in range(i):
            s.press("DOWN")
        s.shot(f"which_{name}").press("A")
        s.until("msg Good backup" if name == "good" else "msg Not a good backup", 200000).shot(name).press("A")
        s.repair_tools_leave()
    s.until("repair list").press("B")
    return s.exit()


def _check(c):
    c.exit_ok()
    c.shot_text("good", r"/a_good\.bin\s+It is an exact copy of this console's NAND as it is now")
    c.shot_text("boot", r"/c_boot_nand\.bin\s+It is damaged\. Its boot loader is not the one on this console")
    c.shot_text("zeros", r"/d_zeros\.bin\s+It is not from this console, or not a NAND backup")
    c.shot_text("cut", r"/b_nand_cut\.bin\s+It is not complete: it has 100\.0 MB of 240\.0 MB")
    c.card_text("DSMedic/repair_log.txt", r"PASS  NAND backup a_good\.bin checked", count=1)
    c.card_text("DSMedic/repair_log.txt", r"WARN  NAND backup \w+\.bin checked", count=3)
    for n in ["good", "boot", "zeros", "cut"]:
        c.screen(n)


SCENARIOS[-1]["check"] = _check


# R2e -----------------------------------------------------------------------
PHOTO_PART = 0x6784D * 512  # the NAND's second partition
PHOTO_NAMES = ["HNI_0001.JPG", "HNI_0002.JPG", "HNI_0003.JPG"]


def photo_fs(img):
    """The photo partition of a decrypted NAND image: where its FAT copies are, and a photo's clusters and bytes."""
    with open(img, "rb") as f:
        f.seek(PHOTO_PART)
        part = f.read(16 << 20)
    res, nfats, root, fatsz = (int.from_bytes(part[a:a + n], "little") for a, n in ((14, 2), (16, 1), (17, 2), (22, 2)))
    fats = [(res + i * fatsz) * 512 for i in range(nfats)]
    data = (res + nfats * fatsz) * 512 + root * 32
    size = part[13] * 512

    def link(c):
        v = int.from_bytes(part[fats[0] + c * 3 // 2:][:2], "little")
        return v >> 4 if c & 1 else v & 0xFFF

    def photo(name):
        e = part.index(name.replace(".", "").encode(), data)
        c, length, chain = int.from_bytes(part[e + 26:e + 28], "little"), int.from_bytes(part[e + 28:e + 32], "little"), []
        while 2 <= c < 0xFF7:
            chain.append(c)
            c = link(c)
        blob = b"".join(part[data + (c - 2) * size:][:size] for c in chain)
        return chain, blob[:length]

    return fats, size, photo


def photos_on_card(ctx):
    put(ctx["card"], "DSMedic/Photos/100NIN02/HNI_0001.JPG", b"another photo with this name")


def photo_tool(s):
    return repair_from_menu(s.boot()).repair_tool("photos", "tools")


@scenario("twl_photos_save", "twl", "dsi", card_twl, prep=photos_on_card,
          desc="More repair tools > Save your photos: the photos of the internal memory are copied to the card and checked; "
               "a file with the same name is kept. Done once more, nothing has to be copied")
def _(s):
    photo_tool(s).until("ask Save your photos").shot("ask").press("A")
    s.until("msg Photos saved", 60000).shot("saved").press("A").until("More repair tools").press("A")
    s.until("ask Save your photos").press("A").until("msg Photos saved", 60000).shot("again").press("A")
    s.repair_tools_leave().until("repair list").press("B")
    return s.exit()


def _check(c):
    c.exit_ok()
    photo = photo_fs(nand_image("dsinand.img"))[2]
    want = {"HNI_0001.JPG": b"another photo with this name", "HNI_0001_2.JPG": photo("HNI_0001.JPG")[1],
            "HNI_0002.JPG": photo("HNI_0002.JPG")[1], "HNI_0003.JPG": photo("HNI_0003.JPG")[1]}
    d = os.path.join(c.r.card, "DSMedic", "Photos", "100NIN02")
    c.ok(sorted(os.listdir(d)) == sorted(want), f"the right files: {sorted(os.listdir(d))}")
    for name, blob in want.items():
        c.ok(len(blob) in (28, 20000) and card_bytes(c, "DSMedic/Photos/100NIN02/" + name) == blob, f"{name} has the right bytes")
    c.shot_text("ask", r"There are 3 photos \(58\.5 KB\) in the DSi's internal memory")
    c.shot_text("saved", r"3 photos are in DSMedic/Photos on the card, and checked\.\s+The photos on the DSi stay")
    c.shot_text("again", r"3 were there already")
    c.card_text("DSMedic/repair_log.txt", r"PASS  Photos: 3 saved to DSMedic/Photos, 0 there already, 0 damaged, of 3$", count=1)
    c.card_text("DSMedic/repair_log.txt", r"PASS  Photos: 0 saved to DSMedic/Photos, 3 there already, 0 damaged, of 3$", count=1)
    for n in ["tools", "ask", "saved", "again"]:
        c.screen(n)


SCENARIOS[-1]["check"] = _check


# R2f -----------------------------------------------------------------------
def damaged_photos(ctx):
    """The first photo ends after its first cluster, the second has no cluster at all; the card has a whole copy of the
    third, which has lost its end, too."""
    fats, _, photo = photo_fs(ctx["nand"])
    put(ctx["card"], "DSMedic/Photos/100NIN02/HNI_0003.JPG", photo("HNI_0003.JPG")[1])
    with open(ctx["nand"], "r+b") as f:
        for name, keep in (("HNI_0001.JPG", 1), ("HNI_0002.JPG", 0), ("HNI_0003.JPG", 1)):
            chain = photo(name)[0]
            assert len(chain) > keep
            if not keep:  # its entry leads nowhere
                f.seek(PHOTO_PART)
                e = f.read(16 << 20).index(name.replace(".", "").encode())
                f.seek(PHOTO_PART + e + 26)
                f.write(b"\xF0\xFF")
                continue
            c = chain[keep - 1]
            for fat in fats:
                f.seek(PHOTO_PART + fat + c * 3 // 2)
                v = int.from_bytes(f.read(2), "little")
                v = v & 0x000F if c & 1 else v & 0xF000  # "free"
                f.seek(-2, 1)
                f.write(v.to_bytes(2, "little"))


@scenario("twl_photos_damaged", "twl", "dsi", card_twl, writable=True, prep=damaged_photos,
          desc="Save your photos from a damaged file system: what can still be read is saved, nothing is made of a photo that "
               "is gone, and an older whole copy on the card counts")
def _(s):
    photo_tool(s).until("ask Save your photos").press("A")
    s.until("msg Photos saved", 60000).shot("saved").press("A")
    s.repair_tools_leave().until("repair list").press("B")
    return s.exit()


def _check(c):
    c.exit_ok()
    c.image_unchanged("nand")
    _, size, photo = photo_fs(nand_image("dsinand.img"))
    d = os.path.join(c.r.card, "DSMedic", "Photos", "100NIN02")
    c.ok(sorted(os.listdir(d)) == ["HNI_0001.JPG", "HNI_0003.JPG"], f"the right files: {sorted(os.listdir(d))}")
    c.ok(card_bytes(c, "DSMedic/Photos/100NIN02/HNI_0001.JPG") == photo("HNI_0001.JPG")[1][:size], "the readable part")
    c.ok(card_bytes(c, "DSMedic/Photos/100NIN02/HNI_0003.JPG") == photo("HNI_0003.JPG")[1], "the whole copy is kept")
    c.shot_text("saved", r"2 photos are in DSMedic/Photos on the card, and checked\. 1 was there already\.")
    c.shot_text("saved", r"2 photos are damaged on the DSi\. DS Medic saved the part that can still be read")


SCENARIOS[-1]["check"] = _check


def no_photos(ctx):
    with open(ctx["nand"], "r+b") as f:
        f.seek(PHOTO_PART)
        at = f.read(16 << 20).index(b"DCIM       ")
        f.seek(PHOTO_PART + at)
        f.write(b"OTHER      ")


def no_photo_partition(ctx):
    with open(ctx["nand"], "r+b") as f:
        f.seek(PHOTO_PART)
        f.write(b"\0" * 512)


for _name, _prep, _more, _text in [
        ("none", no_photos, [], r"There are no photos in the DSi's internal memory"),
        ("unreadable", no_photo_partition, [], r"The part of the internal memory with the photos cannot be read"),
        ("no_room", None, ["--card-free-mb", "1"], r"The photos need 1\.1 MB free on the card, but only 1\.0 MB is free")]:
    @scenario("twl_photos_" + _name, "twl", "dsi", card_twl, writable=True, prep=_prep, args=_more,
              desc="Save your photos: " + {"none": "there are none", "unreadable": "their partition is blank",
                                           "no_room": "the card is full"}[_name])
    def _(s, msg="msg Not enough space" if _name == "no_room" else "msg Save your photos"):
        photo_tool(s).until(msg).shot("no").press("A")
        s.repair_tools_leave().until("repair list").press("B")
        return s.exit()

    def _check(c, text=_text):
        c.exit_ok()
        c.shot_text("no", text)
        c.file("DSMedic/Photos/100NIN02/HNI_0002.JPG", present=False)

    SCENARIOS[-1]["check"] = _check


# R2g -----------------------------------------------------------------------
# name, the card (options of the simulator), headline, text, the line in the card's section
for _name, _more, _headline, _text, _line in [
        ("real", [], "Not a fake card", r"1023 places all over the card kept their data, so it has the 64\.0 MB it says",
         r"\[PASS\] Not a fake card: 1023 places all over it kept their data"),
        ("lost", ["--card-lost-mb", "20"], "This is a fake card",
         r"The card says it has 64\.0 MB, but it holds about 19\.9 MB\. What is saved above that is lost",
         r"\[FAIL\] Fake card: it holds about 19\.9 MB, not 64\.0 MB"),
        ("repeats", ["--card-repeat-mb", "32"], "This is a fake card", r"but it holds about 32\.0 MB",
         r"\[FAIL\] Fake card: it holds about 32\.0 MB, not 64\.0 MB"),
        ("worn", ["--fail-write", "1:100000"], "The card is failing", r"The card keeps nothing that is written to it\. It is worn out",
         r"\[FAIL\] The card keeps nothing that is written to it")]:
    @scenario("twl_fake_card_" + _name, "twl", "dsi", card_twl, writable=True, args=_more,
              desc="Memory Card > Fake card test on " + {
                  "real": "a real card", "lost": "a fake card that loses what is written above 20 MB",
                  "repeats": "a fake card that starts again from the beginning after 32 MB",
                  "worn": "a card that takes no more writes"}[_name] + ". The card is the same afterwards")
    def _(s, headline=_headline):
        s.boot().menu("fakecard").until("ask Fake card test").shot("ask").press("A")
        s.until("msg " + headline, 60000).shot("result").press("A")
        s.menu("storage").view_back("storage", "card", 60000)
        s.quick_check().save_report().press("B")
        return s.exit()

    def _check(c, text=_text, line=_line):
        c.exit_ok()
        c.image_unchanged("sd")
        c.shot_text("result", text)
        c.sec_text("Storage / SD Card", line)

    SCENARIOS[-1]["check"] = _check


@scenario("twl_fake_card_stopped", "twl", "dsi", card_twl, writable=True, args=["--io-us", "2000"],
          desc="The fake card test, stopped with B while it writes: it puts everything back and has no result")
def _(s):
    s.boot().menu("fakecard").until("ask Fake card test").press("A").until("work").press("B")
    s.until("msg Fake card test", 60000).shot("stopped").press("A")
    return s.exit()


def _check(c):
    c.exit_ok()
    c.image_unchanged("sd")
    c.shot_text("stopped", r"Stopped\. Everything on the card is as it was before\.")


SCENARIOS[-1]["check"] = _check


# R2h -----------------------------------------------------------------------
SETTINGS_GAMECARD = SETTINGS_OFF + "unlocked_features=on\r\nunlocked=gamecard\r\n"

for _name, _slot, _headline, _text, _line in [
        ("clean", "0", "The card reads fine", r"MEDIC TEST \(ADME\)\s+Its title page was read 96 times, and every read was right",
         r"\[PASS\] Game card test: all 96 reads were right"),
        ("dirty", "9", "Dirty contacts", r"MEDIC TEST \(ADME\)\s+10 of 96 reads were wrong\. Take the card out and clean",
         r"\[WARN\] Game card test: 10 of 96 reads were wrong"),
        ("dead", "silent", "The card cannot be read", r"Nothing came back from the card\.\s+Take the card out and clean",
         r"\[WARN\] Game card test: the card could not be read\s+Nothing came back from it")]:
    @scenario("twl_gamecard_" + _name, "twl", "dsi", card_twl, args=["--slot1", _slot], settings=SETTINGS_GAMECARD,
              desc="All Tests > System > Game Card Test (beta) with a " + {
                  "clean": "clean card", "dirty": "card that is read wrong now and then", "dead": "card that does not answer"}[_name])
    def _(s, headline=_headline):
        s.boot().menu("gamecard").until("ask Game Card Test").shot("ask").press("A")
        s.until("msg " + headline, 60000).shot("result").press("A").until("ask Game Card Test").press("B")
        s.quick_check().save_report().press("B")
        return s.exit()

    def _check(c, text=_text, line=_line):
        c.exit_ok()
        c.shot_text("result", text)
        c.sec_text("Slot-1 / Slot-2", line)
        c.ok("MEDIC TEST" not in c.r.sections, "the game's name is not in the report")

    SCENARIOS[-1]["check"] = _check


for _name, _slot, _msg, _text in [
        ("empty", "empty", "msg Game Card Test", r"There is no game card in the slot"),
        ("locked", "locked", "msg Game Card Test", r"The program that started DS Medic does not let it use the game card slot")]:
    @scenario("twl_gamecard_" + _name, "twl", "dsi", card_twl, args=["--slot1", _slot], settings=SETTINGS_GAMECARD,
              desc="Game Card Test (beta) with " + {"empty": "an empty slot", "locked": "a slot that the loader keeps to itself"}[_name])
    def _(s, locked=_name == "locked", msg=_msg):
        s.boot().menu("gamecard")
        if not locked:
            s.until("ask Game Card Test").press("A")
        s.until(msg).shot("no").press("A")
        if not locked:
            s.until("ask Game Card Test").press("B")
        return s.exit()

    def _check(c, text=_text):
        c.exit_ok()
        c.shot_text("no", text)

    SCENARIOS[-1]["check"] = _check


# R2d -----------------------------------------------------------------------
@scenario("twl_repair_power_button", "twl", "dsi", card_twl, **NAND_REPAIR, prep=nand_backup_prep,
          args=["--power-at", "3"], args2=[],
          desc="The POWER button is pressed while a NAND repair writes: DS Medic finishes writing, checks the result, "
               "puts TWiLight Menu++'s settings back and writes its log before it ends. Nothing has to be undone at the "
               "next start")
def _(s):
    s.boot().quick_check(offer="A")
    enter_from_offer(s)
    repair_open(s)
    s.until("warning strong", 200000).press("L+R+A")
    return s.wait(2000)  # DS Medic ends by itself


def _second(s):
    return s.boot().exit()


def _check(c):
    first = c.r.first
    c.ok(first.code == 0 and first.head.get("why") == "power", f"the first run ends by the button ({first.code}, "
                                                              f"{first.head.get('why')})")
    c.ok("POWER button: waits" in open(os.path.join(first.dir, "faults.txt")).read(), "it was pressed while writing")
    c.exit_ok()
    c.card_text("DSMedic/repair_log.txt", r"TWLCFG1\.dat blank: repaired and verified", count=1)
    c.card_text("DSMedic/repair_log.txt", r"Boot protection: TWiLight Menu\+\+'s settings put back$", count=1)
    c.card_text("DSMedic/repair_log.txt", r"Interrupted", count=0)
    check_twlm_settings_kept(c)
    check_twlcfg_fixed(c)


SCENARIOS[-1]["script2"] = _second
SCENARIOS[-1]["check"] = _check


# R3 ------------------------------------------------------------------------
@scenario("twl_repair_card", "twl", "dsi", card_twl, writable=True,
          prep=lambda ctx: card_faults(ctx, ["lost", "fatdiff", "dirty", "fsinfo", "backup"]),
          desc="SD card with five file system faults (FAT copies differ, not safely removed, FSInfo damaged, "
               "backup boot sector differs, lost clusters): thorough Full Report, then all five repairs; fsck.fat "
               "agrees afterwards")
def _(s):
    s.boot().menu("report").until("ask Generate Full Report").press("A")
    s.until("msg Report saved", 400000).press("A")
    s.until("ask Problems found").shot("offer").press("A")
    enter_from_offer(s).shot("card_list")
    for name in ["fatsync", "dirty", "fsinfo", "backupboot", "lost"]:
        s.until("repair list").press("A").until("repair detail").shot(f"card_{name}").press("A")
        card_repair(s, shot=f"card_{name}_done")
    s.until("repair list").shot("card_list_after").press("B")
    s.until("results").shot("results_after").save_report(exists="A")
    s.press("B")
    return s.exit()


def _check(c):
    c.exit_ok()
    for t in [r"FAT copies differ", r"not safely removed", r"FSInfo sector damaged", r"Backup boot sector differs",
              r"lost cluster"]:
        c.sec_text("Storage / SD Card", t, present=False)
    c.status("storage", "PASS", "WARN", min_score=90)  # the one warning left: a FAT32 volume this small
    c.sec_text("Repair Mode", r"SD card: lost clusters: repaired and verified")
    c.card_text("DSMedic/repair_log.txt", r"repaired and verified", count=5)
    c.text(r"^\[Repair Mode\]", "report")
    c.fsck("sd")
    for n in ["offer", "card_list", "card_fatsync", "card_dirty_done", "card_lost_done", "card_list_after"]:
        c.screen(n)


SCENARIOS[-1]["check"] = _check


def dirty_card(ctx):
    card_faults(ctx, ["dirty"])


# R4 ------------------------------------------------------------------------
@scenario("twl_repair_card_retry", "twl", "dsi", card_twl, writable=True, prep=dirty_card, args=["--fail-write", "2:2"],
          desc="A card write fails twice (so the retry fails too): the first sector is put back, the user is told, "
               "and the repair works when tried again")
def _(s):
    s.boot().quick_check(offer="A")
    enter_from_offer(s)
    repair_open(s)
    card_repair(s, shot="put_back", result="Failed - put back")
    repair_open(s)
    card_repair(s, shot="repaired")
    s.until("repair list").press("B")
    s.until("results").press("B")
    return s.exit()


def _check(c):
    c.exit_ok()
    c.card_text("DSMedic/repair_log.txt", r"write failed .*everything put back", count=1)
    c.card_text("DSMedic/repair_log.txt", r"repaired and verified", count=1)
    c.sec_text("Storage / SD Card", r"not safely removed", present=False)
    c.fsck("sd")
    c.screen("put_back")


SCENARIOS[-1]["check"] = _check


# R5 ------------------------------------------------------------------------
@scenario("twl_repair_card_corrupt", "twl", "dsi", card_twl, writable=True, prep=dirty_card,
          args=["--corrupt-write", "2:2"],
          desc="A card write stores wrong data twice: the read-back catches it and the card is put back exactly "
               "as it was, byte for byte")
def _(s):
    s.boot().quick_check(offer="A")
    enter_from_offer(s)
    repair_open(s)
    card_repair(s, shot="put_back", result="Failed - put back")
    s.until("repair list").press("B")
    s.until("results").press("B")
    return s.exit()


def _check(c):
    c.exit_ok()
    c.image_unchanged("sd")
    c.card_text("DSMedic/repair_log.txt", r"everything put back", count=1)
    c.sec_text("Storage / SD Card", r"not safely removed")


SCENARIOS[-1]["check"] = _check


# R6 ------------------------------------------------------------------------
@scenario("twl_repair_card_damaged", "twl", "dsi", card_twl, writable=True, prep=dirty_card,
          args=["--fail-write", "2", "--fail-restore"], args2=[],
          desc="The card stops taking writes in the middle of a repair, so even the rollback fails: the user is "
               "warned, a retry fails too, and the next start of DS Medic puts everything back")
def _(s):
    s.boot().quick_check(offer="A")
    enter_from_offer(s)
    repair_open(s)
    card_repair(s, shot="repair_failed", result="Repair failed")
    s.until("ask Repair failed").shot("retry").press("A")
    s.until("ask Repair failed").press("B")
    s.until("repair list").press("B")
    s.until("results").press("B")
    return s.exit()


def _second(s):
    s.until("ask Interrupted repair").shot("interrupted").press("A")
    s.until("msg Repair undone").shot("undone").press("A")
    s.until("DS Medic")
    return s.exit()


def _check(c):
    c.ok(c.r.first is not None and c.r.first.code == 0, "first run exits normally")
    c.exit_ok()
    c.image_unchanged("sd")
    c.card_text("DSMedic/repair_log.txt", r"rollback was incomplete", count=1)
    c.card_text("DSMedic/repair_log.txt", r"Interrupted repair undone", count=1)
    c.screen("interrupted")
    c.screen("undone")


SCENARIOS[-1]["check"] = _check
SCENARIOS[-1]["script2"] = _second


# R7 ------------------------------------------------------------------------
@scenario("twl_repair_card_powercut", "twl", "dsi", card_twl, writable=True, prep=dirty_card,
          args=["--cut-power", "2"], args2=[],
          desc="The power fails half-way through writing a sector: at the next start DS Medic puts the card back "
               "exactly as it was")
def _(s):
    s.boot().quick_check(offer="A")
    enter_from_offer(s)
    repair_open(s)
    s.until("warning").press("A")
    return s.wait(2000)  # the power cut ends the run


def _check(c):
    c.ok(c.r.first is not None and c.r.first.code == 3, "first run ends with the power cut (exit 3, got %s)" %
         (c.r.first.code if c.r.first else None))
    c.exit_ok()
    c.image_unchanged("sd")
    c.card_text("DSMedic/repair_log.txt", r"Interrupted repair undone \(.*\): \d+ sectors? put back and verified", count=1)
    c.screen("interrupted")


SCENARIOS[-1]["check"] = _check
SCENARIOS[-1]["script2"] = _second


# R8 ------------------------------------------------------------------------
@scenario("twl_repair_card_postcheck", "twl", "dsi", card_twl, writable=True, prep=dirty_card,
          args=["--fault", "post-check"],
          desc="The check after a repair fails: the repair is undone at once and the card is exactly as before")
def _(s):
    s.boot().quick_check(offer="A")
    enter_from_offer(s)
    repair_open(s)
    card_repair(s, shot="undone", result="Repair undone")
    s.until("repair list").press("B")
    s.until("results").press("B")
    return s.exit()


def _check(c):
    c.exit_ok()
    c.image_unchanged("sd")
    c.card_text("DSMedic/repair_log.txt", r"check after the repair failed .*everything put back", count=1)
    c.screen("undone")


SCENARIOS[-1]["check"] = _check


# R9 ------------------------------------------------------------------------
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


def _check(c):
    c.exit_ok()
    c.status("clock", "PASS", "INFO")
    c.card_text("DSMedic/repair_log.txt", r"clock set to \d{4}-\d\d-\d\d 14:00 and checked", count=1)
    c.screen("clock_editor")
    c.screen("clock_set")


SCENARIOS[-1]["check"] = _check


# R10 -----------------------------------------------------------------------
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


def _check(c):
    c.exit_ok()
    c.card_text("DSMedic/repair_log.txt", r"setting the clock failed .*old settings put back", count=1)
    c.screen("clock_put_back")


SCENARIOS[-1]["check"] = _check


# R11 -----------------------------------------------------------------------
@scenario("pico_dslite_repair_firmware", "pico", "dslite", card_pico, basic=True, args=["--fw-bad-copy"],
          desc="A DS Lite with one damaged copy of its settings in the firmware: L+R+A warning, firmware backup on the "
               "card, the copy is rebuilt from the good one and both read back intact")
def _(s):
    s.boot().quick_check(offer="A")
    enter_from_offer(s)
    repair_open(s)
    s.until("warning strong").shot("warning_fw").press("L+R+A")
    s.until("msg Repaired", 200000).shot("fw_repaired").press("A")
    s.until("repair list").press("B")
    s.until("results").press("B")
    return s.exit()


def _check(c):
    c.exit_ok()
    c.sec_text("Firmware & Settings", r"One settings copy is damaged", present=False)
    c.status("firmware", "PASS", "INFO", "WARN")
    c.file("DSMedic/firmware_backup.bin")
    c.card_text("DSMedic/repair_log.txt", r"settings copy . rebuilt from copy . and verified", count=1)
    c.screen("warning_fw")


SCENARIOS[-1]["check"] = _check


# R12 -----------------------------------------------------------------------
@scenario("flash_dslite_repair_firmware_fail", "flash", "dslite", card_r4, basic=True, args=["--fw-bad-copy", "--fw-write-fail"],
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


def _check(c):
    c.exit_ok()
    c.status("firmware", "WARN") # the console still has a good copy
    c.sec_text("Firmware & Settings", r"One settings copy is damaged")
    c.card_text("DSMedic/repair_log.txt", r"write failed .*old data put back", count=1)
    c.screen("fw_put_back")


SCENARIOS[-1]["check"] = _check


@scenario("twl_firmware_copies_tip", "twl", "dsi", card_twl, args=["--fw-bad-copies", "--fw-chip", "20580C"],
          desc="A newer DSi (4 KB firmware chip) with both copies of the settings for DS games damaged: a warning, and "
               "advice instead of a repair, because the DSi writes them anew itself")
def _(s):
    s.boot().quick_check().press("B")
    s.menu("repair").until("msg Repair Mode").press("A")
    s.until("repair list").shot("list").press("A")
    s.until("repair detail").shot("tip").press("A") # A only goes back: there is nothing to start
    s.until("repair list").press("B")
    return s.exit()


def _check(c):
    c.exit_ok()
    c.status("firmware", "WARN")
    c.sec_text("Firmware & Settings", r"Both user settings copies are corrupt")
    c.sec_text("Firmware & Settings", r"one copy at each start")
    c.sec_text("Firmware & Settings", r"Capacity \.+ 4 KB")
    c.shot_text("quick_results", r"Rewrite the user settings")
    c.shot_text("tip", r"DSi's own menu twice")
    c.shot_text("tip", r"EXPERIMENTAL|A: Repair", present=False)


SCENARIOS[-1]["check"] = _check


@scenario("twl_3ds_firmware_tip", "twl", "3ds", card_twl, args=["--fw-bad-copy"],
          desc="A 3DS with a damaged copy of the settings for DS games: the advice names the 3DS's own settings")
def _(s):
    s.boot().quick_check().press("B")
    s.menu("repair").until("msg Repair Mode").press("A")
    s.until("repair list").press("A").until("repair detail").shot("tip").press("B")
    s.until("repair list").press("B")
    return s.exit()


def _check(c):
    c.exit_ok()
    c.status("firmware", "WARN")
    c.sec_text("Firmware & Settings", r"they use the good copy")
    c.sec_text("Firmware & Settings", r"A DSi writes", present=False)
    c.shot_text("tip", r"Nintendo DS Profile")


SCENARIOS[-1]["check"] = _check


# R13 -----------------------------------------------------------------------
@scenario("twl_repair_pixels", "twl", "dsi", card_twl,
          desc="Stuck pixels reported in the display test: Repair Mode offers the Stuck Pixel Fixer (warning, "
               "settings, square placed over the pixel, flashing, stopped early with B)")
def _(s):
    s.boot().display(answers=("A", "B", "B", "B"))
    s.menu("repair")
    enter_from_offer(s).shot("pixel_list")
    repair_open(s)
    s.until("pixel warning").shot("pixel_warning").press("A")
    s.until("pixel settings").press("DOWN").press("RIGHT").until("pixel settings").shot("pixel_settings").press("A")
    s.until("pixel place").press("RIGHT").press("RIGHT").press("X").wait(20).shot("pixel_place").press("A")
    s.until("pixel run").wait(30).shot("pixel_run").wait(120).press("B")
    s.until("ask Stuck Pixel Fixer").shot("pixel_ask").press("A")
    s.until("msg Pixel recovered").press("A")
    s.until("repair list").shot("pixel_done").press("B")
    return s.exit()


def _check(c):
    c.exit_ok()
    c.card_text("DSMedic/repair_log.txt", r"Stuck Pixel Fixer: Top screen, small square .*recovered", count=1)
    for n in ["pixel_list", "pixel_warning", "pixel_settings", "pixel_place", "pixel_run", "pixel_ask", "pixel_done"]:
        c.screen(n)
    c.shot_text("pixel_place", r"Move the frame on the top screen over the stuck pixel")


SCENARIOS[-1]["check"] = _check


# R14 -----------------------------------------------------------------------
@scenario("pico_dslite_repair", "pico", "dslite", card_pico, basic=True,
          desc="Repair Mode on a DS Lite before any check: it offers to run the checks first, then lists what "
               "applies (no NAND on a DS Lite)")
def _(s):
    s.boot().menu("repair")
    s.until("ask Repair Mode").shot("run_checks_first").press("A")
    s.until("msg Repair Mode", 200000).press("A")
    s.until("repair list").shot("dslite_list").press("B")
    return s.exit()


def _check(c):
    c.exit_ok()
    c.status("firmware", "PASS", "INFO", "WARN")
    c.not_ran("nand")
    c.screen("run_checks_first")
    c.screen("dslite_list")


SCENARIOS[-1]["check"] = _check


# ---------------------------------------------------------------------------
# diagnostics: the question at the first start, "Upload info?", the button
# below the main menu, the server's answers and the reports waiting on the card


def uploads(run_dir):
    """Requests the simulated server received: [(head, body)], in order (a sealed one opened: "<op>\\n<body>")."""
    out = []
    names = [n for n in os.listdir(run_dir) if re.match(r"net_\d+\.txt$", n)] if os.path.isdir(run_dir) else []
    for name in sorted(names, key=lambda n: int(re.findall(r"\d+", n)[0])):
        raw = open(os.path.join(run_dir, name), "rb").read()
        head, _, body = raw.partition(b"\r\n\r\n")
        out.append((head.decode(errors="replace"), body))
    return out


def sealed(c, run=None, want=None):
    """Requests to the built-in server: [(op, body)], in order. Checks that each was encrypted, and says
    nothing to others on the network. want: the ops, in order. A plain GET of a file is "GET <path>"."""
    run_dir = (run or c.r).dir
    out = []
    for i, (head, body) in enumerate(uploads(run_dir)):
        line = head.split("\r\n", 1)[0]
        if line.startswith("GET "):
            c.ok(re.fullmatch(r"GET /(tools|update)/[\w.+/-]+ HTTP/1\.1", line) is not None,
                 f"request {i + 1}: only files come unencrypted ({line})")
            out.append((line[:-len(" HTTP/1.1")], b""))
            continue
        p = os.path.join(run_dir, f"net_{i + 1}.bin")
        raw = open(p, "rb").read() if os.path.exists(p) else b""
        op, _, text = body.partition(b"\n")
        c.ok(line == "POST /box HTTP/1.1" and "Content-Type: application/octet-stream" in head and
             f"\r\nContent-Length: {len(raw)}\r\n" in head + "\r\n", f"request {i + 1}: POST /box, {len(raw)} bytes")
        c.ok(raw[:4] == b"DSM1" and len(raw) == 52 + len(body), f"request {i + 1}: sealed")
        # every 6 bytes in a row of what is sent, and what identifies the console
        shown = [body[k:k + 6] for k in range(0, len(body) - 5) if body[k:k + 6] in raw]
        c.ok(not shown and op not in raw, f"request {i + 1}: nothing of it can be read on the network ({shown[:3]})")
        rest = re.sub(r"\r\n(User-Agent|Host): [^\r]*", "", head)
        leaks = [p for p in DIAG_PRIVATE + [r"TW\d{10}", r"Cookie", r"device", re.escape(op.decode())]
                 if re.search(p, rest, re.I)]
        c.ok(not leaks, f"request {i + 1}: the head says nothing about it ({leaks})")
        out.append((op.decode(errors="replace"), text))
    if want is not None:
        got = [o for o, _ in out]
        c.ok(got == want, f"requests {got} == {want}")
    return out


def outbox_of(c):
    p = os.path.join(c.r.card, "DSMedic", "outbox")
    return sorted(os.listdir(p)) if os.path.isdir(p) else []


def settings_of(c):
    p = os.path.join(c.r.card, "DSMedic", "settings.ini")
    return open(p, encoding="utf-8", errors="replace").read() if os.path.exists(p) else ""


DIAG_PRIVATE = PRIVATE + [r"192\.168\.1\.1\b", r"OldRouter", r"(?<!DS )Medic", r"Neighbour5G", r"CoffeeShop"]


def check_payload(c, body, what, serial=None, mode="DSi", sysver=None, trigger=None):
    """The report is JSON with the expected device facts and nothing private in it."""
    try:
        j = json.loads(body)
    except Exception as e:  # not JSON
        return c.ok(False, f"{what}: valid JSON ({e})")
    c.ok(j.get("schema") == "dsmedic-diag/1", f"{what}: schema dsmedic-diag/1")
    dev = j.get("device") or {}
    c.ok(dev.get("serial") == serial, f"{what}: device.serial = {serial} (got {dev.get('serial')})")
    c.ok(dev.get("mode") == mode, f"{what}: device.mode = {mode} (got {dev.get('mode')})")
    if sysver is not None:
        c.ok(dev.get("system_version") == sysver,
             f"{what}: device.system_version = {sysver} (got {dev.get('system_version')})")
    c.ok(re.fullmatch(r"[0-9A-F]{4}(-[0-9A-F]{4}){3}", dev.get("id") or "") is not None,
         f"{what}: random device ID ({dev.get('id')})")
    if trigger:
        got = (j.get("upload") or {}).get("trigger")
        c.ok(got == trigger, f"{what}: upload.trigger = {trigger} (got {got})")
    # nothing private: the console's own serial number is the one identifier sent
    rest = dict(j, device={k: v for k, v in dev.items() if k != "serial"})
    text = json.dumps(rest, ensure_ascii=False)
    for p in DIAG_PRIVATE:
        m = re.search(p, text)
        c.ok(m is None, f"{what}: holds no /{p}/" + (f" (found '{text[max(0, m.start() - 30):m.end() + 30]}')"
                                                     if m else ""))
    return j


def check_post(c, head, body, host="diag.example", path="/dsmedic/upload"):
    c.ok(head.startswith(f"POST {path} HTTP/1.1\r\n"), f"request is POST {path} (got {head.splitlines()[0]})")
    c.ok(f"\r\nHost: {host}\r\n" in head + "\r\n", f"Host: {host}")
    c.ok("Content-Type: application/json" in head, "Content-Type: application/json")
    m = re.search(r"Content-Length: (\d+)", head)
    c.ok(m and int(m.group(1)) == len(body), f"Content-Length matches the body ({len(body)} bytes)")
    c.ok("User-Agent: DSMedic/" in head, "User-Agent names DS Medic")


def decode_qr(c, name):
    """Reads the QR code in a screenshot with zxing-cpp when it is installed."""
    try:
        import zxingcpp
        from PIL import Image
    except ImportError:
        return None
    shots = [n for n in c.r.screens if re.search(r"^\d+_" + re.escape(name) + r"\.png$", n)]
    if not shots:
        return ""
    img = Image.open(os.path.join(c.r.dir, shots[0])).convert("L")
    res = zxingcpp.read_barcodes(img)
    return res[0].text if res else ""


def diag_settings(s, item):
    """Main menu -> Settings -> Diagnostics -> its item (0 on or off, 1 ask after tests, 2 where your data
    goes, 3 view data, 4 delete my data)."""
    s.setting("diag").until("Diagnostics")
    for _ in range(item):
        s.press("DOWN")
    return s.press("A")


# D1 ------------------------------------------------------------------------
@scenario("twl_diag_first_start", "twl", "dsi", card_twl, settings=None,
          desc="First start: the diagnostics question (OK), \"Upload info?\" after a test with no server set "
               "(the report waits on the card), the button below the menu, View data and the QR code")
def _(s):
    s.consent("A").until("DS Medic").shot("main_menu_button")
    s.simple("firmware", "firmware").upload_prompt("A", "upload_prompt")
    s.until("msg Not sent").shot("report_saved_no_server").press("A")
    s.diag_button().until("ask Send Diagnostics").shot("send_confirm").press("Y")
    s.until("data").shot("view_data").press("DOWN", 40).shot("view_data_2").press("B")
    s.until("ask Send Diagnostics").press("X").until("qr").shot("qr_code").press("B")
    s.until("ask Send Diagnostics").press("B")
    return s.exit()


def _check(c):
    c.exit_ok()
    st = settings_of(c)
    c.ok("diagnostics=on" in st, "settings.ini: diagnostics=on")
    c.ok(re.search(r"device_secret=[0-9a-f]{32}", st), "settings.ini: a random device secret")
    c.file("DSMedic/outbox/report_00001.json")
    c.card_text("DSMedic/diag_log.txt", r"report_00001\.json not sent: This copy of DS Medic has no server built in")
    c.shot_text("consent", r"No server to use: kept on the card")
    c.shot_text("consent", r"Nothing is sent until you say so")
    c.shot_text("report_saved_no_server", r"The report is saved on the card: DSMedic/outbox/report_00001\.json")
    c.shot_text("send_confirm", r"the report will be saved on the card")
    body = open(os.path.join(c.r.card, "DSMedic", "outbox", "report_00001.json"), "rb").read() \
        if os.path.exists(os.path.join(c.r.card, "DSMedic", "outbox", "report_00001.json")) else b"{}"
    j = check_payload(c, body, "queued report", serial="TW1234567890", sysver="1.4.5U",
                      trigger="after-test:firmware")
    if isinstance(j, dict):
        ids = [r.get("id") for r in j.get("results", [])]
        c.ok(ids == ["firmware"], f"queued report holds the firmware results only (got {ids})")
    c.ok(not uploads(c.r.dir), "nothing was sent (no server set)")
    for n in ["consent", "main_menu_button", "upload_prompt", "report_saved_no_server", "send_confirm", "view_data",
              "qr_code"]:
        c.screen(n)
    text = decode_qr(c, "qr_code")
    if text is not None:
        c.ok(text.startswith("DS Medic ") and "Serial TW1234567890" in text and "1.4.5U" in text,
             f"the QR code reads back as the summary ({text[:60]!r})")
        c.ok(not re.search(r"HomeNet|00:09:BF|192\.168", text), "the QR summary holds nothing private")


SCENARIOS[-1]["check"] = _check


# D2 ------------------------------------------------------------------------
@scenario("twl_diag_upload", "twl", "dsi", card_twl,
          settings=f"diagnostics=on\r\nask_after_tests=on\r\nserver={SERVER}\r\n",
          desc="Diagnostics on with a server: Quick Check, \"Upload info?\" -> Upload, then Send Device "
               "Diagnostics Info from the menu; checks the requests and the privacy of the data")
def _(s):
    s.boot().quick_check()
    s.press("B").upload_prompt("A")
    s.until("msg Diagnostics sent", 20000).shot("sent").press("A")
    s.menu("diag").until("ask Send Diagnostics").shot("send_confirm").press("A")
    s.until("msg Diagnostics sent", 20000).press("A")
    return s.exit()


def _check(c):
    c.exit_ok()
    req = uploads(c.r.dir)
    c.ok(len(req) == 2, f"two reports sent (got {len(req)})")
    devids = set()
    for i, (head, body) in enumerate(req[:2]):
        check_post(c, head, body)
        j = check_payload(c, body, f"report {i + 1}", serial="TW1234567890", sysver="1.4.5U",
                          trigger="after-test:quick" if i == 0 else "menu")
        if isinstance(j, dict):
            devids.add((j.get("device") or {}).get("id"))
            ids = {r.get("id") for r in j.get("results", [])}
            c.ok({"nand", "firmware", "storage", "power", "clock", "memory"} <= ids,
                 f"report {i + 1} holds the Quick Check results ({sorted(ids)})")
            c.ok(isinstance((j.get("overall") or {}).get("score"), int), f"report {i + 1} has the health score")
    c.ok(len(devids) == 1, "the same device ID in both reports")
    st = settings_of(c)
    c.ok("uploads=2" in st, "settings.ini counts 2 uploads")
    c.ok(not os.listdir(os.path.join(c.r.card, "DSMedic", "outbox")) if os.path.isdir(
        os.path.join(c.r.card, "DSMedic", "outbox")) else True, "no report left waiting")
    c.file("DSMedic/diagnostics_last.json")
    c.card_text("DSMedic/diag_log.txt", r"upload ID SIM-0001")
    c.shot_text("sent", r"Upload ID: SIM-0001")
    c.shot_text("send_confirm", r"go to your own server \(diag\.example\) over your saved Wi-Fi")


SCENARIOS[-1]["check"] = _check


# D2b -----------------------------------------------------------------------
@scenario("twl_diag_ids_shown", "twl", "dsi", card_twl,
          settings=f"diagnostics=on\r\nask_after_tests=off\r\nserver={SERVER}\r\n",
          desc="Privacy mode off, a Wi-Fi scan, the network test and every System Info page, then a report is sent: "
               "the screen shows names and addresses, the report holds none")
def _(s):
    s.boot().menu("settings").until("Settings").press("A").until("Settings").press("B")   # privacy mode off
    s.simple("nand", "nand").simple("storage", "storage").simple("firmware", "firmware")
    s.wifi_scan()
    s.network()
    s.sysinfo()
    s.menu("diag").until("ask Send Diagnostics").press("A")
    s.until("msg Diagnostics sent", 20000).press("A")
    return s.exit()


def _check(c):
    c.exit_ok()
    c.shot_text("wifi_report", r"HomeNet .* Neighbour5G")
    c.shot_text("network_report", r"Connected to HomeNet .* 192\.168\.1\.50 .* 192\.168\.1\.1")
    req = uploads(c.r.dir)
    c.ok(len(req) == 1, f"one report sent (got {len(req)})")
    for head, body in req[:1]:
        check_post(c, head, body)
        j = check_payload(c, body, "report", serial="TW1234567890", sysver="1.4.5U", trigger="menu")
        text = body.decode("utf-8", "replace")
        for name in ("HomeNet-Guest", "PrinterSetup"):
            c.ok(name not in text, f"report: holds no {name}")
        ids = {r.get("id") for r in j.get("results", [])} if isinstance(j, dict) else set()
        c.ok({"wifi", "net"} <= ids or {"wifi", "network"} <= ids, f"report holds the Wi-Fi results ({sorted(ids)})")


SCENARIOS[-1]["check"] = _check


# D3 ------------------------------------------------------------------------
@scenario("twl_diag_server_down", "twl", "dsi", card_twl,
          settings=f"diagnostics=on\r\nask_after_tests=on\r\nserver={SERVER}\r\n", args=["--server-fail"],
          args2=[], desc="The server does not answer: the report waits on the card; at the next start it is "
                         "sent together with the new one")
def _(s):
    s.boot().simple("clock", "clock").upload_prompt("A")
    s.until("msg Not sent", 20000).shot("not_sent").press("A")
    return s.exit()


def _second(s):
    s.boot().simple("firmware", "firmware").upload_prompt("A")
    s.until("msg Diagnostics sent", 20000).shot("sent_both").press("A")
    return s.exit()


SCENARIOS[-1]["script2"] = _second


def _check(c):
    c.exit_ok()
    first = uploads(c.r.first.dir) if c.r.first else []
    c.ok(len(first) == 1, f"first start: one attempt (got {len(first)})")
    c.ok(c.r.first and "not sent: The DS Medic server did not answer" in open(
        os.path.join(c.r.card, "DSMedic", "diag_log.txt")).read(), "the log says the server did not answer")
    req = uploads(c.r.dir)
    c.ok(len(req) == 2, f"second start: the waiting report and the new one sent (got {len(req)})")
    trig = [(json.loads(b).get("upload") or {}).get("trigger") for _, b in req if b.startswith(b"{")]
    c.ok(trig == ["after-test:clock", "after-test:firmware"], f"oldest first (got {trig})")
    c.ok(not os.listdir(os.path.join(c.r.card, "DSMedic", "outbox")), "no report left waiting")
    c.screen("sent_both")
    c.ok(any("not_sent" in n for n in c.r.first.screens) if c.r.first else False, "screenshot not_sent")


SCENARIOS[-1]["check"] = _check


# D4 ------------------------------------------------------------------------
@scenario("pico_dslite_diag_optout", "pico", "dslite", card_pico, basic=True,
          settings="server=http://192.168.1.20:8080/dsm/\r\n",
          desc="DS Lite, first start: Opt out. No \"Upload info?\" after tests; the button still sends one "
               "report when asked (send once), nothing is queued")
def _(s):
    s.until("msg Basic Health Check").press("A")
    s.consent("B", "consent_dslite").until("DS Medic")
    s.simple("firmware", "firmware")
    s.diag_button().until("ask3 Send Diagnostics").shot("optout_send").press("A")
    s.until("ask Send Diagnostics").press("A")
    s.until("msg Diagnostics sent", 20000).shot("sent_once").press("A")
    return s.exit()


def _check(c):
    c.exit_ok()
    st = settings_of(c)
    c.ok("diagnostics=off" in st, "settings.ini: diagnostics=off")
    req = uploads(c.r.dir)
    c.ok(len(req) == 1, f"one report sent (got {len(req)})")
    if req:
        check_post(c, req[0][0], req[0][1], host="192.168.1.20:8080", path="/dsm/upload")
        j = check_payload(c, req[0][1], "report", serial=None, mode="DS", trigger="menu")
        if isinstance(j, dict):
            c.ok((j.get("device") or {}).get("basic") is True, "device.basic = true")
    c.ok(not os.path.isdir(os.path.join(c.r.card, "DSMedic", "outbox")) or
         not os.listdir(os.path.join(c.r.card, "DSMedic", "outbox")), "nothing queued")
    c.file("DSMedic/diagnostics_report.json")
    for n in ["consent_dslite", "optout_send", "sent_once"]:
        c.screen(n)


SCENARIOS[-1]["check"] = _check


# D5 ------------------------------------------------------------------------
@scenario("twl_diag_settings", "twl", "dsi", card_twl,
          settings="diagnostics=on\r\nask_after_tests=on\r\n",
          desc="\"Don't ask again\", then Settings > Diagnostics: where the data goes, and turning diagnostics off "
               "(the waiting report is deleted)")
def _(s):
    s.boot().simple("clock", "clock").upload_prompt("B")          # Not now
    s.simple("firmware", "firmware").upload_prompt("Y", "dont_ask")  # Don't ask again
    s.until("msg Upload info?").press("A")
    s.simple("clock", "clock")                                     # no question now
    s.menu("diag").until("ask Send Diagnostics").press("A")      # no server: queued
    s.until("msg Not sent").press("A")
    diag_settings(s, 2).until("msg Where your data goes").shot("where").press("A")
    s.until("Diagnostics").press("UP").press("UP").press("A")     # Diagnostics: ON -> OFF
    s.until("msg Diagnostics").shot("diag_off").press("A")
    s.until("Diagnostics").shot("settings_diag_off").press("DOWN").press("A")
    s.until("msg Ask after tests: OFF").shot("ask_needs_on").press("A")
    s.until("Diagnostics").press("B").until("Settings").press("B")
    return s.exit()


def _check(c):
    c.exit_ok()
    st = settings_of(c)
    c.ok("diagnostics=off" in st, "settings.ini: diagnostics=off")
    c.ok("ask_after_tests=off" in st, "settings.ini: ask_after_tests=off")
    c.ok("reports=1" in st, "one report was made")
    out = os.path.join(c.r.card, "DSMedic", "outbox")
    c.ok(not os.path.isdir(out) or not os.listdir(out), "the waiting report was deleted")
    c.ok(not uploads(c.r.dir), "nothing was sent")
    c.shot_text("where", r"Reports stay on this card: This copy of DS Medic has no server built in")
    c.shot_text("where", r"Device ID: [0-9A-F]{4}(-[0-9A-F]{4}){3}")
    c.shot_text("where", r"Reports sent: 0, waiting here: 1")
    c.shot_text("diag_off", r"1 report waiting to be sent was deleted from the card")
    c.shot_text("settings_diag_off", r"Diagnostics: OFF")
    c.shot_text("ask_needs_on", r"Turn Diagnostics on first")
    c.screen("dont_ask")


SCENARIOS[-1]["check"] = _check


# ---------------------------------------------------------------------------
# What's new after an update, and the changelog

# W1 ------------------------------------------------------------------------
@scenario("twl_whats_new", "twl", "dsi", card_twl,
          settings="diagnostics=off\r\nask_after_tests=on\r\nlast_version=1.1.0\r\n",
          desc="Updated from 1.1.0: \"What's new\" once at the start, then the changelog from the menu")
def _(s):
    s.until("msg What's new in " + VERSION).shot("whats_new").press("A")
    s.until("msg What goes online").shot("goes_online").press("A")
    s.until("DS Medic").menu("changelog")
    s.until("changelog").shot("changelog")
    for _ in range(18):  # to the last page (paging stops there)
        s.press("RIGHT")
    s.shot("changelog_2").press("B")
    return s.exit()


def _check(c):
    c.exit_ok()
    c.shot_text("whats_new", r"Fixed: Setup Check took 40 points off")
    c.shot_text("whats_new", r"The full list: About > What's New / Changelog")
    c.shot_text("goes_online", r"DS Medic has its own server now\. What you send goes to it encrypted")
    c.shot_text("goes_online", r"An installed update is counted")
    c.shot_text("goes_online", r"unlocked", present=False)     # opted out of diagnostics: it does not look for any
    c.shot_text("changelog", r"Version " + re.escape(VERSION) + r", this one")
    c.shot_text("changelog", r"Setup Check said that there was no card driver")
    c.shot_text("changelog_2", r"Version 1\.0\.0 \(December 2026\)")
    st = settings_of(c)
    c.ok("last_version=" + VERSION in st, f"settings.ini: last_version={VERSION}")
    c.ok("diagnostics=off" in st, "settings.ini keeps diagnostics=off")


SCENARIOS[-1]["check"] = _check


# W1b -----------------------------------------------------------------------
@scenario("twl_whats_new_from_130", "twl", "dsi", card_twl,
          settings="diagnostics=on\r\nask_after_tests=off\r\nlast_version=1.3.0\r\ntold_server=on\r\n",
          desc="Updated from 1.3.0, which had the server already: \"What's new\" says only what is new since then")
def _(s):
    s.until("msg What's new in " + VERSION).shot("whats_new").press("A")
    s.until("msg What goes online").shot("goes_online").press("A")
    s.until("DS Medic")
    return s.exit()


def _check(c):
    c.exit_ok()
    c.shot_text("whats_new", r"The full list: About > What's New / Changelog")
    c.shot_text("goes_online", r"looks for features unlocked for this console\. Settings > Unlocked features turns that off")
    c.shot_text("goes_online", r"An installed update is counted: only its version and build are sent")
    c.shot_text("goes_online", r"own server", present=False)
    c.ok("unlocked_features=on" in settings_of(c), "unlocked features: on, as diagnostics are")
    c.ok("last_version=" + VERSION in settings_of(c), f"settings.ini: last_version={VERSION}")


SCENARIOS[-1]["check"] = _check


# W1c -----------------------------------------------------------------------
@scenario("pico_whats_new_from_131", "pico", "dslite", card_pico, basic=True,
          settings="diagnostics=on\r\nask_after_tests=off\r\nlast_version=1.3.1\r\ntold_server=on\r\n",
          desc="Updated from 1.3.1, on a DS Lite: \"What's new\" does not repeat what 1.3.1 said, nor what the Basic "
               "Health Check is")
def _(s):
    s.until("msg What's new in " + VERSION).shot("whats_new").press("A")
    s.until("msg What goes online").shot("goes_online").press("A").until("DS Medic")
    return s.exit()


def _check(c):
    c.exit_ok()
    c.shot_text("whats_new", r"The full list: About > What's New / Changelog")
    c.shot_text("goes_online", r"looks for features unlocked for this console")
    c.shot_text("goes_online", r"is counted", present=False)
    c.ok("last_version=" + VERSION in settings_of(c), f"settings.ini: last_version={VERSION}")


SCENARIOS[-1]["check"] = _check


# W2 ------------------------------------------------------------------------
@scenario("pico_dslite_update_from_110", "pico", "dslite", card_pico, basic=True, settings=None,
          prep=lambda ctx: put(ctx["card"], "DSMedic/DSMedic_Report.txt", b"DS Medic 1.1.0 report\r\n"),
          desc="Updated from 1.1.0, which had no settings file: the diagnostics question, then \"What's new\"; "
               "the next start shows neither")
def _(s):
    s.until("msg Basic Health Check").press("A")
    s.until("ask Diagnostics").press("B")
    s.until("msg What's new in " + VERSION).shot("whats_new").press("A")
    s.until("msg What goes online").press("A")
    s.until("DS Medic").shot("main_menu")
    return s.exit()


def _second(s):
    s.boot()
    return s.exit()


SCENARIOS[-1]["script2"] = _second
SCENARIOS[-1]["args2"] = []


def _check(c):
    c.exit_ok()
    c.ok(c.r.first is not None and any("whats_new" in n for n in c.r.first.screens), "first start: What's new")
    c.ok(not any("whats_new" in n for n in c.r.screens), "second start: no What's new")
    st = settings_of(c)
    c.ok("diagnostics=off" in st and "last_version=" + VERSION in st, "settings.ini: opted out, version noted")


SCENARIOS[-1]["check"] = _check


# ---------------------------------------------------------------------------
# Colour themes: the console's favourite colour by default (blue in the
# simulator's firmware), or a fixed theme chosen in Settings

# T1 ------------------------------------------------------------------------
@scenario("twl_themes", "twl", "dsi", card_twl, args=("--snap-all",),
          desc="Colours: the console's favourite colour (blue) from the first frame, then Settings > Colours: each "
               "one is shown as the cursor goes over it, B goes back to the one before, A takes it; the next start "
               "is green from the first frame")
def _(s):
    s.boot()
    s.setting("theme", open_it=False).shot("colours_console").press("A").until("Colours").shot("list")
    s.press("DOWN").until("Colours").shot("colours_pink").press("B").until("Settings").shot("colours_kept")
    s.press("A").until("Colours")
    for _ in range(5):
        s.press("DOWN")
    s.press("A").until("Settings").shot("colours_green").press("B")
    return s.exit()


def _second(s):
    s.boot()
    return s.exit()


SCENARIOS[-1]["script2"] = _second
SCENARIOS[-1]["args2"] = ["--snap-all"]


def _check(c):
    c.exit_ok()
    first = c.r.first
    # --snap-all keeps every new screen: "splash" is the first frame, before the console is identified
    c.shot_text("splash", r"Identifying your console", run=first)
    c.accent("splash", 218, run=first)
    c.accent("main_menu", 218, run=first)
    c.shot_text("colours_console", r"Colours: Console colour \(Blue\)", run=first)
    c.shot_text("list", r"Aurora|Sunset", present=False, run=first)      # for testers
    c.accent("colours_pink", 331, run=first)
    c.accent("colours_kept", 218, run=first)
    c.shot_text("colours_kept", r"Colours: Console colour \(Blue\)", run=first)
    c.accent("colours_green", 135, run=first)
    c.shot_text("colours_green", r"Colours: Green", run=first)
    c.ok("theme=green" in settings_of(c), "settings.ini: theme=green")
    c.shot_text("splash", r"Identifying your console")
    c.accent("splash", 135)
    c.accent("main_menu", 135)


SCENARIOS[-1]["check"] = _check


# ---------------------------------------------------------------------------
# Online fixes: Repair Mode's tips come from a fixes list (built in, or
# downloaded from the DS Medic server with "Check online for fixes")

FIXES_ONLINE = os.path.join(HERE, "fixes_online.txt")
def online_check(s, detail_shot, result, result_shot):
    """From the first line of Repair Mode's list: More repair tools > Check online for fixes, and back."""
    s.repair_tool("online", detail_shot)
    s.until(f"msg {result}", 20000).shot(result_shot).press("A")
    return s.repair_tools_leave()


def check_fixes_get(c, req, what):
    head, body = req
    c.ok(head.startswith("GET /dsmedic/fixes.txt HTTP/1.1\r\n"), f"{what}: GET <server>fixes.txt over HTTP/1.1")
    c.ok("\r\nHost: diag.example\r\n" in head + "\r\n", f"{what}: Host header")
    c.ok(re.search(r"\r\nUser-Agent: DSMedic/\d+\.\d+\.\d+ \(Nintendo DS\)", head) is not None,
         f"{what}: User-Agent is the app version only")
    c.ok(not body, f"{what}: nothing sent in the body")
    # the request line (/dsmedic/...) and "DSMedic/1.x" are not the nickname "Medic"
    rest = re.sub(r"\r\nUser-Agent: [^\r]*", "", head.split("\r\n", 1)[-1])
    leaks = [p for p in DIAG_PRIVATE + [r"TW\d{10}", r"Cookie", r"device"] if re.search(p, rest, re.I)]
    c.ok(not leaks, f"{what}: nothing private in the request ({leaks})")


# F1 ------------------------------------------------------------------------
@scenario("twl_fixes_online", "twl", "dsi", card_twl, settings=SETTINGS_SERVER, args=["--fixes", FIXES_ONLINE],
          args2=[], desc="Check online for fixes: the downloaded list replaces the built-in tip, is kept in "
                         "DSMedic/fixes.txt and is still used at the next start when the server has no list")
def _(s):
    s.boot()
    repair_from_menu(s).press("A").until("repair detail").shot("tip_builtin").press("B")
    s.until("repair list")
    online_check(s, "online_detail", "Fixes list updated", "online_updated")
    s.until("repair list").shot("list_after").press("A").until("repair detail").shot("tip_online").press("B")
    s.until("repair list").press("B")
    return s.exit()


def _second(s):
    s.boot()
    repair_from_menu(s).press("A").until("repair detail").shot("tip_cached").press("B")
    s.until("repair list")
    online_check(s, "online_detail_cached", "Not updated", "online_404")
    s.until("repair list").press("A").until("repair detail").shot("tip_still_cached").press("B")
    s.until("repair list").press("B")
    return s.exit()


SCENARIOS[-1]["script2"] = _second


def _check(c):
    c.exit_ok()
    first = c.r.first
    c.ok(first is not None, "first start ran")
    if not first:
        return
    # before: the built-in tip for this warning
    c.shot_text("tip_builtin", r"FAT32 volume with only \d+ clusters", run=first)
    c.shot_text("tip_builtin", r"Check the card on a PC", run=first)
    c.shot_text("online_detail", r"Gets the newest advice for the tips from the DS Medic server", run=first)
    c.shot_text("online_detail", r"In use: the built-in list \(\d+ tips, updated 20\d\d-\d\d-\d\d\)", run=first)
    c.shot_text("online_updated", r"Downloaded 1 tip \(list updated 2027-01-15\)", run=first)
    c.shot_text("online_updated", r"A copy is kept in DSMedic/fixes.txt", run=first)
    # after: the online tip, also at the next start (from the copy on the card)
    for shot, run in (("tip_online", first), ("tip_cached", None), ("tip_still_cached", None)):
        c.shot_text(shot, r"Online tip: small FAT32 volume", run=run)
        c.shot_text(shot, r"This advice came from the online fixes list\.", run=run)
        c.shot_text(shot, r"Check the card on a PC", present=False, run=run)
    c.shot_text("online_detail_cached", r"the downloaded list \(1 tip, updated 2027-01-15\) and the built-in list")
    c.shot_text("online_404", r"The server has no fixes\.txt yet")
    c.shot_text("online_404", r"The tips use the list they had")
    saved = os.path.join(c.r.card, "DSMedic", "fixes.txt")
    c.ok(os.path.exists(saved) and open(saved, "rb").read() == open(FIXES_ONLINE, "rb").read(),
         "DSMedic/fixes.txt is the downloaded list, byte for byte")
    c.file("DSMedic/fixes.tmp", present=False)
    r1, r2 = uploads(first.dir), uploads(c.r.dir)
    c.ok(len(r1) == 1 and len(r2) == 1, f"one request per start (got {len(r1)} and {len(r2)})")
    for i, req in enumerate(r1[:1] + r2[:1]):
        check_fixes_get(c, req, f"start {i + 1}")


SCENARIOS[-1]["check"] = _check


# F2 ------------------------------------------------------------------------
@scenario("pico_fixes_no_server", "pico", "dslite", card_pico, basic=True,
          desc="Check online for fixes with no server set up: a message explains it, nothing is sent, the "
               "built-in tips stay")
def _(s):
    s.boot()
    repair_from_menu(s)
    s.repair_tool("online", "online_detail").until("msg Online fixes").shot("no_server").press("A")
    s.repair_tools_leave().press("B")
    s.menu("tools").until("msg Install Tools").shot("tools_no_server").press("A")
    return s.exit()


def _check(c):
    c.exit_ok()
    c.shot_text("no_server", r"This copy of DS Medic has no server built in")
    c.shot_text("no_server", r"The tips use the fixes list built into the app")
    c.shot_text("tools_no_server", r"This copy of DS Medic has no server built in")
    c.shot_text("tools_no_server", r"server=http://\.\.\. in DSMedic/settings.ini")
    c.shot_text("tools_no_server", r"tools/diag_server.py")
    c.ok(not uploads(c.r.dir), "nothing was sent")
    c.file("DSMedic/fixes.txt", present=False)
    c.file("DSMedic/install_log.txt", present=False)


SCENARIOS[-1]["check"] = _check


# F3 ------------------------------------------------------------------------
@scenario("twl_fixes_cut", "twl", "dsi", card_twl, settings=SETTINGS_SERVER,
          args=["--fixes", os.path.join(ROOT, "tools", "fixes.txt"), "--fixes-cut"],
          args2=["--fixes", os.path.join(HERE, "not_fixes.html")],
          desc="The fixes list download stops halfway, then the server sends something that is not a fixes "
               "list: nothing is replaced either time")
def _(s):
    s.boot()
    repair_from_menu(s)
    online_check(s, "online_detail", "Not updated", "cut_off")
    s.until("repair list").press("A").until("repair detail").shot("tip_builtin").press("B")
    s.until("repair list").press("B")
    return s.exit()


def _second(s):
    s.boot()
    repair_from_menu(s)
    online_check(s, "online_detail", "Not updated", "not_a_list")
    s.until("repair list").press("B")
    return s.exit()


SCENARIOS[-1]["script2"] = _second


def _check(c):
    c.exit_ok()
    c.shot_text("cut_off", r"The connection was cut off", run=c.r.first)
    c.shot_text("tip_builtin", r"Check the card on a PC", run=c.r.first)
    c.shot_text("not_a_list", r"The server's answer is not a fixes list")
    c.file("DSMedic/fixes.txt", present=False)
    c.file("DSMedic/fixes.tmp", present=False)


SCENARIOS[-1]["check"] = _check


# ---------------------------------------------------------------------------
# Battery Health Test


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


# BH1 -----------------------------------------------------------------------
@scenario("twl_battery_health", "twl", "dsi", card_twl, seed={"DSMedic/battery_log.csv": "healthy"},
          desc="Battery Health Test on a DSi with a healthy battery: steady under load, the charger is seen, and "
               "the verdict uses the runtime test on the card too")
def _(s):
    s.boot()
    battery_test(s)
    return s.exit()


def _check(c):
    c.exit_ok()
    c.status("power", "PASS", "INFO")
    c.sec_text("Battery & Power", r"Holds its voltage under load")
    c.sec_text("Battery & Power", r"Under load \.+ 4/4 bars \(60 s")
    c.sec_text("Battery & Power", r"The console sees the charger")
    c.sec_text("Battery & Power", r"Battery health: Good \(load and runtime tests\)")
    c.shot_text("bh_load", r"Step 2: under load")
    c.shot_text("bh_verdict", r"Battery health.*Good.*charge held steady.*sees the charger")
    c.shot_text("bh_verdict", r"Capacity about \d+% of new")


SCENARIOS[-1]["check"] = _check


# BH2 -----------------------------------------------------------------------
@scenario("pico_dslite_battery_worn", "pico", "dslite", card_pico, basic=True, args=["--battery-sag", "1"],
          desc="Battery Health Test on a DS Lite whose battery shows LOW under load and HIGH again at rest, and "
               "whose charge port does not see the charger")
def _(s):
    s.boot()
    battery_test(s, charger="dead")
    return s.exit()


def _check(c):
    c.exit_ok()
    c.status("power", "FAIL")
    c.sec_text("Battery & Power", r"At rest \.+ HIGH")
    c.sec_text("Battery & Power", r"Under load \.+ LOW")
    c.sec_text("Battery & Power", r"Shows LOW under load, HIGH again at rest")
    c.sec_text("Battery & Power", r"The console did not see the charger")
    c.sec_text("Battery & Power", r"Battery health: Worn \(load test only\)")
    c.shot_text("bh_verdict", r"Worn.*came back at rest.*did NOT see the charger")


SCENARIOS[-1]["check"] = _check


# BH3 -----------------------------------------------------------------------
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


def _check(c):
    c.exit_ok()
    c.shot_text("bh_unplug", r"Unplug the charger first")
    c.sec_text("Battery & Power", r"The charger was in, so the load test could not judge the battery")
    c.sec_text("Battery & Power", r"At rest \.+ not read")
    c.sec_text("Battery & Power", r"Battery level: only known once the charger is unplugged")
    c.sec_text("Battery & Power", r"\d/4 bars|critically low|Charge \(approx", present=False)
    c.sec_text("Battery & Power", r"The console sees the charger")
    c.sec_text("Battery & Power", r"Battery health: not known yet")
    c.shot_text("bh_verdict", r"Unknown.*charger stayed in")


SCENARIOS[-1]["check"] = _check


# ---------------------------------------------------------------------------
# More Tests and the macOS junk files repair

APPLEDOUBLE = b"\x00\x05\x16\x07\x00\x02\x00\x00Mac OS X        " + bytes(4070)
DS_STORE = b"\x00\x00\x00\x01Bud1" + bytes(6136)


def card_twl_junk(root):
    """A TWiLight Menu++ card a Mac has written to: ._ files, .DS_Store files and the Trash and Spotlight
    folders, plus two look-alikes that must stay."""
    card_twl(root)
    put(root, "._BOOT.NDS", APPLEDOUBLE)
    put(root, "roms/nds/._Homebrew.nds", APPLEDOUBLE)
    put(root, ".DS_Store", DS_STORE)
    put(root, "roms/.DS_Store", DS_STORE)
    put(root, ".Trashes/501/old.nds", b"x" * 100)
    put(root, ".fseventsd/fseventsd-uuid", b"abc")
    put(root, "roms/nds/._notes.txt", b"a file whose name starts with ._ but is not a resource fork")
    put(root, "roms/.Trashes/keep.txt", b"not at the root of the card")


def more_open(s, index):
    """More Tests menu -> item (the cursor is kept between visits)."""
    s.until("More Tests")
    for _ in range(index):
        s.press("DOWN")
    return s.press("A")


# MT1 -----------------------------------------------------------------------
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


def _check(c):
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


SCENARIOS[-1]["check"] = _check


# MT2 -----------------------------------------------------------------------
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


def _check(c):
    c.exit_ok()
    c.status("extra", "FAIL")
    c.sec_text("More Tests", r"Clock rate \.+ -(89[6-9]|90[0-4]) ppm")
    c.sec_text("More Tests", r"Clock loses 78 s a day: far off")
    c.sec_text("More Tests", r"Per month \.+ loses about 3[89] min")
    c.sec_text("More Tests", r"Both speakers and the microphone work")
    c.sec_text("More Tests", r"too short to tell")
    c.sec_text("More Tests", r"Both screens stayed steady while the lid moved")
    c.shot_text("repair_list", r"Clock loses 78 s a day")


SCENARIOS[-1]["check"] = _check


# MT3 -----------------------------------------------------------------------
@scenario("twl_junk_repair", "twl", "dsi", card_twl_junk,
          desc="The storage check finds the macOS junk files a Mac left (and not the look-alikes); Repair Mode "
               "moves them to DSMedic/Junk with a list, and the check then finds none")
def _(s):
    s.boot().menu("storage").until("storage", 200000)
    for _ in range(12):
        s.press("DOWN")
    s.shot("storage_junk").press("B")
    s.menu("repair")
    s.until("msg Repair Mode", 200000).shot("junk_intro").press("A")
    s.until("repair list").shot("junk_list")
    s.press("A").until("repair detail").shot("junk_detail").press("A")
    s.until("ask Move junk files").shot("junk_ask").press("A")
    s.until("msg Repaired", 200000).shot("junk_done").press("A")
    s.until("repair list").shot("junk_list_after").press("B")
    s.simple("storage", "storage", "storage_clean")
    return s.exit()


def _check(c):
    c.exit_ok()
    c.shot_text("storage_junk", r"macOS junk files: 4 files?, 2 folders?")
    c.shot_text("junk_list", r"SD card: macOS junk files")
    c.shot_text("junk_detail", r"4 hidden files? and 2 folders?")
    c.shot_text("junk_done", r"6 items? moved to DSMedic/Junk")
    c.shot_text("junk_list_after", r"SD card: macOS junk files . Repaired")
    c.sec_text("Storage / SD Card", r"No macOS junk files")
    for rel in ("._BOOT.NDS", "roms/nds/._Homebrew.nds", ".DS_Store", "roms/.DS_Store", ".Trashes", ".fseventsd"):
        c.file(rel, present=False)
    for rel in ("roms/nds/._notes.txt", "roms/.Trashes/keep.txt", "roms/nds/Homebrew.nds", "BOOT.NDS"):
        c.file(rel)
    c.card_text("DSMedic/Junk/list.txt", r"^/roms/nds/\._Homebrew\.nds -> \d{4}_\._Homebrew\.nds$")
    c.card_text("DSMedic/Junk/list.txt", r"^/\.Trashes -> \d{4}_\.Trashes$")
    c.card_text("DSMedic/Junk/list.txt", r" -> ", count=6)
    c.card_text("DSMedic/repair_log.txt", r"macOS junk files: 6 moved to DSMedic/Junk, 0 could not be moved")
    c.card_text("DSMedic/repair_log.txt", r"Homebrew", present=False)  # counts only, no file names


SCENARIOS[-1]["check"] = _check


# BD1 -----------------------------------------------------------------------
def patch_bytes(path, old, new):
    """Replaces every copy of `old` in a disk image with `new` (same length)."""
    assert len(old) == len(new)
    hits = 0
    with open(path, "r+b") as f:
        pos, tail = 0, b""
        while True:
            chunk = f.read(1 << 20)
            if not chunk:
                break
            buf = tail + chunk
            base = pos - len(tail)
            i = buf.find(old)
            while i >= 0:
                here = f.tell()
                f.seek(base + i)
                f.write(new)
                f.seek(here)
                hits += 1
                i = buf.find(old, i + len(old))
            tail = buf[-(len(old) - 1):] if len(old) > 1 else b""
            pos += len(chunk)
    assert hits, "%r not found in %s" % (old, path)


def nand_serial_xl(ctx):
    """The NAND copy's serial number becomes a DSi XL one (they start with W)."""
    patch_bytes(ctx["nand"], b"TW1234567890", b"WW1234567890")


@scenario("twl_board_dsi_xl", "twl", "dsi", card_twl, writable=True, prep=nand_serial_xl,
          args=["--wifi-board", "2"],
          desc="A DSi XL (serial W..., Wi-Fi module DWM-W024): DS Medic calls it a Nintendo DSi XL and System Info "
               "names its motherboard, C/UTL-CPU-01, with the clues behind it")
def _(s):
    s.boot().shot("xl_main")
    s.menu("sysinfo").until("i_console").shot("xl_console")
    for _ in range(8):
        s.press("DOWN")
    s.shot("xl_console_clues")
    return s.press("B").exit()


def _check(c):
    c.exit_ok()
    c.head("model", "DSi XL")
    c.shot_text("xl_main", r"Nintendo DSi XL")
    c.sec_text("Console", r"Model \.+ Nintendo DSi XL")
    c.sec_text("Console", r"Model number \.+ UTL-001")
    c.sec_text("Console", r"Motherboard \.+ C/UTL-CPU-01")
    c.sec_text("Console", r"Revision \.+ none: the only XL board")
    c.sec_text("Console", r"Main chip \.+ CPU TWL A")
    c.sec_text("Console", r"Wi-Fi module \.+ DWM-W024 or J27H020 \(AR6013\)")
    c.sec_text("Console", r"How sure \.+ Sure")
    c.sec_text("Console", r"Clue: Serial starts with W: a DSi XL")
    c.sec_text("Console", r"Clue: Wi-Fi module byte 02")
    c.sec_text("Console", r"Serial \.+ WW\*+ \(masked\)")
    c.text(r"WW1234567890", present=False)  # privacy mode: the serial is masked
    c.shot_text("xl_console", r"C/UTL-CPU-01")


SCENARIOS[-1]["check"] = _check


@scenario("twl_board_dsi_reva", "twl", "dsi", card_twl, args=["--wifi-board", "2"],
          desc="A small DSi with the later Wi-Fi module (DWM-W024): System Info names the second of its two boards, "
               "C/TWL-CPU-10 (RevA), and what differs from the first")
def _(s):
    s.boot().menu("sysinfo").until("i_console").shot("reva_console")
    return s.press("B").exit()


def _check(c):
    c.exit_ok()
    c.head("model", "DSi")
    c.sec_text("Console", r"Model \.+ Nintendo DSi$")
    c.sec_text("Console", r"Model number \.+ TWL-001")
    c.sec_text("Console", r"Motherboard \.+ C/TWL-CPU-10")
    c.sec_text("Console", r"Revision \.+ 2nd of 2: RevA")
    c.sec_text("Console", r"Made \.+ late 2009 and after")
    c.sec_text("Console", r"Main chip \.+ CPU TWL A")
    c.sec_text("Console", r"The small DSi has two boards")
    c.shot_text("reva_console", r"C/TWL-CPU-10")


SCENARIOS[-1]["check"] = _check


# ---------------------------------------------------------------------------
# Install Tools: tools and replacement files from the DS Medic server's tools
# list, each checked (size and SHA-1) before it goes on the card

def server_file(c, rel):
    return tool_files()[rel]


def card_bytes(c, rel):
    p = os.path.join(c.r.card, rel)
    return open(p, "rb").read() if os.path.exists(p) else None


def check_tool_gets(c, want):
    """The requests: GET <server>tools.txt and GET <server>tools/<file>, in order, with nothing private."""
    reqs = uploads(c.r.dir)
    lines = [h.split("\r\n", 1)[0] for h, _ in reqs]
    c.ok(lines == [f"GET /dsmedic/{w} HTTP/1.1" for w in want], f"requests {lines} == {want}")
    for i, (head, body) in enumerate(reqs):
        c.ok("\r\nHost: diag.example" in head and re.search(r"\r\nUser-Agent: DSMedic/\d+\.\d+\.\d+ "
                                                           r"\(Nintendo DS\)", head) is not None and not body,
             f"request {i + 1}: Host, the app version only, no body")
        rest = re.sub(r"\r\nUser-Agent: [^\r]*", "", head.split("\r\n", 1)[-1])
        leaks = [p for p in DIAG_PRIVATE + [r"TW\d{10}", r"Cookie", r"device"] if re.search(p, rest, re.I)]
        c.ok(not leaks, f"request {i + 1}: nothing private ({leaks})")


def install_log(c):
    p = os.path.join(c.r.card, "DSMedic", "install_log.txt")
    return open(p, encoding="utf-8", errors="replace").read() if os.path.exists(p) else ""


# IT1 -----------------------------------------------------------------------
def tools_and_backup(ctx):
    tools_server(ctx)
    nand_backup(ctx)


@scenario("twl_tools_install", "twl", "dsi", card_twl, settings=SETTINGS_SERVER + "nand_tools=on\r\n",
          prep=tools_and_backup, args=TOOLS_ARGS + ["--tools-bad", "broken.nds", "--tools-cut", "cutoff.nds"],
          desc="Install Tools: the list from the DS Medic server; a new tool; the same tool again (no download); "
               "a newer nds-bootstrap over the card's (kept as .bak); the Unlaunch installer, after the NAND backup was "
               "checked, with one question; a DSpico file that is only saved on the DSi's SD card; a download that "
               "arrives damaged or cut off twice changes nothing")
def _(s):
    s.boot()
    s.menu("tools").until("ask Install Tools").shot("tools_intro").press("A")
    s.until("Install Tools", 20000).shot("tools_list")
    s.press("A").until("ask Install?").shot("ask_install").press("A")                 # 0 GodMode9i
    s.until("msg Installed", 20000).shot("installed").press("A")
    s.until("Install Tools").shot("tools_list_after")
    s.press("A").until("msg Already installed").shot("already").press("A")            # 0 again
    s.until("Install Tools").press("DOWN").press("A")                                  # 1 nds-bootstrap
    s.until("ask Install?").shot("ask_replace").press("A")
    s.until("msg Installed", 20000).shot("installed_bak").press("A")
    s.until("Install Tools").press("DOWN").press("DOWN").press("A")                    # 3 Unlaunch
    s.until("warning strong", 200000).shot("nand_warning").press("A").wait(5).shot("nand_warning_hint")  # A alone: no
    s.press("B").until("Install Tools").press("A")                                     # cancelled: nothing sent
    s.until("warning strong", 600).press("L+R+A")                                      # the backup is not checked again
    s.until("msg Installed", 20000).shot("installed_unlaunch").press("A")
    s.until("Install Tools").press("DOWN").shot("list_pico").press("A")               # 4 Pico Loader
    s.until("ask Not for this card").shot("pico_not_here").press("A")                  # Save it here
    s.until("ask Install?").shot("ask_save_here").press("A")
    s.until("msg Installed", 20000).shot("saved_here").press("A")
    s.until("Install Tools").press("DOWN").press("A").until("ask Install?").press("A")  # 5 damaged
    s.until("msg Not installed", 20000).shot("bad_sha1").press("A")
    s.until("Install Tools").press("DOWN").press("A").until("ask Install?").press("A")  # 6 cut off
    s.until("msg Not installed", 20000).shot("cut_off").press("A")
    s.until("Install Tools").press("B")
    return s.exit()


def _check(c):
    c.exit_ok()
    mtl = os.path.join(c.r.dir, "make_tools_list.txt")
    log = open(mtl).read() if os.path.exists(mtl) else ""
    c.ok("8 tool(s)" in log and "left out not-there: no file missing.nds" in log,
         "make_tools_list.py lists 7 tools and leaves out the one the server does not have")
    c.shot_text("tools_intro", r"downloads the list of tools from its server.* Only the app's version and build are sent")
    c.shot_text("tools_list", r"GodMode9i")
    c.shot_text("tools_list", r"96 KB\. Not on the card yet")
    c.shot_text("ask_install", r"GodMode9i 3\.6\.0")
    c.shot_text("ask_install", r"It goes to /GodMode9i\.nds")
    c.shot_text("installed", r"GodMode9i is installed at /GodMode9i\.nds and checked")
    c.shot_text("tools_list_after", r"96 KB\. On the card\.")
    c.shot_text("already", r"already on the card at /GodMode9i\.nds, exactly as the server has it")
    c.ok(card_bytes(c, "GodMode9i.nds") == server_file(c, "godmode9i/GodMode9i.nds"), "GodMode9i.nds is the server's file")
    # a newer copy over the old one
    c.shot_text("ask_replace", r"the copy there now is kept as \.bak")
    c.shot_text("installed_bak", r"The old copy is kept as nds-bootstrap-release\.nds\.bak")
    c.ok(card_bytes(c, "_nds/nds-bootstrap-release.nds") == server_file(c, "nds-bootstrap/nds-bootstrap-release.nds"),
         "nds-bootstrap-release.nds is the server's file")
    c.ok(card_bytes(c, "_nds/nds-bootstrap-release.nds.bak") == nds_image("NDSBOOTSTRAP", "NDSB", 0x02),
         "the card's old nds-bootstrap is kept as .bak")
    # an installer, with the note on how to run it
    c.shot_text("nand_warning", r"It goes to /UNLAUNCH\.DSI\. It is an installer: you run it yourself afterwards")
    c.shot_text("nand_warning", r"Unlaunch installer changes the DSi's NAND, its internal storage")
    c.shot_text("nand_warning", r"the DSi may never start again")
    c.shot_text("nand_warning", r"DS Medic has not been tested with it on a real DSi\. Never run it on a 3DS")
    c.shot_text("nand_warning", r"DS Medic is NOT responsible")
    c.shot_text("nand_warning_hint", r"Hold L and R, then press A")
    c.shot_text("installed_unlaunch", r"Make a NAND backup first")
    c.ok(card_bytes(c, "UNLAUNCH.DSI") == server_file(c, "unlaunch/UNLAUNCH.DSI"), "UNLAUNCH.DSI is the server's file")
    # a file for a DSpico, not for the DSi's SD card
    c.shot_text("list_pico", r"for another card")
    c.shot_text("pico_not_here", r"Use a supported card: a DSpico, with DS Medic's DSpico build")
    c.shot_text("pico_not_here", r"Save it here")
    c.shot_text("ask_save_here", r"It goes to /DSMedic/Downloads/picoLoader7\.bin")
    c.shot_text("saved_here", r"installed at /DSMedic/Downloads/picoLoader7\.bin and checked")
    c.ok(card_bytes(c, "DSMedic/Downloads/picoLoader7.bin") == server_file(c, "pico/picoLoader7.bin"),
         "picoLoader7.bin saved in DSMedic/Downloads")
    c.file("_pico/picoLoader7.bin", present=False)
    # downloads that do not match the list change nothing
    c.shot_text("bad_sha1", r"does not match the list \(its SHA-1 differs\)")
    c.shot_text("bad_sha1", r"so it was not used\. Nothing on the card was changed")
    c.shot_text("cut_off", r"The connection was cut off")
    for f in ("broken.nds", "broken.nds.dmtmp", "cutoff.nds", "cutoff.nds.dmtmp", "GodMode9i.nds.dmtmp"):
        c.file(f, present=False)
    log = install_log(c)
    for pat in (r"godmode9i 3\.6\.0 -> /GodMode9i\.nds: installed", r"godmode9i 3\.6\.0 -> /GodMode9i\.nds: already there",
                r"nds-bootstrap-release 1\.0\.0 -> /_nds/nds-bootstrap-release\.nds: installed",
                r"unlaunch 2\.0 -> /UNLAUNCH\.DSI: installed", r"broken - -> /broken\.nds: The download does not match",
                r"cutoff - -> /cutoff\.nds: The connection was cut off"):
        c.ok(re.search(pat, log) is not None, f"install_log.txt: {pat}")
    check_tool_gets(c, ["tools.txt", "tools/godmode9i/GodMode9i.nds", "tools/nds-bootstrap/nds-bootstrap-release.nds",
                        "tools/unlaunch/UNLAUNCH.DSI", "tools/pico/picoLoader7.bin"] +
                    ["tools/broken.nds"] * 2 + ["tools/cutoff.nds"] * 2)


SCENARIOS[-1]["check"] = _check


# IT2 -----------------------------------------------------------------------
@scenario("pico_dsi_dsmode_tools", "pico", "dsi-dsmode", card_pico, basic=True, settings=SETTINGS_SERVER,
          prep=tools_server, args=TOOLS_ARGS,
          desc="Install Tools from a DSpico on a DSi in DS mode: Pico Loader replaces the card's copy; tools that change "
               "the NAND are not listed, and the list says where they are")
def _(s):
    s.boot()
    s.menu("tools").until("ask Install Tools").press("A")
    s.until("Install Tools", 20000).press("DOWN").press("DOWN").press("DOWN").shot("list_pico").press("A")
    s.until("ask Install?").press("A")
    s.until("msg Installed", 20000).shot("installed_pico").press("A")
    s.until("Install Tools").press("RIGHT").shot("list_end").press("B")
    return s.exit()


def _check(c):
    c.exit_ok()
    c.shot_text("list_pico", r"Unlaunch", present=False)
    c.shot_text("list_end", r"Tools that change the NAND are only listed in DSi mode")
    c.shot_text("list_pico", r"The card has another version")
    c.ok(card_bytes(c, "_pico/picoLoader7.bin") == server_file(c, "pico/picoLoader7.bin"),
         "picoLoader7.bin is the server's file")
    c.ok(card_bytes(c, "_pico/picoLoader7.bin.bak") == bytes(range(256)) * 32, "the old picoLoader7.bin is kept as .bak")
    check_tool_gets(c, ["tools.txt", "tools/pico/picoLoader7.bin"])


SCENARIOS[-1]["check"] = _check


# IT3 -----------------------------------------------------------------------
@scenario("pico_dslite_tools", "pico", "dslite", card_pico, basic=True, settings=SETTINGS_SERVER,
          prep=tools_server, args=TOOLS_ARGS,
          desc="Install Tools on a DS Lite: nothing for a DSi's NAND is listed, a tool that needs a DSi says so, GodMode9i "
               "installs")
def _(s):
    s.boot()
    s.menu("tools").until("ask Install Tools").press("A")
    s.until("Install Tools", 20000).press("RIGHT").shot("list_end").press("UP").shot("list_dsi_only").press("A")
    s.until("msg Can't install here").shot("dsi_only").press("A")
    s.until("Install Tools").press("LEFT").press("A")                                  # GodMode9i
    s.until("ask Install?").press("A")
    s.until("msg Installed", 20000).shot("installed").press("A")
    s.until("Install Tools").press("B")
    return s.exit()


def _check(c):
    c.exit_ok()
    c.shot_text("list_end", r"Unlaunch|NAND", present=False)
    c.shot_text("list_dsi_only", r"not for this console")
    c.shot_text("dsi_only", r"DSi tool is for the DSi and DSi XL only\. This console is a Nintendo DS Lite")
    c.file("dsitool.nds", present=False)
    c.file("DSMedic/Downloads/dsitool.nds", present=False)
    c.ok(card_bytes(c, "GodMode9i.nds") == server_file(c, "godmode9i/GodMode9i.nds"), "GodMode9i.nds is the server's file")
    check_tool_gets(c, ["tools.txt", "tools/godmode9i/GodMode9i.nds"])


SCENARIOS[-1]["check"] = _check


# IT4 -----------------------------------------------------------------------
@scenario("twl_repair_files", "twl", "dsi", card_twl_damaged, settings=SETTINGS_SERVER, prep=tools_server,
          args=TOOLS_ARGS,
          desc="Repair Mode with a DS Medic server: TWiLight Menu++'s damaged main menu and the missing "
               "nds-bootstrap become one repair that downloads new copies; the Setup Check then passes")
def _(s):
    s.boot()
    repair_from_menu(s).shot("repair_list")
    s.press("A").until("repair detail").shot("files_detail").press("A")
    s.until("ask Get new files").shot("ask_files").press("A")
    s.until("msg Repaired", 40000).shot("files_repaired").press("A")
    s.until("repair list").shot("repair_list_after").press("B")
    return s.exit()


def _check(c):
    c.exit_ok()
    c.shot_text("repair_list", r"SD card: missing or damaged files")
    c.shot_text("files_detail", r"The Setup Check found 2 file problems")
    c.shot_text("files_detail", r"TWiLight main menu is damaged \(bad header\)")
    c.shot_text("files_detail", r"Each download is checked \(size and SHA-1\)")
    c.shot_text("files_repaired", r"TWiLight Menu\+\+ main menu: new copy installed")
    c.shot_text("files_repaired", r"nds-bootstrap \(release\): new copy installed")
    c.ok(card_bytes(c, "_nds/TWiLightMenu/main.srldr") == server_file(c, "twlmenu/main.srldr"),
         "main.srldr is the server's file")
    c.ok(card_bytes(c, "_nds/TWiLightMenu/main.srldr.bak") == b"\x00" * 0x100 + bytes(range(256)) * 4,
         "the damaged main.srldr is kept as .bak")
    c.ok(card_bytes(c, "_nds/nds-bootstrap-release.nds") == server_file(c, "nds-bootstrap/nds-bootstrap-release.nds"),
         "nds-bootstrap-release.nds is the server's file")
    c.file("GodMode9i.nds", present=False)  # only files for the problems found
    c.file("UNLAUNCH.DSI", present=False)
    c.sec_text("Setup Check", r"TWiLight main menu OK")
    c.sec_text("Setup Check", r"nds-bootstrap release OK")
    c.sec_text("Setup Check", r"nds-bootstrap not found", present=False)
    c.sec_text("Setup Check", r"is damaged", present=False)
    c.status("setup", "WARN", min_score=95)  # only: no NAND backup in the SD root
    c.sec_text("Setup Check", r"No NAND backup found on the card")
    log = install_log(c)
    c.ok("twlmenu-main - -> /_nds/TWiLightMenu/main.srldr: installed" in log and
         "nds-bootstrap-release 1.0.0 -> /_nds/nds-bootstrap-release.nds: installed" in log,
         "install_log.txt has both files")
    rl = open(os.path.join(c.r.card, "DSMedic", "repair_log.txt"), errors="replace").read() if os.path.exists(
        os.path.join(c.r.card, "DSMedic", "repair_log.txt")) else ""
    c.ok("missing or damaged files: 2 files now right, 0 not" in rl, "repair_log.txt: 2 files now right")
    check_tool_gets(c, ["tools.txt", "tools/nds-bootstrap/nds-bootstrap-release.nds", "tools/twlmenu/main.srldr"])


SCENARIOS[-1]["check"] = _check


# ---------------------------------------------------------------------------
# Simple view, the "show IDs" switch in System Info, and Search online

# SV1 -----------------------------------------------------------------------
@scenario("twl_simple_view", "twl", "dsi", card_twl, args2=[],
          desc="The results in plain words, with buttons to tap: a line opens its details. Y shows the scores, which "
               "is kept on the card, so the next start shows them first")
def _(s):
    s.boot().quick_check(shot="simple")
    s.press("DOWN").press("DOWN").press("DOWN").press("DOWN").press("A")   # 4: Memory card
    s.until("storage").shot("simple_details").press("B")
    s.until("results").tap(137, 165).until("msg Report saved").press("A")      # START: Save
    s.until("results").tap(45, 165).until("msg Repair Mode").press("A").until("repair list").press("B")  # X: Repair
    s.until("results").press("Y").until("results scores").shot("scores").tap(220, 165)   # B: Back
    return s.exit()


def _second(s):
    s.boot().menu("quick").until("results scores", 200000).shot("scores_again")
    s.press("Y").until("results").shot("simple_again").press("B")
    return s.exit()


SCENARIOS[-1]["script2"] = _second


def _check(c):
    c.exit_ok()
    first = c.r.first
    c.ok(first is not None, "first start ran")
    if not first:
        return
    for shot, run in (("simple", first), ("simple_again", None)):
        c.shot_text(shot, r"Your DSi works\. 1 thing could be better\.", run=run)
        c.shot_text(shot, r"Y: show the scores", run=run)
        c.shot_text(shot, r"System settings", run=run)
        c.shot_text(shot, r"Memory card", run=run)
        c.shot_text(shot, r"Check this", run=run)
        c.shot_text(shot, r"Good", run=run)
        c.shot_text(shot, r"Health score \d+ of 100", run=run)
    c.shot_text("simple", r"X: Repair START: Save B: Back", run=first)
    c.shot_text("simple_details", r"Storage / SD Card", run=first)
    for shot, run in (("scores", first), ("scores_again", None)):
        c.shot_text(shot, r"\d+ Storage / SD Card WARN", run=run)
        c.shot_text(shot, r"Y: in plain words", run=run)
    c.report_saved()
    c.ok("results=plain" in settings_of(c), "settings.ini: results=plain after switching back")


SCENARIOS[-1]["check"] = _check


# SV2 -----------------------------------------------------------------------
@scenario("twl_sysinfo_show_ids", "twl", "dsi", card_twl,
          desc="System Info: Y shows the serial number and MAC address after a question, Y hides them again; "
               "a report saved while they are shown has them, the console ID is never shown")
def _(s):
    s.boot().menu("sysinfo").until("i_console").shot("masked")
    s.press("Y").until("ask Show IDs?").shot("ask_show").press("A")
    s.until("i_console").press("RIGHT").press("RIGHT").press("RIGHT").shot("shown")  # near the end of the page
    s.press("R").press("R").press("R").until("i_wifi").shot("wifi_shown")
    s.press("Y").until("i_wifi").shot("wifi_hidden").press("B")
    s.full_report()
    return s.exit()


def _check(c):
    c.exit_ok()
    c.shot_text("masked", r"Y: Show serials & MAC")
    c.shot_text("ask_show", r"The DSi's console ID is never shown")
    c.shot_text("ask_show", r"hidden again when DS Medic starts next time")
    c.shot_text("shown", r"TW1234567890")
    c.shot_text("shown", r"Y: Hide serials & MAC")
    c.shot_text("wifi_shown", r"00:09:BF:12:34:56")
    c.shot_text("wifi_hidden", r"00:09:BF:12:34:56", present=False)
    c.shot_text("wifi_hidden", r"Y: Show serials & MAC")
    check_privacy(c, masked=True)  # hidden again before the report was saved


SCENARIOS[-1]["check"] = _check


# SV3 -----------------------------------------------------------------------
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


def _check(c):
    c.exit_ok()
    c.shot_text("tip", r"Y: Search online")
    c.shot_text("search_qr", r"search the web for this problem")
    c.shot_text("search_qr", r"Nothing is sent from the DS")
    text = decode_qr(c, "search_qr")
    if text is not None:
        c.ok(text.startswith("https://duckduckgo.com/?q=Nintendo+DSi+"), f"the QR code is a web search ({text!r})")
        c.ok(not re.search(r"TW\d{10}|00%3A09|HomeNet|192\.168", text), "nothing private in the search")
    c.ok(not uploads(c.r.dir), "nothing was sent from the DS")


SCENARIOS[-1]["check"] = _check


# ---------------------------------------------------------------------------
# Check for Updates: update.txt on the DS Medic server (tools/make_update.py)

NEW_VERSION = "9.9.0"
OLD_SELF = nds_image("DSMEDICOLD", "DSMO", 0x02, 0x1C000)  # the copy of DS Medic the card has
SELF_DSI = "_nds/DSMedic.nds"  # where the simulator says DS Medic was started from (argv[0])
SELF_DS = "DSMedic.nds"


def update_files():
    return {"twl": nds_image("DSMEDICNEW", "DSMN", 0x02, 0x20000),
            "dspico": nds_image("DSMEDICNEWP", "DSMP", 0x02, 0x21000),
            "flashcart": nds_image("DSMEDICNEWF", "DSMF", 0x02, 0x22000)}


RELEASE = {"twl": "DSMedic_TWL.nds", "dspico": "DSMedic_DSpico.nds", "flashcart": "DSMedic_Flashcart.nds"}


def update_server(self_rel, editions=tuple(RELEASE), version=NEW_VERSION):
    """prep: the server's update/ folder and update.txt, made by tools/make_update.py from the release's
    files, and the card's own (older) copy of DS Medic at self_rel."""
    def prep(ctx):
        data = os.path.join(ctx["out"], "server")
        rel = os.path.join(ctx["out"], "release")
        files = []
        for ed in editions:
            name = RELEASE[ed]
            put(rel, name, update_files()[ed])
            files.append(os.path.join(rel, name))
        p = subprocess.run([sys.executable, "-I", os.path.join(ROOT, "tools", "make_update.py"), "--data", data,
                            "--nds", *files, "--version", version, "--date", "2027-01-15",
                            "--notes", "Faster checks on big cards", "--notes", "Support for more flashcarts"],
                           stdout=subprocess.PIPE, stderr=subprocess.PIPE)
        with open(os.path.join(ctx["out"], "make_update.txt"), "wb") as f:
            f.write(p.stdout + p.stderr)
        put(ctx["card"], self_rel, OLD_SELF)
    return prep


def check_update_list(c, version=NEW_VERSION, n=3):
    p = os.path.join(c.r.dir, "make_update.txt")
    text = open(p, encoding="utf-8", errors="replace").read() if os.path.exists(p) else ""
    c.ok(f"update.txt: DS Medic {version}, {n} file(s)" in text, f"make_update.py wrote the list ({text[-80:]!r})")


def check_update(s):
    """Main menu -> Check for Updates -> Check now."""
    return s.menu("updates").until("ask Check for Updates").press("A")


# U1 ------------------------------------------------------------------------
@scenario("twl_update_no_server", "twl", "dsi", card_twl,
          desc="Check for Updates with no DS Medic server: a QR code opens the releases page on the phone; "
               "nothing is sent")
def _(s):
    s.boot().menu("updates").until("ask Check for Updates").shot("no_server").press("A")
    s.until("qr").shot("releases_qr").press("B")
    s.until("DS Medic")
    return s.exit()


def _check(c):
    c.exit_ok()
    c.shot_text("no_server", r"This copy of DS Medic has no server built in")
    c.shot_text("no_server", r"Your phone can look for updates")
    c.shot_text("releases_qr", r"releases page")
    c.shot_text("releases_qr", r"This is " + re.escape(VERSION))
    text = decode_qr(c, "releases_qr")
    if text is not None:
        c.ok(text == "https://github.com/snakeyfr/DSMedic/releases", f"the QR code opens the releases page ({text!r})")
    c.ok(not uploads(c.r.dir), "nothing was sent")


SCENARIOS[-1]["check"] = _check


# U2 ------------------------------------------------------------------------
@scenario("twl_update_install", "twl", "dsi", card_twl, settings=SETTINGS_SERVER, prep=update_server(SELF_DSI),
          args=TOOLS_ARGS,
          desc="Check for Updates: the server offers 9.9.0; what changed is shown, the TWiLight file is checked "
               "and put over the running copy (kept as .bak); checking again downloads nothing")
def _(s):
    s.boot()
    check_update(s).until("ask3 Update available", 20000).shot("update_available").press("A")
    s.until("msg Updated", 20000).shot("updated").press("A")
    check_update(s).until("ask3 Update available", 20000).press("A")
    s.until("msg Already downloaded", 20000).shot("already").press("A")
    return s.exit()


def _check(c):
    c.exit_ok()
    check_update_list(c)
    c.shot_text("update_available", r"What's new in 9\.9\.0")
    c.shot_text("update_available", r"Faster checks on big cards")
    c.shot_text("update_available", r"DS Medic 9\.9\.0 is out \(2027-01-15\)")
    c.shot_text("update_available", r"/_nds/DSMedic\.nds")
    c.shot_text("updated", r"is installed at /_nds/DSMedic\.nds and checked")
    c.shot_text("updated", r"Exit and start DS Medic again")
    c.ok(card_bytes(c, SELF_DSI) == update_files()["twl"], "the card's DS Medic is now the new TWiLight file")
    c.ok(card_bytes(c, SELF_DSI + ".bak") == OLD_SELF, "the old copy is kept as DSMedic.nds.bak")
    c.file(SELF_DSI + ".dmtmp", present=False)
    log = install_log(c)
    c.ok(re.search(r"dsmedic 9\.9\.0 -> /_nds/DSMedic\.nds: installed", log), "install_log.txt: installed")
    c.ok(re.search(r"dsmedic 9\.9\.0 -> /_nds/DSMedic\.nds: already there", log), "install_log.txt: already there")
    c.ok("counter" not in log, "a small server at home is not asked to count")
    check_tool_gets(c, ["update.txt", "update/DSMedic_TWL.nds", "update.txt"])
    c.wifi(["on", "get update.txt", "get update/DSMedic_TWL.nds", "off", "on", "get update.txt", "off"])


SCENARIOS[-1]["check"] = _check


# U3 ------------------------------------------------------------------------
@scenario("twl_update_bad", "twl", "dsi", card_twl, settings=SETTINGS_SERVER, prep=update_server(SELF_DSI),
          args=TOOLS_ARGS + ["--tools-bad", "DSMedic_TWL.nds"],
          desc="Check for Updates: the download arrives damaged twice; its SHA-1 differs, so the running copy stays")
def _(s):
    s.boot()
    check_update(s).until("ask3 Update available", 20000).press("A")
    s.until("msg Not updated", 20000).shot("not_updated").press("A")
    return s.exit()


def _check(c):
    c.exit_ok()
    c.shot_text("not_updated", r"SHA-1 differs")
    c.shot_text("not_updated", r"this version of DS Medic stays")
    c.ok(card_bytes(c, SELF_DSI) == OLD_SELF, "the card's DS Medic is unchanged")
    c.file(SELF_DSI + ".bak", present=False)
    c.file(SELF_DSI + ".dmtmp", present=False)


SCENARIOS[-1]["check"] = _check


# U4 ------------------------------------------------------------------------
@scenario("flash_dslite_update_save", "flash", "dslite", card_r4, basic=True, settings=SETTINGS_SERVER,
          prep=update_server(SELF_DS), args=TOOLS_ARGS,
          desc="Check for Updates on a flashcart: the Flashcart file is saved in DSMedic/Downloads (Y), the "
               "running copy is left alone")
def _(s):
    s.boot()
    check_update(s).until("ask3 Update available", 20000).shot("update_available").press("Y")
    s.until("msg Saved", 20000).shot("saved").press("A")
    return s.exit()


def _check(c):
    c.exit_ok()
    c.shot_text("update_available", r"/DSMedic\.nds")
    c.ok(card_bytes(c, "DSMedic/Downloads/DSMedic_Flashcart.nds") == update_files()["flashcart"],
         "DSMedic/Downloads/DSMedic_Flashcart.nds is the new Flashcart file")
    c.ok(card_bytes(c, SELF_DS) == OLD_SELF, "the running copy is unchanged")
    c.shot_text("saved", r"Copy it over your DS Medic file")
    check_tool_gets(c, ["update.txt", "update/DSMedic_Flashcart.nds"])


SCENARIOS[-1]["check"] = _check


# U5 ------------------------------------------------------------------------
@scenario("twl_update_latest", "twl", "dsi", card_twl, settings=SETTINGS_SERVER,
          prep=update_server(SELF_DSI, version=VERSION), args=TOOLS_ARGS,
          desc="Check for Updates when the server has this version: up to date, nothing downloaded")
def _(s):
    s.boot()
    check_update(s).until("msg Up to date", 20000).shot("up_to_date").press("A")
    return s.exit()


def _check(c):
    c.exit_ok()
    check_update_list(c, VERSION)
    c.shot_text("up_to_date", r"You have the newest version: DS Medic " + re.escape(VERSION))
    c.ok(card_bytes(c, SELF_DSI) == OLD_SELF, "nothing changed")
    check_tool_gets(c, ["update.txt"])


SCENARIOS[-1]["check"] = _check


# U6 ------------------------------------------------------------------------
@scenario("flash_dslite_update_no_file", "flash", "dslite", card_r4, basic=True, settings=SETTINGS_SERVER,
          prep=update_server(SELF_DS, editions=("twl",)), args=TOOLS_ARGS,
          desc="Check for Updates on a flashcart when the server only has the TWiLight file: says so")
def _(s):
    s.boot()
    check_update(s).until("msg No file for this build", 20000).shot("no_file").press("A")
    return s.exit()


def _check(c):
    c.exit_ok()
    check_update_list(c, n=1)
    c.shot_text("no_file", r"DS Medic 9\.9\.0 is out, but the server does not have its Flashcart build")
    c.ok(card_bytes(c, SELF_DS) == OLD_SELF, "nothing changed")


SCENARIOS[-1]["check"] = _check


# ---------------------------------------------------------------------------
# Trouble on the way (--net-trouble): what is tried again, over which
# connection, and what DS Medic says when nothing helps

# N1 ------------------------------------------------------------------------
@scenario("twl_update_again", "twl", "dsi", card_twl, settings=SETTINGS_SERVER, prep=update_server(SELF_DSI),
          args=TOOLS_ARGS + ["--net-trouble", "refused,ok,cut,ok"],
          desc="Check for Updates: the server cannot be reached at first, then the download is cut off; each is "
               "tried again over the same connection, and the update is installed")
def _(s):
    s.boot()
    check_update(s).until("work again", 20000).wait(10).shot("again")
    s.until("ask3 Update available", 20000).press("A")
    s.until("work again", 20000).wait(10).shot("again_file")
    s.until("msg Updated", 20000).shot("updated").press("A")
    return s.exit()


def _check(c):
    c.exit_ok()
    c.shot_text("again", r"Trying again\.\.\.")
    c.shot_text("again_file", r"Trying again\.\.\.")
    c.shot_text("updated", r"is installed at /_nds/DSMedic\.nds and checked")
    c.wifi(["on", "no connection", "get update.txt: ok", "get update/DSMedic_TWL.nds: cut",
            "get update/DSMedic_TWL.nds: ok", "off"])
    c.ok(card_bytes(c, SELF_DSI) == update_files()["twl"], "the card's DS Medic is now the new TWiLight file")
    c.ok(card_bytes(c, SELF_DSI + ".bak") == OLD_SELF, "the old copy is kept")
    c.file(SELF_DSI + ".dmtmp", present=False)
    c.ok(install_log(c).count("DSMedic.nds: ") == 1, "install_log.txt has it once")


SCENARIOS[-1]["check"] = _check


# N2 ------------------------------------------------------------------------
@scenario("pico_update_reconnect", "pico", "dslite", card_pico, basic=True, settings=SETTINGS_SERVER,
          prep=update_server(SELF_DS), args=TOOLS_ARGS + ["--net-trouble", "dead,ok,silent,ok"],
          desc="Check for Updates on a DSpico: nobody takes the connection, and later nobody answers; each time a "
               "new Wi-Fi connection helps. The answer to \"Update?\" takes longer than a minute: the connection "
               "does not wait that long")
def _(s):
    s.boot()
    check_update(s).until("ask3 Update available", 20000).wait(61 * 60).shot("waited").press("A")
    s.until("msg Updated", 20000).shot("updated").press("A")
    return s.exit()


def _check(c):
    c.exit_ok()
    c.shot_text("waited", r"DS Medic 9\.9\.0 is out")
    c.shot_text("updated", r"is installed at /DSMedic\.nds and checked")
    get = "get update/DSMedic_DSpico.nds: "
    c.wifi(["on", "no connection", "off", "on", "get update.txt: ok", "off", "on", get + "silent", "off", "on",
            get + "ok", "off"])
    c.ok(card_bytes(c, SELF_DS) == update_files()["dspico"], "the card's DS Medic is now the new DSpico file")


SCENARIOS[-1]["check"] = _check


# N3 ------------------------------------------------------------------------
@scenario("twl_update_lid", "twl", "dsi", card_twl, settings=SETTINGS_SERVER, prep=update_server(SELF_DSI),
          args=TOOLS_ARGS,
          desc="Check for Updates: the lid is closed while DS Medic asks \"Update?\", which ends the connection; Update "
               "makes a new one. Checked again, \"Not now\" ends it at once")
def _(s):
    s.boot()
    check_update(s).until("ask3 Update available", 20000).add("lid close").wait(30).add("lid open").wait(5)
    s.press("A").until("msg Updated", 20000).press("A")
    check_update(s).until("ask3 Update available", 20000).press("B")
    return s.exit()


def _check(c):
    c.exit_ok()
    c.wifi(["on", "get update.txt", "off", "on", "get update/DSMedic_TWL.nds", "off", "on", "get update.txt", "off"])
    c.ok(card_bytes(c, SELF_DSI) == update_files()["twl"], "the card's DS Medic is now the new TWiLight file")


SCENARIOS[-1]["check"] = _check


# N4 ------------------------------------------------------------------------
@scenario("twl_update_gives_up", "twl", "dsi", card_twl, settings=SETTINGS_SERVER, prep=update_server(SELF_DSI),
          args=TOOLS_ARGS + ["--net-trouble", "refused,refused,refused,name,name,silent,silent,busy,busy,refused"],
          desc="Check for Updates when nothing helps: the server cannot be reached, its name cannot be looked up, it "
               "does not answer, it has a problem; DS Medic says which it was. B stops the next try")
def _(s):
    s.boot()
    for shot in ("not_reached", "no_name", "no_answer", "busy"):
        check_update(s).until("ask No update information", 20000).shot(shot).press("B")
    check_update(s).until("work again", 20000).press("B").until("msg Cancelled", 200).shot("cancelled").press("A")
    return s.exit()


def _check(c):
    c.exit_ok()
    c.shot_text("not_reached", r"The DS Medic server could not be reached\. Nothing was downloaded")
    c.shot_text("no_name", r"The DS Medic server's address could not be looked up \(DNS\)\.")
    c.shot_text("no_answer", r"The DS Medic server did not answer\.")
    c.shot_text("busy", r"The server has a problem right now \(error 503\)")
    c.shot_text("cancelled", r"Nothing was downloaded")
    c.wifi(["on", "no connection", "no connection", "off", "on", "no connection", "off"] +
           ["on", "no name", "off", "on", "no name", "off"] +
           ["on", "get update.txt: silent", "off", "on", "get update.txt: silent", "off"] +
           ["on", "get update.txt: busy", "get update.txt: busy", "off", "on", "no connection", "off"])
    c.ok(card_bytes(c, SELF_DSI) == OLD_SELF, "the card's DS Medic is unchanged")


SCENARIOS[-1]["check"] = _check


# N5 ------------------------------------------------------------------------
@scenario("twl_diag_again", "twl", "dsi", card_twl,
          settings=f"diagnostics=on\r\nask_after_tests=on\r\nlast_version={VERSION}\r\nserver={SERVER}\r\n",
          args=["--net-trouble", "refused,refused,ok,silent"],
          desc="A report that could not go out is tried again. One that went out but got no answer may have arrived: "
               "it waits on the card and goes with the next, never twice in a row")
def _(s):
    s.boot().simple("clock", "clock").upload_prompt("A").until("msg Diagnostics sent", 20000).press("A")
    s.simple("firmware", "firmware").upload_prompt("A").until("msg Not sent", 20000).shot("no_answer").press("A")
    s.simple("clock", "clock").upload_prompt("A").until("msg Diagnostics sent", 20000).shot("sent_both").press("A")
    return s.exit()


def _check(c):
    c.exit_ok()
    c.wifi(["on", "no connection", "no connection", "off", "on", "upload: ok", "off", "on", "upload: silent", "off",
            "on", "upload", "upload", "off"])
    c.shot_text("no_answer", r"The DS Medic server did not answer\. The report is saved on the card")
    c.shot_text("sent_both", r"2 reports were sent \(1 had been waiting\)")
    trig = [(json.loads(b).get("upload") or {}).get("trigger") for _, b in uploads(c.r.dir)]
    c.ok(trig == ["after-test:clock", "after-test:firmware", "after-test:firmware", "after-test:clock"],
         f"what went out, in order ({trig})")


SCENARIOS[-1]["check"] = _check


# N6 ------------------------------------------------------------------------
@scenario("twl_list_again", "twl", "dsi", card_twl, args=["--builtin-server", "http://dsmedic.example/",
                                                          "--builtin-key", SERVER_KEY, "--fixes", FIXES_ONLINE,
                                                          "--net-trouble", "closed,cut,ok,busy,ok"],
          desc="The fixes list from the built-in server: no answer, then half of one, then the list. The next time an "
               "error page comes first. Each time it is asked for again, and nothing is said about it")
def _(s):
    s.boot()
    repair_from_menu(s)
    online_check(s, "online_detail", "Fixes list updated", "updated")
    online_check(s, "online_detail", "Fixes list updated", "updated_again")
    s.until("repair list").press("B")
    return s.exit()


def _check(c):
    c.exit_ok()
    get = "get fixes.txt: "
    c.wifi(["on", get + "closed", get + "cut", get + "ok", "off", "on", get + "busy", get + "ok", "off"])
    c.ok(card_bytes(c, "DSMedic/fixes.txt") == open(FIXES_ONLINE, "rb").read(), "the list is on the card, whole")


SCENARIOS[-1]["check"] = _check


# ---------------------------------------------------------------------------
# Send Feedback: the on-screen keyboard, the review, the server, the QR code
# for a GitHub issue and the copy on the card

# src/app/ui/keyboard.c: ten 25 px cells from x=3, rows 31 px apart from y=21 (row 3 of the letters starts with
# Shift; row 4 is #+=/ABC (2 cells), Space (4), ?, Del, Done (2))
KB_LAYERS = [["1234567890", "qwertyuiop", "asdfghjkl'", "zxcvbnm,."],
             ["1234567890", "!@#$%&*()-", "_=+/\\:;\"'|", "<>[]{}~^,."]]
KB_SHIFT, KB_LAYER, KB_SPACE, KB_QUESTION, KB_DEL, KB_DONE = (3, 0, 1), (4, 0, 2), (4, 2, 4), (4, 6, 1), \
    (4, 7, 1), (4, 8, 2)


def kb_xy(row, cell, cells=1):
    return 3 + cell * 25 + (cells * 25 - 1) // 2, 21 + row * 31 + 14


def kb_tap(s, key):
    return s.tap(*kb_xy(*key))


def kb_type(s, text):
    """Types text by tapping keys: Shift before a capital, #+= / ABC to change layers."""
    layer = 0
    for ch in text:
        if ch == " ":
            kb_tap(s, KB_SPACE)
            continue
        if ch == "?":
            kb_tap(s, KB_QUESTION)
            continue
        c = ch.lower() if ch.isalpha() else ch
        where = None
        for lay in (layer, 1 - layer):
            for r, row in enumerate(KB_LAYERS[lay]):
                if c in row:
                    where = (lay, r, row.index(c) + (1 if lay == 0 and r == 3 else 0))
                    break
            if where:
                break
        assert where, f"no key for {ch!r}"
        if where[0] != layer:
            kb_tap(s, KB_LAYER)
            layer = where[0]
        if ch.isupper():
            kb_tap(s, KB_SHIFT)
        s.tap(*kb_xy(where[1], where[2]))
    if layer:
        kb_tap(s, KB_LAYER)
    return s


def feedback_posts(c):
    return [(h, b) for h, b in uploads(c.r.dir) if h.startswith("POST ") and " /dsmedic/feedback " in h]


def no_private(c, text, what):
    text = text.replace("github.com/snakeyfr/DSMedic", "github.com/(project)")  # the project's page is public
    for p in DIAG_PRIVATE:
        m = re.search(p, text)
        c.ok(m is None, f"{what}: holds no /{p}/" + (f" (found '{text[max(0, m.start() - 30):m.end() + 30]}')"
                                                     if m else ""))


def feedback_file(c, name="feedback_0001.txt"):
    p = os.path.join(c.r.card, "DSMedic", "feedback", name)
    return open(p, encoding="utf-8", errors="replace").read() if os.path.exists(p) else None


FB_TEXT = "Touch test stops at 10s? Can't finish it (DSi XL) - 100% repeatable!"


# F1 ------------------------------------------------------------------------
@scenario("twl_feedback_send", "twl", "dsi", card_twl, settings=SETTINGS_SERVER,
          desc="Send Feedback: a problem rated 4 of 5, typed on the keyboard (stylus, D-pad, Shift, symbols, "
               "delete), with the test results; the review shows it and it is sent to the server as JSON with "
               "nothing private in it")
def _(s):
    s.boot().simple("firmware", "firmware")  # diagnostics are off: no "Upload info?"
    s.menu("feedback").until("Send Feedback").shot("kinds").press("A")
    s.until("How is DS Medic?").shot("rating").press("DOWN").press("A")
    s.until("keyboard").shot("keyboard_empty")
    # the D-pad and A type a key, B deletes it
    s.press("RIGHT").press("A").press("B")
    kb_type(s, FB_TEXT).shot("keyboard_typed")
    kb_tap(s, KB_DONE)
    s.until("ask Add test results?").shot("add_results").press("A")
    s.until("ask3 Send Feedback").shot("review").press("A")
    s.until("msg Thank you", 20000).shot("thanks").press("A")
    s.until("DS Medic")
    return s.exit()


def _check(c):
    c.exit_ok()
    c.shot_text("kinds", r"Report a problem")
    c.shot_text("rating", r"Skip the rating")
    c.shot_text("keyboard_empty", r"What went wrong\?")
    c.shot_text("keyboard_empty", r"0/280")
    c.shot_text("keyboard_typed", re.escape(FB_TEXT[:30]))
    c.shot_text("keyboard_typed", f"{len(FB_TEXT)}/280")
    c.shot_text("add_results", r"Add how the \d+ tests? you ran ended")
    c.shot_text("review", r"Problem")
    c.shot_text("review", re.escape("Can't finish it"))
    c.shot_text("review", r"A: send it to your own server \(diag\.example\)")
    c.shot_text("review", r"Also sent: DS Medic " + re.escape(VERSION))
    c.shot_text("review", r"are hidden", present=False)
    c.shot_text("thanks", r"Feedback ID: SIM-\d+")
    posts = feedback_posts(c)
    c.ok(len(posts) == 1, f"one feedback POST (got {len(posts)})")
    c.ok(not [h for h, _ in uploads(c.r.dir) if " /dsmedic/upload " in h], "no diagnostics report was sent")
    if not posts:
        return
    head, body = posts[0]
    check_post(c, head, body, path="/dsmedic/feedback")
    try:
        j = json.loads(body)
    except Exception as e:
        c.ok(False, f"feedback is JSON ({e})")
        return
    fb, dev, app = j.get("feedback") or {}, j.get("device") or {}, j.get("app") or {}
    c.ok(j.get("schema") == "dsmedic-feedback/1", "schema dsmedic-feedback/1")
    c.ok(app.get("version") == VERSION and app.get("edition") == "TWiLight", f"app: {app}")
    c.ok(fb.get("kind") == "problem" and fb.get("rating") == 4, f"kind problem, rating 4 ({fb})")
    c.ok(fb.get("text") == FB_TEXT, f"the text as typed ({fb.get('text')!r})")
    c.ok(dev.get("mode") == "DSi" and dev.get("model") and dev.get("system_version"), f"device: {dev}")
    c.ok(set(dev) == {"model", "system_version", "mode", "flashcart"}, f"no other device facts ({sorted(dev)})")
    res = j.get("results") or []
    c.ok(any(r.get("id") == "firmware" for r in res), "the results hold the firmware check")
    c.ok(all(set(r) == {"id", "status", "score"} and r.get("status") in ("PASS", "INFO", "WARN", "FAIL", "SKIP")
             for r in res), "each result is id, status and score only")
    no_private(c, json.dumps(j), "feedback")
    c.ok("serial" not in body.decode(errors="replace"), "no serial number")
    c.ok(feedback_file(c) is None, "nothing saved on the card (it was sent)")


SCENARIOS[-1]["check"] = _check


# F2 ------------------------------------------------------------------------
FB_IDEA = "Please add a test for the OldRouter wifi speed"  # the DS-mode Wi-Fi connection saved in the firmware


@scenario("pico_dslite_feedback_no_server", "pico", "dslite", card_pico, basic=True,
          desc="Send Feedback with no server on a DS Lite: an idea without a rating; the Wi-Fi name typed in it "
               "is hidden; a QR code opens a new GitHub issue, then it is saved on the card")
def _(s):
    s.boot().menu("feedback").until("Send Feedback").press("DOWN").press("A")
    s.until("How is DS Medic?")
    for _ in range(5):
        s.press("DOWN")
    s.press("A")
    s.until("keyboard")
    kb_type(s, FB_IDEA)
    s.press("START")
    s.until("ask3 Send Feedback").shot("review").press("A")
    s.until("qr").shot("issue_qr").press("B")
    s.until("ask Send Feedback").shot("after_qr").press("B")
    s.until("ask3 Send Feedback").press("Y")
    s.until("msg Feedback saved").shot("saved").press("A")
    s.until("DS Medic")
    return s.exit()


def _check(c):
    c.exit_ok()
    c.shot_text("review", r"This copy of DS Medic has no server built in")
    c.shot_text("review", r"Names, networks and serial numbers in it are hidden")
    c.shot_text("review", r"Please add a test for the \(hidden\) wifi speed")
    c.shot_text("review", r"OldRouter", present=False)
    c.shot_text("review", r"Add test results", present=False)
    c.shot_text("issue_qr", r"new issue on DS Medic's GitHub page")
    c.shot_text("after_qr", r"Did your phone open the new issue\?")
    c.shot_text("saved", r"DSMedic/feedback/feedback_0001\.txt")
    c.shot_text("saved", r"open github\.com/snakeyfr/DSMedic/issues/new on")
    c.ok(not uploads(c.r.dir), "nothing was sent")
    text = decode_qr(c, "issue_qr")
    if text is not None:
        start = "https://github.com/snakeyfr/DSMedic/issues/new?title=Feedback%3A+Idea+%28DS+Medic+" + VERSION
        c.ok(text.startswith(start), f"the QR code opens a new issue ({text[:90]!r})")
        q = urllib.parse.parse_qs(urllib.parse.urlsplit(text).query)
        body = (q.get("body") or [""])[0]
        c.ok(body.startswith("Please add a test for the (hidden) wifi speed\n\n---\n"), f"issue body ({body!r})")
        c.ok("Nintendo DS Lite, DS mode" in body and "Rating" not in body and "Tests:" not in body,
             "the body names the console, no rating and no tests")
        no_private(c, urllib.parse.unquote_plus(text), "QR code")
    f = feedback_file(c)
    c.ok(f is not None, "DSMedic/feedback/feedback_0001.txt")
    if f:
        c.ok(f.startswith("DS Medic feedback\n"), "the copy starts with its title")
        for want in ("Kind: Idea", "Rating: not given", "Please add a test for the (hidden) wifi speed",
                     "Console: Nintendo DS Lite, DS mode", "Test results: not included",
                     "github.com/snakeyfr/DSMedic/issues/new"):
            c.ok(want in f, f"the copy holds {want!r}")
        no_private(c, f, "the copy")


SCENARIOS[-1]["check"] = _check


# F3 ------------------------------------------------------------------------
@scenario("twl_feedback_server_down", "twl", "dsi", card_twl, settings=SETTINGS_SERVER, args=["--server-fail"],
          desc="Send Feedback when the server does not answer: a copy is saved on the card and the review comes "
               "back; Edit, then SELECT leaves the keyboard with the text kept")
def _(s):
    s.boot().menu("feedback").until("Send Feedback").press("DOWN").press("DOWN").press("A")
    s.until("How is DS Medic?").press("A")
    s.until("keyboard")
    kb_type(s, "The NAND page is hard to read")
    kb_tap(s, KB_DONE)
    s.until("ask3 Send Feedback").press("A")
    s.until("msg Not sent", 20000).shot("not_sent").press("A")
    s.until("ask3 Send Feedback").shot("review_again").press("B")
    s.until("keyboard").shot("kept").press("SELECT")
    s.until("How is DS Medic?").press("B")
    s.until("Send Feedback").press("B")
    s.until("DS Medic")
    return s.exit()


def _check(c):
    c.exit_ok()
    c.shot_text("not_sent", r"The DS Medic server did not answer")
    c.shot_text("not_sent", r"DSMedic/feedback/feedback_0001\.txt")
    c.shot_text("kept", r"The NAND page is hard to read")
    posts = feedback_posts(c)
    c.ok(len(posts) == 1, f"it tried once (got {len(posts)})")
    f = feedback_file(c)
    c.ok(f is not None and "Kind: Confusing" in f and "Rating: 5 of 5" in f and "The NAND page is hard to read" in f,
         "the copy on the card")


SCENARIOS[-1]["check"] = _check


# ---------------------------------------------------------------------------
# The DS Medic server built into the app: everything goes to it encrypted, and
# only its own answers count

BUILTIN = ["--builtin-server", "http://dsmedic.example/", "--builtin-key", SERVER_KEY]


def device_id_of(token):
    """The device ID in the reports of the console with this token (hex): server/PROTOCOL.md."""
    h = hashlib.sha512(b"DSMedic device v2" + bytes.fromhex(token)).hexdigest().upper()
    return "-".join(h[i:i + 4] for i in range(0, 16, 4))


def report_of(c, req, what, **facts):
    op, body = req
    c.ok(op == "upload", f"{what}: an upload ({op})")
    j = check_payload(c, body, what, **facts)
    return j if isinstance(j, dict) else {}


# S1 ------------------------------------------------------------------------
@scenario("twl_server_first_start", "twl", "dsi", card_twl, settings=None, args=BUILTIN + ["--server-deleted", "2"],
          desc="First start with the built-in server: the question says where reports go; two reports are sent "
               "encrypted; Settings > Diagnostics shows where the data goes, what a report holds, and deletes "
               "this console's data on the server and on the card")
def _(s):
    s.consent("A").until("DS Medic")
    s.simple("firmware", "firmware").upload_prompt("A", "upload_prompt")
    s.until("msg Diagnostics sent", 20000).shot("sent").press("A")
    s.menu("diag").until("ask Send Diagnostics").shot("send_confirm").press("A")
    s.until("msg Diagnostics sent", 20000).press("A")
    diag_settings(s, 2).until("msg Where your data goes").shot("where").press("A")
    s.until("Diagnostics").press("DOWN").shot("menu").press("A").until("data").shot("view_data").press("B")
    s.until("Diagnostics").press("DOWN").press("A").until("ask Delete my data").shot("delete_ask").press("A")
    s.until("msg Deleted", 20000).shot("deleted").press("A")
    s.until("Diagnostics").press("B").until("Settings").press("B")
    return s.exit()


def _check(c):
    c.exit_ok()
    c.shot_text("consent", r"This app will collect basic diagnostic data to help improve our app")
    c.shot_text("consent", r"It is never shared or used against you\.")
    c.shot_text("consent", r"Nothing is sent until you say so\. It goes encrypted to the DS Medic server, which "
                           r"deletes it after 180 days\.")
    c.shot_text("consent", r"Online, it also looks for features unlocked for this console\. See Settings\.")
    c.shot_text("consent", r"Model, system version, serial number")
    c.shot_text("consent", r"Encrypted\. Deleted after 180 days")
    c.shot_text("send_confirm", r"go encrypted to the DS Medic server over your saved Wi-Fi")
    c.shot_text("where", r"Reports you send go encrypted to the DS Medic server and are deleted after 180 days")
    c.shot_text("where", r"Its address: dsmedic\.example")
    c.shot_text("where", r"Reports sent: 2, waiting here: 0")
    c.shot_text("menu", r"Diagnostics: ON.*Ask after tests: ON.*Where your data goes.*View data.*Delete my data")
    c.shot_text("view_data", r"TW1234567890")
    c.shot_text("delete_ask", r"every report this console sent to the server")
    c.shot_text("deleted", r"Deleted: 2 reports on the server, and what was on this card")
    req = sealed(c, want=["upload", "upload", "forget"])
    ids = set()
    for i, r in enumerate(req[:2]):
        j = report_of(c, r, f"report {i + 1}", serial="TW1234567890", sysver="1.4.5U",
                      trigger="menu" if i else "after-test:firmware")
        ids.add((j.get("device") or {}).get("id"))
    token = req[2][1].decode() if len(req) > 2 else ""
    c.ok(re.fullmatch(r"[0-9a-f]{64}", token) is not None, "the request to delete holds the token only")
    if re.fullmatch(r"[0-9a-f]{64}", token):
        c.ok(ids == {device_id_of(token)}, f"both reports have the device ID that belongs to it ({ids})")
        c.ok(not any(token in b.decode(errors="replace") for _, b in req[:2]), "no report holds the token")
    st = settings_of(c)
    c.ok("diagnostics=on" in st and "told_server=yes" in st, "settings.ini: diagnostics on, told where reports go")
    c.ok("uploads=0" in st, "settings.ini: no reports sent any more")
    c.ok(token[:16] not in st if token else False, "the token is not on the card")
    c.ok(not outbox_of(c), "no report waits on the card")
    c.file("DSMedic/diagnostics_last.json", present=False)
    c.card_text("DSMedic/diag_log.txt", r"deleted 2 reports on the server and 0 waiting on the card")


SCENARIOS[-1]["check"] = _check


# S2 ------------------------------------------------------------------------
SECRET = "00112233445566778899aabbccddeeff"
SETTINGS_120 = ("diagnostics=on\r\nask_after_tests=on\r\ntheme=console\r\nsimple_view=no\r\nlast_version=1.2.0\r\n"
                f"uploads=0\r\nreports=2\r\ndevice_secret={SECRET}\r\n")


def old_device_id(mac, console_type):
    """The device ID DS Medic 1.2.0 made."""
    h = hashlib.sha1(b"DSMedic device id v1" + bytes.fromhex(SECRET) + mac + bytes([console_type])).hexdigest().upper()
    return "-".join(h[i:i + 4] for i in range(0, 16, 4))


OLD_ID = {"dsi": old_device_id(bytes.fromhex("0009BF123456"), 0x57),  # the simulated consoles' MAC address
          "dslite": old_device_id(bytes.fromhex("0009BF123456"), 0x20)}


def waiting_reports(profile, n):
    """prep: n reports that DS Medic 1.2.0 left waiting on the card, as it had no server."""
    def prep(ctx):
        for i in range(1, n + 1):
            doc = {"schema": "dsmedic-diag/1", "app": {"name": "DS Medic", "version": "1.2.0", "edition": "TWiLight"},
                   "upload": {"trigger": f"after-test:old{i}", "sequence": i},
                   "device": {"id": OLD_ID[profile], "serial": None, "model": "Nintendo DSi", "mode": "DSi"},
                   "results": []}
            put(ctx["card"], f"DSMedic/outbox/report_{i:05d}.json", json.dumps(doc).encode())
    return prep


@scenario("twl_server_after_update", "twl", "dsi", card_twl, settings=SETTINGS_120, args=BUILTIN, args2=BUILTIN,
          prep=waiting_reports("dsi", 2),
          desc="Updated from 1.2.0, which had no server, with two reports waiting: DS Medic says once where they "
               "go now; they are sent with the next one, all under the new device ID; the next start does not ask")
def _(s):
    s.until("ask3 Diagnostics").shot("notice").press("A")
    s.until("msg What's new in " + VERSION).press("A").until("msg What goes online").press("A")
    s.simple("firmware", "firmware").upload_prompt("A")
    s.until("msg Diagnostics sent", 20000).shot("sent_all").press("A")
    return s.exit()


def _second(s):
    s.boot()
    return s.exit()


SCENARIOS[-1]["script2"] = _second


def _check(c):
    c.exit_ok()
    first = c.r.first
    c.shot_text("notice", r"DS Medic has its own server now\. Reports you choose to send go to it encrypted, and are "
                          r"deleted after 180 days", run=first)
    c.shot_text("notice", r"2 reports are waiting on this card\. Send them with your next one\?", run=first)
    c.shot_text("notice", r"A: Yes, with the next one.*Y: No, delete them.*B: Turn diagnostics off", run=first)
    c.shot_text("sent_all", r"3 reports were sent \(2 had been waiting\)", run=first)
    req = sealed(c, run=first, want=["upload"] * 3)
    docs = [json.loads(b) for _, b in req]
    c.ok([(d.get("upload") or {}).get("trigger") for d in docs] == ["after-test:old1", "after-test:old2",
                                                                    "after-test:firmware"], "the oldest first")
    ids = {(d.get("device") or {}).get("id") for d in docs}
    c.ok(len(ids) == 1 and OLD_ID["dsi"] not in ids, f"all with the new device ID ({ids}, 1.2.0's was {OLD_ID['dsi']})")
    c.ok(not outbox_of(c), "no report waits on the card")
    c.ok("told_server=yes" in settings_of(c) and "uploads=3" in settings_of(c), "settings.ini: told once, 3 sent")
    c.ok(not uploads(c.r.dir), "the second start sent nothing")


SCENARIOS[-1]["check"] = _check


# S3 ------------------------------------------------------------------------
@scenario("pico_server_after_update_delete", "pico", "dslite", card_pico, basic=True, settings=SETTINGS_120,
          args=BUILTIN, args2=BUILTIN, prep=waiting_reports("dslite", 1),
          desc="The same on a DS Lite with one report waiting: \"No, delete it\"; diagnostics stay on")
def _(s):
    s.until("ask3 Diagnostics").shot("notice").press("Y")
    s.until("msg What's new in " + VERSION).press("A").until("msg What goes online").press("A").until("DS Medic")
    return s.exit()


def _second(s):
    s.boot().simple("firmware", "firmware").upload_prompt("B")
    return s.exit()


SCENARIOS[-1]["script2"] = _second


def _check(c):
    c.exit_ok()
    c.shot_text("notice", r"1 report is waiting on this card\. Send it with your next one\?", run=c.r.first)
    c.ok(not outbox_of(c), "the waiting report was deleted")
    st = settings_of(c)
    c.ok("diagnostics=on" in st and "told_server=yes" in st, "settings.ini: diagnostics on, told where reports go")
    c.ok(not uploads(c.r.first.dir) and not uploads(c.r.dir), "nothing was sent")


SCENARIOS[-1]["check"] = _check


# S4 ------------------------------------------------------------------------
@scenario("twl_server_after_update_optout", "twl", "dsi", card_twl, settings=SETTINGS_120, args=BUILTIN,
          desc="The same with nothing waiting: Opt out")
def _(s):
    s.until("ask Diagnostics").shot("notice").press("B")
    s.until("msg What's new in " + VERSION).press("A").until("msg What goes online").press("A")
    s.simple("firmware", "firmware")  # no "Upload info?"
    return s.exit()


def _check(c):
    c.exit_ok()
    c.shot_text("notice", r"DS Medic has its own server now")
    c.shot_text("notice", r"As before, nothing is sent until you say so")
    st = settings_of(c)
    c.ok("diagnostics=off" in st and "told_server=yes" in st, "settings.ini: opted out")
    c.ok(not uploads(c.r.dir), "nothing was sent")


SCENARIOS[-1]["check"] = _check


# S5 ------------------------------------------------------------------------
SETTINGS_ON = f"diagnostics=on\r\nask_after_tests=on\r\nlast_version={VERSION}\r\ntold_server=yes\r\n"


@scenario("twl_server_refuses", "twl", "dsi", card_twl, settings=SETTINGS_ON,
          args=BUILTIN + ["--server-status", "400", "--server-says", "The report is not complete."],
          args2=BUILTIN + ["--server-status", "503", "--server-says",
                           "The server has had enough for today. Try again tomorrow."],
          desc="The server refuses a report for good: it is deleted from the card and the user is told why. "
               "Another day it takes no more reports: that one waits on the card")
def _(s):
    s.boot().simple("firmware", "firmware").upload_prompt("A")
    s.until("msg Not sent", 20000).shot("refused").press("A")
    return s.exit()


def _second(s):
    s.boot().simple("clock", "clock").upload_prompt("A")
    s.until("msg Not sent", 20000).shot("enough").press("A")
    return s.exit()


SCENARIOS[-1]["script2"] = _second


def _check(c):
    c.exit_ok()
    c.shot_text("refused", r"The server could not use this report: The report is not complete\. It was deleted from "
                           r"the card", run=c.r.first)
    c.shot_text("enough", r"The server has had enough for today\. Try again tomorrow\. The report is saved on the card "
                          r"and will be sent the next time")
    sealed(c, run=c.r.first, want=["upload"])
    sealed(c, want=["upload"])
    c.ok(outbox_of(c) == ["report_00002.json"], f"only the second report waits on the card ({outbox_of(c)})")
    c.card_text("DSMedic/diag_log.txt", r"the server refused report_00001\.json, deleted: The report is not complete")


SCENARIOS[-1]["check"] = _check


# S5b -----------------------------------------------------------------------
@scenario("pico_server_blocked", "pico", "dslite", card_pico, basic=True, settings=SETTINGS_ON,
          args=BUILTIN + ["--server-outer", "403"], args2=BUILTIN,
          desc="A school's filter answers in the server's place: DS Medic says that this connection is blocked, and "
               "keeps the report, which goes out with the next one from another Wi-Fi")
def _(s):
    s.boot().simple("firmware", "firmware").upload_prompt("A")
    s.until("msg Not sent", 20000).shot("blocked").press("A")
    s.menu("tools").until("ask Install Tools").press("A").until("msg No tools list", 20000).shot("no_tools").press("A")
    return s.exit()


def _second(s):
    s.boot().simple("clock", "clock").upload_prompt("A").until("msg Diagnostics sent", 20000).shot("sent").press("A")
    return s.exit()


SCENARIOS[-1]["script2"] = _second


def _check(c):
    c.exit_ok()
    says = r"This Wi-Fi was blocked on the way to the server\. Try another Wi-Fi, or try again later\."
    c.shot_text("blocked", says + r" The report is", run=c.r.first)
    c.shot_text("no_tools", says, run=c.r.first)
    sealed(c, run=c.r.first, want=["upload", "get tools.txt"])
    sealed(c, want=["upload", "upload"])
    c.ok(not outbox_of(c), "nothing waits on the card any more")


SCENARIOS[-1]["check"] = _check


# S5c -----------------------------------------------------------------------
@scenario("twl_server_hotspot", "twl", "dsi", card_twl, settings=SETTINGS_ON, args=BUILTIN + ["--server-outer", "200"],
          desc="A hotspot's login page answers as if all were well: it is not believed, and the report waits")
def _(s):
    s.boot().simple("firmware", "firmware").upload_prompt("A")
    s.until("msg Not sent", 20000).shot("hotspot").press("A")
    return s.exit()


def _check(c):
    c.exit_ok()
    c.shot_text("hotspot", r"Another page answered instead of the server: this Wi-Fi may need a login first\. The report is")
    sealed(c, want=["upload"])
    c.ok(len(outbox_of(c)) == 1, f"the report waits on the card ({outbox_of(c)})")


SCENARIOS[-1]["check"] = _check


# S5d -----------------------------------------------------------------------
@scenario("dslite_own_server_blocked", "flash", "dslite", card_r4, basic=True,
          settings=SETTINGS_ON + "server=http://dsm.home:8080/\r\n", args=["--server-outer", "403"],
          desc="A server of the user's own, without a key, behind a filter: the filter's page is too big to keep, "
               "but its status says enough")
def _(s):
    s.boot().simple("firmware", "firmware").upload_prompt("A")
    s.until("msg Not sent", 20000).shot("filter").press("A")
    return s.exit()


def _check(c):
    c.exit_ok()
    c.shot_text("filter", r"This Wi-Fi was blocked on the way to the server\. Try another Wi-Fi, or try again later\.")
    c.ok(len(outbox_of(c)) == 1, f"the report waits on the card ({outbox_of(c)})")


SCENARIOS[-1]["check"] = _check


# S6 ------------------------------------------------------------------------
@scenario("twl_server_not_ours", "twl", "dsi", card_twl, settings=SETTINGS_ON,
          args=BUILTIN + ["--server-forged", "--fixes", FIXES_ONLINE], args2=BUILTIN + ["--server-outer", "302"],
          desc="Somebody else answers in the server's place: the answer is not used, the report stays on the "
               "card and the fixes list stays as it was. Then the login page of a hotspot answers")
def _(s):
    s.boot().simple("firmware", "firmware").upload_prompt("A")
    s.until("msg Not sent", 20000).shot("forged").press("A")
    s.menu("repair").until("msg Repair Mode").press("A").until("repair list")
    online_check(s, "online_detail", "Not updated", "forged_list")
    s.until("repair list").press("B")
    return s.exit()


def _second(s):
    s.boot().simple("clock", "clock").upload_prompt("A")
    s.until("msg Not sent", 20000).shot("hotspot").press("A")
    diag_settings(s, 4).until("ask Delete my data").press("A")
    s.until("msg Not deleted", 20000).shot("not_deleted").press("A")
    s.until("Diagnostics").press("B").until("Settings").press("B")
    return s.exit()


SCENARIOS[-1]["script2"] = _second


def _check(c):
    c.exit_ok()
    c.shot_text("forged", r"The answer did not come from the DS Medic server, so it was not used", run=c.r.first)
    c.shot_text("forged_list", r"The answer did not come from the DS Medic server, so it was not used", run=c.r.first)
    c.file("DSMedic/fixes.txt", present=False)
    c.shot_text("hotspot", r"Another page answered instead of the server: this Wi-Fi may need a login first\. The report is")
    c.shot_text("not_deleted", r"this Wi-Fi may need a login first\. Nothing was deleted\. Please try again")
    sealed(c, run=c.r.first, want=["upload", "get fixes.txt"])
    sealed(c, want=["upload", "forget"])
    c.ok(len(outbox_of(c)) == 2, f"both reports wait on the card ({outbox_of(c)})")


SCENARIOS[-1]["check"] = _check


# S7 ------------------------------------------------------------------------
OTHER_KEY = "de9edb7d7b7dc1b4d35b61c2ece435373f8343c85b78674dadfc7e146f882b4f"  # RFC 7748's Bob


@scenario("twl_server_new_key", "twl", "dsi", card_twl, settings=SETTINGS_ON,
          args=["--builtin-server", "http://dsmedic.example/", "--builtin-key", OTHER_KEY],
          args2=BUILTIN + ["--server-cut"],
          desc="The server has another key than this DS Medic knows: it says to get a newer one, and Check for "
               "Updates opens the releases page on the phone instead. Then an answer stops halfway")
def _(s):
    s.boot().menu("diag").until("ask3 Send Diagnostics").shot("no_tests").press("Y")  # basic info only
    s.until("ask Send Diagnostics").press("A")
    s.until("msg Not sent", 20000).shot("other_key").press("A")
    check_update(s).until("ask No update information", 20000).shot("other_key_update").press("A")
    s.until("qr").shot("other_key_qr").press("B").until("DS Medic")
    return s.exit()


def _second(s):
    s.boot().menu("diag").until("ask3 Send Diagnostics").press("Y").until("ask Send Diagnostics").press("A")
    s.until("msg Not sent", 20000).shot("cut_off").press("A")
    return s.exit()


SCENARIOS[-1]["script2"] = _second


def _check(c):
    c.exit_ok()
    c.shot_text("other_key", r"The server needs a newer DS Medic: get it on the GitHub page", run=c.r.first)
    c.shot_text("other_key_update", r"The server needs a newer DS Medic: get it on the GitHub page\. Nothing was "
                                    r"downloaded\. The releases page on your phone lists every version too", run=c.r.first)
    c.shot_text("other_key_qr", r"releases page", run=c.r.first)
    c.shot_text("cut_off", r"The connection was cut off")
    c.ok(len(outbox_of(c)) == 2, f"both reports wait on the card ({outbox_of(c)})")
    c.ok(not uploads(c.r.first.dir), "the server could not open the first request")


SCENARIOS[-1]["check"] = _check


# S8 ------------------------------------------------------------------------
@scenario("twl_server_own_key", "twl", "dsi", card_twl, args=["--builtin-server", "http://dsmedic.example/",
                                                               "--builtin-key", OTHER_KEY],
          settings=SETTINGS_ON + f"server=http://dsm.home:8080/\r\nserver_key={SERVER_KEY}\r\n",
          desc="A server of one's own with its key in settings.ini: requests go to it, encrypted for it")
def _(s):
    s.boot().simple("firmware", "firmware").upload_prompt("A")
    s.until("msg Diagnostics sent", 20000).press("A")
    diag_settings(s, 2).until("msg Where your data goes").shot("where").press("A")
    s.until("Diagnostics").press("B").until("Settings").press("B")
    return s.exit()


def _check(c):
    c.exit_ok()
    c.shot_text("where", r"Reports you send go encrypted to your own server \(dsm\.home\), as set in "
                         r"DSMedic/settings\.ini")
    c.shot_text("where", r"Encrypted, to your own server")
    sealed(c, want=["upload"])
    c.ok("\r\nHost: dsm.home:8080\r\n" in uploads(c.r.dir)[0][0] + "\r\n", "it went to dsm.home:8080")
    c.ok(f"server_key={SERVER_KEY}" in settings_of(c), "settings.ini keeps the key")


SCENARIOS[-1]["check"] = _check


# S9 ------------------------------------------------------------------------
@scenario("twl_server_bad_key", "twl", "dsi", card_twl, args=BUILTIN,
          settings=SETTINGS_ON + f"server=http://dsm.home:8080/\r\nserver_key={SERVER_KEY[:-1]}\r\n",
          desc="A server_key with a digit missing: DS Medic says so and sends nothing, neither unencrypted nor to "
               "the built-in server")
def _(s):
    s.boot().simple("firmware", "firmware").upload_prompt("A")
    s.until("msg Not sent", 20000).shot("bad_key").press("A")
    s.menu("tools").until("msg Install Tools").shot("tools_bad_key").press("A")
    s.menu("updates").until("ask Check for Updates").shot("updates_bad_key").press("B")
    diag_settings(s, 4).until("ask Delete my data").shot("delete_card").press("A")
    s.until("msg Deleted").shot("deleted_card").press("A")
    s.until("Diagnostics").press("B").until("Settings").press("B")
    return s.exit()


def _check(c):
    c.exit_ok()
    for n in ("bad_key", "tools_bad_key", "updates_bad_key"):
        c.shot_text(n, r"The server_key in DSMedic/settings\.ini is not valid: it has 64 characters")
    c.shot_text("delete_card", r"only this card can be cleaned")
    c.shot_text("deleted_card", r"The reports on this card are deleted")
    c.ok(not uploads(c.r.dir), "nothing was sent")
    c.ok(not outbox_of(c), "the waiting report was deleted")


SCENARIOS[-1]["check"] = _check


# S10 -----------------------------------------------------------------------
LINKS = """
[link]
id = twilight
name = TWiLight Menu++
url = https://github.com/DS-Homebrew/TWiLightMenu/releases/latest
fixes = TWiLight main menu
about = The menu that starts games and homebrew. It comes as an archive that a PC has to unpack onto the card.

[link]
id = unlaunch-guide
name = Unlaunch (the official guide)
url = https://dsi.cfw.guide/installing-unlaunch.html
console = dsi
nand = yes
about = Starts homebrew when the DSi turns on. Follow the guide step by step.

[link]
id = pico-launcher
name = Pico Launcher
url = https://github.com/LNH-team/pico-launcher/releases/latest
card = DSpico
fixes = Pico Launcher
about = The DSpico's menu.
"""


def public_server(ctx):
    """prep: a server with tools, links, an update and a fixes list, like the public one."""
    tools_server(ctx)
    with open(os.path.join(ctx["out"], "server", "tools.txt"), "a") as f:
        f.write(LINKS)
    update_server(SELF_DSI)(ctx)


def public_server_and_backup(ctx):
    public_server(ctx)
    nand_backup(ctx)


@scenario("twl_server_lists", "twl", "dsi", card_twl, prep=public_server_and_backup, settings=SETTINGS_NAND,
          args=BUILTIN + TOOLS_ARGS + ["--fixes", FIXES_ONLINE, "--server-chunked"],
          desc="Everything read from the built-in server, in chunks: the tools list comes encrypted, a tool is "
               "installed, TWiLight Menu++ and the Unlaunch guide (after the NAND warning) open on the phone, "
               "then the fixes list and an update")
def _(s):
    s.boot()
    s.menu("tools").until("ask Install Tools").press("A")
    s.until("Install Tools", 20000)
    s.press("A").until("ask Install?").press("A").until("msg Installed", 20000).press("A")
    s.until("Install Tools")
    s.press("RIGHT").press("UP").press("UP")  # a page down is ten lines: to the first of the three links
    s.shot("link_twilight").press("A").until("qr").shot("qr_twilight").press("B")
    s.until("Install Tools").press("DOWN").shot("link_unlaunch").press("A")
    s.until("warning strong", 200000).shot("nand_warning").press("B")
    s.until("Install Tools").press("A").until("warning strong", 600).press("L+R+A")
    s.until("qr").shot("qr_unlaunch").press("B")
    s.until("Install Tools").press("DOWN").press("A").until("qr").shot("qr_pico").press("B")
    s.until("Install Tools").press("B")
    repair_from_menu(s)
    online_check(s, "online_detail", "Fixes list updated", "online_updated")
    s.until("repair list").press("B")
    check_update(s).until("ask3 Update available", 20000).shot("update").press("A")
    s.until("msg Updated", 40000).shot("updated").press("A")
    return s.exit()


def _check(c):
    c.exit_ok()
    c.ok(card_bytes(c, "GodMode9i.nds") == server_file(c, "godmode9i/GodMode9i.nds"), "GodMode9i.nds is the server's file")
    c.shot_text("link_twilight", r"Opens on your phone with a QR code")
    c.shot_text("qr_twilight", r"DS Medic cannot put it on the card itself")
    c.shot_text("link_unlaunch", r"EXPERIMENTAL: it changes the NAND\. Opens on your phone with a QR code")
    c.shot_text("nand_warning", r"Unlaunch \(the official guide\) changes the DSi's NAND, its internal storage\. If")
    c.shot_text("nand_warning", r"the DSi may never start again")
    c.shot_text("nand_warning", r"Never run it on a 3DS")
    c.shot_text("nand_warning", r"Its page opens on your phone")
    c.shot_text("qr_pico", r"goes on a flashcart's microSD card \(DSpico\), not on the DSi's SD card")
    for shot, url in (("qr_twilight", "https://github.com/DS-Homebrew/TWiLightMenu/releases/latest"),
                      ("qr_unlaunch", "https://dsi.cfw.guide/installing-unlaunch.html"),
                      ("qr_pico", "https://github.com/LNH-team/pico-launcher/releases/latest")):
        text = decode_qr(c, shot)
        if text is not None:
            c.ok(text == url, f"{shot} opens {url} (got {text!r})")
    c.shot_text("online_updated", r"Downloaded 1 tip")
    c.shot_text("update", r"DS Medic 9\.9\.0 is out")
    c.shot_text("updated", r"Exit and start DS Medic again")
    c.ok(card_bytes(c, SELF_DSI) == update_files()["twl"], "the running copy is the new version")
    sealed(c, want=["get tools.txt", "GET /tools/godmode9i/GodMode9i.nds", "get fixes.txt", "get update.txt",
                    "GET /update/DSMedic_TWL.nds", "updated"])
    c.ok(re.search(r"dsmedic 9\.9\.0 -> download counter: told", install_log(c)), "install_log.txt: the server was told")


SCENARIOS[-1]["check"] = _check


# S11 -----------------------------------------------------------------------
@scenario("pico_server_repair_link", "pico", "dslite", card_pico_broken, basic=True, prep=public_server,
          args=BUILTIN + TOOLS_ARGS,
          desc="Repair Mode on a DSpico: what is broken there comes from pages of its own, so DS Medic says where "
               "to find them and changes nothing")
def _(s):
    s.boot()
    repair_from_menu(s).press("A").until("repair detail").shot("files_detail").press("A")
    s.until("ask Get new files").press("A")
    s.until("msg Not repaired", 40000).shot("page").press("A")
    s.until("repair list").press("B")
    return s.exit()


def _check(c):
    c.exit_ok()
    c.shot_text("files_detail", r"Get new copies from the DS Medic server")
    c.shot_text("page", r"Pico Launcher fixes this, but DS Medic cannot put it on the card itself\. More > Install "
                        r"Tools has its page as a QR code")
    sealed(c, want=["get tools.txt"])
    c.ok(card_bytes(c, "_picoboot.nds") == b"\xff" * 0x400, "nothing on the card was changed")


SCENARIOS[-1]["check"] = _check


# S12 -----------------------------------------------------------------------
@scenario("pico_server_feedback", "pico", "dsi-dsmode", card_pico, basic=True, args=BUILTIN,
          desc="Send Feedback to the built-in server: encrypted, with nothing that names the console in it")
def _(s):
    s.boot().menu("feedback").until("Send Feedback").press("A")
    s.until("How is DS Medic?").press("A").until("keyboard")
    kb_type(s, "Works well on my DSpico")
    kb_tap(s, KB_DONE)
    s.until("ask3 Send Feedback").shot("review").press("A")
    s.until("msg Thank you", 20000).shot("thanks").press("A").until("DS Medic")
    return s.exit()


def _check(c):
    c.exit_ok()
    c.shot_text("review", r"A: send it encrypted to the DS Medic server over your saved Wi-Fi\. It is never shared or "
                          r"used against you")
    c.shot_text("thanks", r"Feedback ID: SIM-0001")
    req = sealed(c, want=["feedback"])
    if req:
        j = json.loads(req[0][1])
        c.ok((j.get("feedback") or {}).get("text") == "Works well on my DSpico", "the text as typed")
        c.ok(set(j.get("device") or {}) == {"model", "system_version", "mode", "flashcart"}, "no device ID or serial")
        no_private(c, json.dumps(j), "feedback")


SCENARIOS[-1]["check"] = _check


# ---------------------------------------------------------------------------
# The small things put right in 1.3.1


STATUS = (216, 0, 256, 54)   # the clock and the battery in the header
HEADER = (0, 0, 256, 54)


def same_area(c, a, b, area, same=True, what="header"):
    """The area looks the same in shots a and b (same=False: it does not)."""
    pa, pb = shot_area(c, a, *area), shot_area(c, b, *area)
    c.ok(pa is not None and pb is not None and (pa == pb) == same,
         f"{what} in shot {b} {'is the same as' if same else 'differs from'} the one in {a}")


# F1 ------------------------------------------------------------------------
@scenario("twl_results_scroll", "twl", "dsi", card_twl_damaged,
          desc="A Full Report with more than ten checks: both views of the results scroll, with the keys, a tap on a "
               "row and the scroll bar")
def _(s):
    s.boot().touch_all().display().wifi_scan()
    s.network()
    s.menu("report").until("ask Generate Full Report").press("B").until("msg Report saved", 400000).press("A")
    s.until("results").shot("plain_top")
    s.press("UP").until("results").shot("plain_end")                  # above the first is the last
    s.press("A").until("slots").press("B").until("results")
    s.press("LEFT").until("results").shot("plain_left").press("RIGHT").until("results")
    s.press("Y").until("results scores").shot("list_end")
    s.press("A").until("slots").press("B").until("results scores").shot("list_back")
    s.tap(100, 20 + 0 * 15 + 7).until("results scores").shot("list_tapped")  # a tap selects the row on screen...
    s.tap(100, 20 + 0 * 15 + 7).until("power").press("B")                    # ...and a second one opens it
    s.until("results scores").tap(253, 23).until("results scores").shot("list_bar")  # the scroll bar's top
    s.press("B")
    return s.exit()


def _check(c):
    c.exit_ok()
    for shot in ("list_end", "list_back"):                          # also after opening a check and coming back
        c.shot_text(shot, r"Full Report 12/12 100 Battery & Power .* 60 Setup Check FAIL Slot-1 / Slot-2 ")
        c.shot_text(shot, r"NAND Health", present=False)
    c.shot_text("list_tapped", r"Full Report 4/12 100 Battery & Power ")   # the row on the screen, not row 1 of the list
    c.shot_text("list_bar", r"Full Report 1/12 100 NAND Health ")
    c.shot_text("plain_top", r"Full Report 1/12 Internal memory ")
    c.shot_text("plain_top", r"Game card slots", present=False)
    c.shot_text("plain_end", r"Full Report 12/12 Battery .* Homebrew setup .* Fix the setup Game card slots ")
    c.shot_text("plain_left", r"Full Report 2/12 System settings ")


SCENARIOS[-1]["check"] = _check


# F2 ------------------------------------------------------------------------
@scenario("twl_status_bar", "twl", "dsi", card_twl,
          desc="The clock and the battery in the header keep up while a menu, a question or a message waits")
def _(s):
    s.boot().shot("menu_start").wait(3700).shot("menu_later")
    s.add("charger on").wait(70).shot("menu_charging")
    s.press("DOWN").until("DS Medic").press("UP").until("DS Medic").shot("menu_drawn_again")
    s.add("charger off").wait(70).shot("menu_unplugged")
    s.setting("diag").until("Diagnostics")
    s.press("DOWN").press("DOWN").press("DOWN").press("DOWN").press("A").until("ask Delete my data")
    s.shot("msg_start").wait(3700).shot("msg_later").press("B").until("Diagnostics").press("B").until("Settings")
    s.press("B")
    s.menu("exit").until("ask Exit").shot("ask_start").wait(3700).shot("ask_later").press("B")
    return s.exit()


def _check(c):
    c.exit_ok()
    for shot, t in (("menu_start", "10:00"), ("menu_later", "10:01"), ("msg_start", "10:01"), ("msg_later", "10:02"),
                    ("ask_start", "10:02"), ("ask_later", "10:03")):
        c.shot_text(shot, r"^ ?" + t)
    same_area(c, "menu_later", "menu_charging", STATUS, same=False, what="battery")
    same_area(c, "menu_later", "menu_unplugged", HEADER)
    # what is drawn on its own looks exactly like a header drawn whole, and nothing else on the screen changes
    same_area(c, "menu_charging", "menu_drawn_again", HEADER)
    for a, b in (("menu_start", "menu_later"), ("menu_later", "menu_charging"), ("msg_start", "msg_later"),
                 ("ask_start", "ask_later")):
        same_area(c, a, b, (0, 0, 216, 192), what="the screen left of the corner")
        same_area(c, a, b, (216, 54, 256, 192), what="the screen below the corner")


SCENARIOS[-1]["check"] = _check


# F3 ------------------------------------------------------------------------
@scenario("twl_privacy_switch", "twl", "dsi", card_twl,
          desc="IDs shown while the checks run, then hidden again: nothing private stays in the results or goes into "
               "a report; shown once more they are back")
def _(s):
    s.boot().menu("settings").until("Settings").press("A").until("Settings").press("B")   # privacy mode off
    s.simple("nand", "nand")
    s.simple("storage", "storage", "storage_shown")
    s.wifi_scan()
    s.network()
    s.menu("settings").until("Settings").press("A").until("Settings").shot("settings_on").press("B")   # on again
    s.menu("report").until("ask Generate Full Report").press("B").until("msg Report saved", 400000).press("A")
    s.until("results").press("B")
    s.menu("settings").until("Settings").press("A").until("Settings").press("B")   # off once more
    s.sysinfo()
    return s.exit()


def _check(c):
    c.exit_ok()
    c.shot_text("settings_on", r"Privacy mode: ON")
    c.report_saved()
    check_privacy(c, masked=True)
    c.text(r"HomeNet|CoffeeShop|192\.168\.|TW1234567890|SD serial \.+ [0-9A-F]{8}", "report", present=False)
    c.text(r"SD serial \.+ \(hidden\)", "report")
    c.text(r"IP address \.+ \(hidden\)", "report")
    c.text(r"Wi-Fi radio works: 7 network", "report")      # the results themselves stay
    c.text(r"Internet: FULL", "report")
    c.sec_text("Storage / SD Card", r"SD serial \.+ 12345678")
    c.sec_text("Wi-Fi Scan", r"Strongest \.+ HomeNet")
    c.sec_text("Network", r"IP address \.+ 192\.168\.1\.50")
    c.sec_text("Network", r"Gateway \.+ 192\.168\.1\.1")
    c.sec_text("NAND", r"Serial \.+ TW1234567890")
    c.sec_text("Storage", r"SD serial \.+ 12345678")
    c.sec_text("Wi-Fi", r"MAC address \.+ 00:09:BF:12:34:56")


SCENARIOS[-1]["check"] = _check


# F4 ------------------------------------------------------------------------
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


def _check(c):
    c.exit_ok()
    c.shot_text("nand_first", r"Unlaunch installed \(1\.8\)")
    c.shot_text("nand_first", r"1 installed, 1 OK, 0 damaged")
    c.shot_text("nand_stopped", r"INFO - Cancelled")
    c.shot_text("nand_stopped", r"/100|missing|damaged| Done ", present=False)
    c.status("nand", "INFO", summary=r"^Cancelled$")
    c.sec_text("NAND Health", r"Cancelled")
    c.shot_text("setup_after", r"not installed", present=False)
    c.sec_text("Setup Check", r"Unlaunch is|Unlaunch not", present=False)          # unknown: nothing is claimed
    c.shot_text("sysinfo_nand", r"Run NAND Health for partitions")
    c.sec_text("NAND", r"twln free|Unlaunch", present=False)


SCENARIOS[-1]["check"] = _check


# F4b -----------------------------------------------------------------------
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


def _check(c):
    c.exit_ok()
    c.shot_text("storage_first", r"File system is FAT32")
    c.shot_text("storage_stopped", r"INFO - Cancelled")
    c.shot_text("storage_stopped", r"/100|POOR", present=False)
    c.shot_text("menu_speed", r"Speed test Writes, checks and reads .*INFO Cancelled")
    for sec in ("storage", "speed", "memory"):
        c.status(sec, "INFO", summary=r"^Cancelled$")
    c.text(r"Speed test failed", present=False)
    c.sec_text("CPU & Memory", r"Last RAM test", present=False)
    c.shot_text("sysinfo_storage", r"Run Storage / SD Card for partition")
    c.file("DSMedic/speedtest.tmp", present=False)


SCENARIOS[-1]["check"] = _check


# F4d -----------------------------------------------------------------------
def _no_backup(ctx):
    os.remove(os.path.join(ctx["card"], "nand.bin"))


@scenario("twl_setup_ak2i_inserted", "twl", "dsi", card_twl, prep=_no_backup,
          args=["--dldi", "Acekard AK2 (v2)", "RPGS", "0x23"],
          desc="Reported from a real DSi: Setup Check stuck at 55. DS Medic runs from the DSi's own SD card, so "
               "neither the empty card driver nor the one of an inserted AK2i costs points; Run again shows that it "
               "ran, and that the backup made meanwhile is seen")
def _(s):
    s.boot().menu("setup").until("setup").shot("setup").press("X").until("setup").shot("again")
    s.wait(120).tap(156, 155).until("setup").shot("later").press("B")
    s.menu("slots").until("slots").shot("slots").press("B")
    s.sysinfo()
    return s.exit()


def _check(c):
    c.exit_ok()
    c.status("setup", "WARN", min_score=95, max_score=95)     # only the backup is missing
    c.shot_text("setup", r"Flashcart not used \(DS Medic runs from the console's own SD card\)")
    c.shot_text("setup", r"took|No card driver", present=False)
    c.shot_text("again", r"checked again at 10:0\d:\d\d")
    later = [re.search(r"checked again at ([\d:]+)", c.shot_body(n)[1]) for n in ("again", "later")]
    c.ok(all(later) and later[0].group(1) != later[1].group(1), "the time changes each time")
    c.sec_text("Storage", r"Flashcart \.+ not used")
    c.sec_text("Storage", r"DLDI driver \.+ Acekard AK2")
    c.text(r"No card driver", present=False)


SCENARIOS[-1]["check"] = _check


@scenario("flash_dslite_no_driver", "flash", "dslite", card_r4, basic=True,
          args=["--dldi", "Default (No interface)", "DLDI", "0"],
          desc="A flashcart that gave DS Medic no driver: there is no card then, and Setup Check says why and what "
               "to do")
def _(s):
    s.until("msg Basic Health Check").press("A").consent("B")     # nothing to keep the answer on: it asks each time
    s.until("DS Medic").menu("setup").until("setup").shot("setup").press("B")
    return s.exit()


def _check(c):
    c.exit_ok()
    c.status("setup", "FAIL", min_score=60, max_score=60)
    c.shot_text("setup", r"No card driver in DS Medic .*Start DS Medic from your card's menu")


SCENARIOS[-1]["check"] = _check


# F4c -----------------------------------------------------------------------
@scenario("twl_quick_stopped", "twl", "dsi", card_twl,
          desc="The Quick Check stopped with B: both views say so and list the check that was stopped as not done, "
               "without a word on the console as a whole; run to its end, everything is as usual")
def _(s):
    s.boot().menu("quick").until("work").press("B").until("results", 200000).shot("stopped_plain").press("Y")
    s.until("results scores").shot("stopped").press("Y").until("results").press("B").until("DS Medic")
    s.quick_check(shot="finished_plain").press("Y").until("results scores").shot("finished").press("Y")
    s.until("results").press("B")
    return s.exit()


def _check(c):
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


SCENARIOS[-1]["check"] = _check


# F4d -----------------------------------------------------------------------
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


def _check(c):
    c.exit_ok()
    for shot in ("at_once", "in_the_second"):
        c.shot_text(shot, r"INFO - Camera test stopped early")
        c.shot_text(shot, r"No picture|slow frame rate|black|/100|0 passed .* [1-9]\d* (warnings|failed)", present=False)
    c.shot_text("inner", r"Camera Test Inner camera .* fps")
    c.shot_text("after_a_fault", r"You reported a bad picture")
    c.shot_text("after_a_fault", r"Outer camera - Not tested - Camera test stopped early")
    c.status("camera", "FAIL", max_score=69)


SCENARIOS[-1]["check"] = _check


# F4e -----------------------------------------------------------------------
@scenario("twl_audio_stopped", "twl", "dsi", card_twl,
          desc="The audio test stopped with B after one good speaker: no 100/100 for the rest. After a silent speaker: "
               "that fault stays")
def _(s):
    s.boot().menu("audio").until("ask Audio test").press("A").until("ask Left speaker").press("A")
    s.until("Right speaker").press("B").until("audio").shot("after_one").press("X")
    s.until("ask Audio test").press("A").until("ask Left speaker").press("B")
    s.until("Right speaker").press("B").until("audio").shot("after_a_fault").press("B")
    return s.exit()


def _check(c):
    c.exit_ok()
    c.shot_text("after_one", r"INFO - Audio test stopped early")
    c.shot_text("after_one", r"/100|EXCELLENT|1 passed", present=False)
    c.shot_text("after_a_fault", r"Left speaker: no sound reported")
    c.shot_text("after_a_fault", r"- Audio test stopped early")
    c.status("audio", "FAIL", max_score=69)


SCENARIOS[-1]["check"] = _check


# F4f -----------------------------------------------------------------------
@scenario("twl_wifi_stopped", "twl", "dsi", card_twl,
          desc="A second Wi-Fi scan stopped with B: its half list is not System Info's \"Last scan\"")
def _(s):
    s.boot().wifi_scan().sysinfo()
    s.menu("wifi").until("wifi_scanning").wait(30).press("B").until("wifi").shot("stopped").press("B")
    s.sysinfo(shots=False)
    return s.exit()


def _check(c):
    c.exit_ok()
    c.shot_text("sysinfo_wifi", r"Last scan .*7 networks?")
    c.shot_text("stopped", r"INFO - Scan cancelled")
    c.status("wifi", "INFO", summary=r"^Scan cancelled$")
    c.sec_text("Wi-Fi", r"Last scan", present=False)


SCENARIOS[-1]["check"] = _check


# F5 ------------------------------------------------------------------------
@scenario("pico_ds_cold", "pico", "dslite", card_pico, basic=True, args=["--temp", "-5"],
          desc="A cold DS Lite: a temperature just below zero keeps its minus sign")
def _(s):
    s.boot().menu("power").until("Battery & Power").press("A").until("power").shot("power").press("B")
    s.until("Battery & Power").press("B").sysinfo()
    return s.exit()


def _check(c):
    c.exit_ok()
    c.shot_text("power", r"Temperature -0\.5 .C")
    c.sec_text("Battery & Power", r"Temperature \.+ -0\.5 .C")
    c.sec_text("Power", r"Temperature \.+ -0\.5 .C")
    c.text(r"Temperature \.+ 0\.5", present=False)


SCENARIOS[-1]["check"] = _check


# F6 ------------------------------------------------------------------------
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


def _check(c):
    c.exit_ok()
    c.shot_text("unplug_wait", r"Waiting for the charger to be unplugged")
    c.shot_text("unplug_wait", r"B: stop")
    c.shot_text("stopped", r"Battery Health Test .* DS Medic " + re.escape(VERSION))    # back in the menu, no verdict
    c.shot_text("bh_verdict", r"Battery health")
    c.text(r"charger was not|did not see the charger|charger is not seen", present=False)


SCENARIOS[-1]["check"] = _check


# F7 ------------------------------------------------------------------------
@scenario("twl_repair_low_battery", "twl", "dsi", card_twl, writable=True, args=["--battery", "0x01"],
          prep=lambda ctx: card_faults(ctx, ["dirty"]),
          desc="An almost empty battery: a card repair asks for the charger first, as a NAND repair does")
def _(s):
    s.boot().quick_check(offer="A")
    enter_from_offer(s)
    s.press("A").until("repair detail").press("A").until("msg Battery too low").shot("too_low").press("A")
    s.until("repair list").press("B").until("results").press("B")
    return s.exit()


def _check(c):
    c.exit_ok()
    c.shot_text("too_low", r"Connect the charger")
    c.shot_text("too_low", r"Nothing was changed")
    c.image_unchanged("sd")


SCENARIOS[-1]["check"] = _check


# F8 ------------------------------------------------------------------------
def outbox_blocked(ctx):
    """Something else is called DSMedic/outbox: no report can be saved there."""
    os.makedirs(os.path.join(ctx["card"], "DSMedic"), exist_ok=True)
    with open(os.path.join(ctx["card"], "DSMedic", "outbox"), "w") as f:
        f.write("not a folder")


@scenario("pico_report_not_kept", "pico", "dslite", card_pico, basic=True, settings=SETTINGS_ON,
          args=BUILTIN + ["--wifi-fail"], prep=outbox_blocked,
          desc="A report that could neither be sent nor saved on the card: the message says so")
def _(s):
    s.boot().diag_button().until("ask3 Send Diagnostics").press("Y").until("ask Send Diagnostics").press("A")
    s.until("msg Not sent", 5000).shot("not_sent").press("A")
    return s.exit()


def _check(c):
    c.exit_ok()
    c.shot_text("not_sent", r"This report was not sent, and it could not be saved on the card")
    c.shot_text("not_sent", r"will be sent the next time", present=False)


SCENARIOS[-1]["check"] = _check


# F9 ------------------------------------------------------------------------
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


def _check(c):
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


SCENARIOS[-1]["check"] = _check


# disk images for the repair scenarios: copies of the test images with faults


def sparse_copy(src, dst):
    subprocess.run(["cp", "--sparse=always", src, dst], check=True)
    return dst


def files_equal(a, b):
    if os.path.getsize(a) != os.path.getsize(b):
        return False
    with open(a, "rb") as fa, open(b, "rb") as fb:
        while True:
            x, y = fa.read(1 << 20), fb.read(1 << 20)
            if x != y:
                return False
            if not x:
                return True


class FatImage:
    """Just enough of FAT16/FAT32 to damage a copy of a test image the way real cards get damaged."""

    def __init__(self, path, lba=None):
        self.path = path
        with open(path, "rb") as f:
            s0 = f.read(512)
            if lba is None:
                vbr = s0[0] in (0xEB, 0xE9) and (s0[0x36:0x39] == b"FAT" or s0[0x52:0x57] == b"FAT32")
                lba = 0 if vbr else struct.unpack_from("<I", s0, 0x1C6)[0]
            f.seek(lba * 512)
            b = f.read(512)
        self.lba = lba
        self.spc = b[13]
        self.res = struct.unpack_from("<H", b, 14)[0]
        self.nf = b[16]
        root_ent = struct.unpack_from("<H", b, 17)[0]
        tot = struct.unpack_from("<H", b, 19)[0] or struct.unpack_from("<I", b, 32)[0]
        fsz16 = struct.unpack_from("<H", b, 22)[0]
        self.fat32 = fsz16 == 0
        self.fsz = fsz16 or struct.unpack_from("<I", b, 36)[0]
        self.fsinfo = struct.unpack_from("<H", b, 48)[0] if self.fat32 else 0
        self.bkboot = struct.unpack_from("<H", b, 50)[0] if self.fat32 else 0
        self.root_cluster = struct.unpack_from("<I", b, 44)[0] if self.fat32 else 0
        self.fat_lba = lba + self.res
        self.root_lba = self.fat_lba + self.nf * self.fsz
        self.root_secs = (root_ent * 32 + 511) // 512
        self.data_lba = self.root_lba + self.root_secs
        self.tot = tot
        self.nclus = (tot - (self.data_lba - lba)) // self.spc

    def _pos(self, copy, cl):
        w = 4 if self.fat32 else 2
        return (self.fat_lba + copy * self.fsz) * 512 + cl * w, w

    def get(self, cl, copy=0):
        pos, w = self._pos(copy, cl)
        with open(self.path, "rb") as f:
            f.seek(pos)
            v = int.from_bytes(f.read(w), "little")
        return v & 0x0FFFFFFF if self.fat32 else v

    def set(self, cl, val, copies=None):
        for k in range(self.nf) if copies is None else copies:
            pos, w = self._pos(k, cl)
            with open(self.path, "r+b") as f:
                f.seek(pos)
                old = int.from_bytes(f.read(w), "little")
                if self.fat32:
                    val = (old & 0xF0000000) | (val & 0x0FFFFFFF)
                f.seek(pos)
                f.write(val.to_bytes(w, "little"))

    def eoc(self):
        return 0x0FFFFFFF if self.fat32 else 0xFFFF

    def free(self, n, skip=()):
        out, cl = [], self.nclus + 1
        while cl >= 2 and len(out) < n:
            if cl not in skip and all(self.get(cl, k) == 0 for k in range(self.nf)):
                out.append(cl)
            cl -= 1
        return out

    def chain(self, clusters, copies=None):
        for a, b in zip(clusters, clusters[1:] + [None]):
            self.set(a, b if b else self.eoc(), copies)

    def poke(self, lba, off, data):
        with open(self.path, "r+b") as f:
            f.seek(lba * 512 + off)
            f.write(data)

    def set_dirty(self):
        """'Not safely removed': clears the clean-shutdown bit of FAT[1] in every copy."""
        for k in range(self.nf):
            pos, w = self._pos(k, 1)
            with open(self.path, "r+b") as f:
                f.seek(pos)
                v = bytearray(f.read(w))
                v[w - 1] &= 0xF7 if self.fat32 else 0x7F
                f.seek(pos)
                f.write(v)

    def break_fsinfo(self):
        self.poke(self.lba + self.fsinfo, 0, b"XXXX")

    def break_backup_boot(self):
        self.poke(self.lba + self.bkboot, 3, b"BROKEN!!")

    # -- reading files (to check a repair independently of DS Medic) --------
    def _clusters(self, first):
        out, c = [], first
        while 2 <= c <= self.nclus + 1 and len(out) < 100000:
            out.append(c)
            c = self.get(c)
        return out

    def _read_chain(self, first, size=None):
        data = bytearray()
        with open(self.path, "rb") as f:
            for c in self._clusters(first):
                f.seek((self.data_lba + (c - 2) * self.spc) * 512)
                data += f.read(self.spc * 512)
        return bytes(data if size is None else data[:size])

    def _dir_entries(self, first):
        if first == 0 and not self.fat32:
            with open(self.path, "rb") as f:
                f.seek(self.root_lba * 512)
                raw = f.read(self.root_secs * 512)
        else:
            raw = self._read_chain(first or self.root_cluster)
        for o in range(0, len(raw), 32):
            e = raw[o:o + 32]
            if e[0] == 0:
                break
            if e[0] == 0xE5 or e[11] == 0x0F or e[11] & 0x08:
                continue
            name = e[0:8].decode("latin-1").rstrip()
            ext = e[8:11].decode("latin-1").rstrip()
            cl = struct.unpack_from("<H", e, 26)[0] | (struct.unpack_from("<H", e, 20)[0] << 16 if self.fat32 else 0)
            yield (name + ("." + ext if ext else "")).upper(), e[11], cl, struct.unpack_from("<I", e, 28)[0]

    def read_file(self, path):
        cl, size = 0, None
        for part in [p for p in path.upper().split("/") if p]:
            hit = [e for e in self._dir_entries(cl) if e[0] == part]
            if not hit:
                return None
            _, attr, cl, size = hit[0]
        return self._read_chain(cl, size) if size else b""

    def write_over(self, path, data):
        """New contents of the same size for a file: written into the clusters it has."""
        cl = 0
        for part in [p for p in path.upper().split("/") if p]:
            _, _, cl, size = [e for e in self._dir_entries(cl) if e[0] == part][0]
        assert size == len(data)
        for i, c in enumerate(self._clusters(cl)):
            self.poke(self.data_lba + (c - 2) * self.spc, 0, data[i * self.spc * 512:(i + 1) * self.spc * 512])


def fsck_fat(img, part_path, lba=None):
    """Runs fsck.fat -n on the FAT volume of a disk image (its partition is copied out first)."""
    fi = FatImage(img, lba)
    with open(img, "rb") as f, open(part_path, "wb") as g:
        f.seek(fi.lba * 512)
        left = fi.tot * 512
        while left > 0:
            b = f.read(min(left, 1 << 20))
            if not b:
                break
            left -= len(b)
            if b.count(0) == len(b):
                g.seek(len(b), 1)
            else:
                g.write(b)
        g.truncate()
    p = subprocess.run(["fsck.fat", "-n", "-v", part_path], stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
    os.remove(part_path)
    return p.returncode, p.stdout.decode(errors="replace")


NAND_MAIN = 0x877  # main partition of the test NAND


def nand_backup(ctx, name="nand_dsi_backup.bin", change=None):
    """Puts a whole NAND backup of the simulated console on its card, as other tools make one. change(file) damages the
    copy (its first 0xF000000 bytes are the NAND). Made once for each image: it is 240 MB."""
    image = nand_image(os.path.basename(ctx["nand_image"]))
    kept = image + ".backup"
    with IMG_LOCK:
        if not os.path.exists(kept) or os.path.getmtime(kept) < os.path.getmtime(image):
            subprocess.run([ctx["exe"], "--profile", "dsi", "--out", ctx["out"], "--nand", image, "--save-nand",
                            kept + ".new"], check=True, env=dict(os.environ, ASAN_OPTIONS="detect_leaks=0"))
            os.replace(kept + ".new", kept)
    p = os.path.join(ctx["card"], name)
    os.makedirs(os.path.dirname(p), exist_ok=True)
    if change:
        shutil.copyfile(kept, p)
        with open(p, "r+b") as f:
            change(f)
    else:
        os.link(kept, p)  # it is only read
    return p


def card_faults(ctx, kinds):
    """Damages the copy of the SD card image: fatdiff, dirty, fsinfo, backup, lost."""
    fi = FatImage(ctx["sd"])
    if "lost" in kinds:
        fi.chain(fi.free(3))
    if "fatdiff" in kinds:
        fi.chain(fi.free(2), copies=[1])
    if "dirty" in kinds:
        fi.set_dirty()
    if "fsinfo" in kinds:
        fi.break_fsinfo()
    if "backup" in kinds:
        fi.break_backup_boot()


# ---------------------------------------------------------------------------
# seeds

def battery_log(kind):
    """The log of a runtime test on a DSi with medium brightness. Nintendo says 6 to 9 hours for a new battery;
    "healthy" gets to the low-battery warning after 5 h 45 min, "worn" after 1 h 50 min."""
    out = ["# DSMedic battery log v1,DSi,3,1"]
    if kind == "healthy":
        levels = [(0, 15), (3600, 15), (7200, 11), (10800, 11), (14400, 7), (18000, 7), (20700, 3)]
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


# ---------------------------------------------------------------------------
# unlocked features: what the DS Medic server lets single consoles use before
# everybody else. DS Medic asks when it is online anyway; a feature is gone
# after the first answer that does not name it any more.

SETTINGS_ASKS = (f"diagnostics=on\r\nask_after_tests=off\r\nlast_version={VERSION}\r\ntold_server=yes\r\n"
                 f"unlocked_features=on\r\ndevice_secret={SECRET}\r\n")
SETTINGS_TESTER = SETTINGS_ASKS + "tester=yes\r\nunlocked=updates history files theme gamecard\r\n"
ALL_UNLOCKED = "updates history files theme gamecard"
SERIAL = "TW1234567890"  # of the test NAND


def hellos(c, n, run=None):
    """The questions about unlocked features: [{name: value}], in order. Checks that there were n, that each was
    encrypted, and that they say who the console is without its serial number."""
    run_dir = (run or c.r).dir
    names = sorted((x for x in os.listdir(run_dir) if re.match(r"hello_\d+\.txt$", x)),
                   key=lambda x: int(re.findall(r"\d+", x)[0])) if os.path.isdir(run_dir) else []
    out = []
    for i, name in enumerate(names):
        raw = open(os.path.join(run_dir, name), "rb").read()
        head, _, body = raw.partition(b"\r\n\r\n")
        p = os.path.join(run_dir, name[:-4] + ".bin")
        box = open(p, "rb").read() if os.path.exists(p) else b""
        op, _, text = body.partition(b"\n")
        c.ok(op == b"hello" and head.startswith(b"POST /box HTTP/1.1\r\n"), f"question {i + 1}: POST /box, op hello")
        shown = [body[k:k + 6] for k in range(0, len(body) - 5) if body[k:k + 6] in box]
        c.ok(box[:4] == b"DSM1" and not shown, f"question {i + 1}: sealed, nothing of it can be read ({shown[:3]})")
        c.ok(SERIAL.encode() not in raw, f"question {i + 1}: a code made from the serial number, not the number")
        out.append(dict(line.split(" = ", 1) for line in text.decode().splitlines() if " = " in line))
    c.ok(len(out) == n, f"{len(out)} question(s) about unlocked features == {n}")
    return out


def serial_code(serial):
    import hashlib
    return hashlib.sha512(b"DSMedic serial v1" + serial.encode()).hexdigest()[:32]


def to_unlock(s):
    """Settings > Unlocked features."""
    return s.setting("unlock").until("Unlocked features")


def check_now(s):
    """To "Check now" there, and A."""
    return to_unlock(s).press("DOWN").press("A")


# N1 ------------------------------------------------------------------------
@scenario("twl_unlock_check_now", "twl", "dsi", card_twl, settings=SETTINGS_ASKS,
          args=BUILTIN + ["--unlock", ALL_UNLOCKED, "--says", "12|Thank you for testing|Shown once.\\nReally."],
          desc="Settings > Unlocked features > Check now: the server has unlocked all of them for this console; "
               "DS Medic says which and where they are, shows the message once, and has them from then on, also "
               "after the next start without a connection")
def _(s):
    s.boot().menu("reports").until("Reports").shot("reports_before").press("B")
    s.simple("setup", "setup").menu("card").until("Memory Card").shot("card_before").press("B")
    check_now(s).until("msg Features unlocked", 20000).shot("come").press("A")
    s.until("msg Thank you for testing").shot("message").press("A").until("Unlocked features").shot("list")
    s.press("A").until("msg Checked", 20000).shot("same").press("A").until("Unlocked features").press("B")
    s.until("Settings").press("B")
    s.menu("reports").until("Reports").shot("reports_after").press("B")
    s.menu("card").until("Memory Card").shot("card_after").press("B")
    return s.exit()


def _second(s):
    s.boot().menu("card").until("Memory Card").shot("card_later").press("B")
    return s.exit()


SCENARIOS[-1]["script2"] = _second


def _check(c):
    c.exit_ok()
    first = c.r.first
    c.shot_text("reports_before", r"Health History", present=False, run=first)
    c.shot_text("card_before", r"File Check \(beta\)", present=False, run=first)
    for what in (r"Test versions, in Check for Updates", r"Health History, in Reports", r"File Check, in All Tests",
                 r"Tester colours, in Settings > Colours", r"You can turn them off in Settings"):
        c.shot_text("come", what, run=first)
    c.shot_text("message", r"A message from the makers of DS Medic .*Shown once\. Really\.", run=first)
    c.shot_text("same", r"Nothing has changed since the last time", run=first)
    c.shot_text("reports_after", r"Health History \(beta\)", run=first)
    c.shot_text("card_after", r"File Check \(beta\)", run=first)
    q = hellos(c, 2, run=first)
    for h in q:
        c.ok(h.get("version") == VERSION and h.get("edition") == "twl", "it says the version and the build")
        c.ok(re.fullmatch(r"[0-9a-f]{64}", h.get("token", "")) is not None, "its token")
        c.ok(h.get("serial") == serial_code(SERIAL), "and the code of its serial number, as the server makes it")
        c.ok(sorted(h) == ["edition", "serial", "token", "version"], f"and nothing else ({sorted(h)})")
    c.wifi(["on", "hello", "off", "on", "hello", "off"], run=first)
    sealed(c, run=first, want=[])
    c.shot_text("card_later", r"File Check \(beta\)")
    hellos(c, 0)      # nothing was online in the second start
    c.wifi([])
    st = settings_of(c)
    c.ok("tester=yes" in st and "unlocked=updates history files theme gamecard" in st and "last_message=12" in st,
         "settings.ini: tester, the features and the message that was shown")


SCENARIOS[-1]["check"] = _check


# N2 ------------------------------------------------------------------------
@scenario("twl_unlock_along", "twl", "dsi", card_twl, settings=None, args=BUILTIN + ["--unlock", "history"],
          desc="First start, OK, one test, Upload: the question goes along in the same connection, right after the "
               "report, and what came is said after the report's result")
def _(s):
    s.consent("A").until("DS Medic").simple("firmware", "firmware").upload_prompt("A")
    s.until("msg Diagnostics sent", 20000).press("A").until("msg Features unlocked").shot("come").press("A")
    s.menu("history").until("msg Health History").shot("empty").press("A")
    return s.exit()


def _check(c):
    c.exit_ok()
    c.shot_text("come", r"Health History, in Reports")
    c.shot_text("come", r"File Check|Tester colours|Test versions", present=False)
    sealed(c, want=["upload"])
    q = hellos(c, 1)
    c.ok(q and q[0].get("serial") == serial_code(SERIAL), "the code of its serial number")
    c.wifi(["on", "upload", "hello", "off"])
    st = settings_of(c)
    c.ok("unlocked_features=on" in st and "unlocked=history\r" in st.replace("\n", "\r"), "settings.ini: on, history")


SCENARIOS[-1]["check"] = _check


# N3 ------------------------------------------------------------------------
@scenario("twl_unlock_revoked", "twl", "dsi", card_twl, settings=SETTINGS_TESTER + "theme=sunset\r\n",
          args=BUILTIN + ["--unlock", "none", "--tools", "{out}/server"], prep=update_server(SELF_DSI, version=VERSION),
          desc="Taken back on the server: at the next check (here Check for Updates) they are gone from the menus "
               "and the colours are the console's again; the next start does not have them either")
def _(s):
    s.boot().menu("card").until("Memory Card").shot("card_before").press("B")
    check_update(s).until("msg Up to date", 20000).press("A")
    s.until("msg Unlocked features").shot("gone").press("A")
    s.until("DS Medic").shot("home_after").menu("card").until("Memory Card").shot("card_after").press("B")
    s.menu("reports").until("Reports").shot("reports_after").press("B")
    return s.exit()


SCENARIOS[-1]["unlocked"] = "files"


def _second(s):
    s.boot().menu("card").until("Memory Card").shot("card_later").press("B")
    return s.exit()


SCENARIOS[-1]["script2"] = _second


def _check(c):
    c.exit_ok()
    first = c.r.first
    c.accent("main_menu", 28, run=first)                       # sunset, a colour for testers
    c.shot_text("card_before", r"File Check \(beta\)", run=first)
    for what in (r"Not unlocked for this console any more", r"Test versions", r"Health History", r"File Check",
                 r"Tester colours", r"Files that they made stay on the card"):
        c.shot_text("gone", what, run=first)
    c.shot_text("card_after", r"File Check \(beta\)", present=False, run=first)
    c.shot_text("reports_after", r"Health History", present=False, run=first)
    c.accent("home_after", 218, run=first)
    c.wifi(["on", "get update.txt", "hello", "off"], run=first)
    hellos(c, 1, run=first)
    c.shot_text("card_later", r"File Check \(beta\)", present=False)
    c.accent("main_menu", 218)
    st = settings_of(c)
    c.ok("tester=no" in st and re.search(r"^unlocked=\s*$", st, re.M), "settings.ini: no tester, nothing unlocked")


SCENARIOS[-1]["check"] = _check


# N4 ------------------------------------------------------------------------
@scenario("twl_unlock_off", "twl", "dsi", card_twl, settings=SETTINGS_TESTER.replace("ask_after_tests=off",
                                                                                     "ask_after_tests=on"),
          args=BUILTIN + ["--unlock", ALL_UNLOCKED],
          desc="The setting: off, and the features are gone at once, nothing is asked while something else is sent, "
               "and Check now is dimmed; on again, and they are back")
def _(s):
    to_unlock(s.boot()).shot("on").press("A").until("Unlocked features").shot("off")
    s.press("DOWN").press("A").until("msg Check now").shot("dimmed").press("A").until("Unlocked features").press("B")
    s.until("Settings").press("B")
    s.menu("card").until("Memory Card").shot("card_off").press("B")
    s.simple("firmware", "firmware").upload_prompt("A")
    s.until("msg Diagnostics sent", 20000).press("A")
    to_unlock(s).press("UP").press("A").until("Unlocked features").shot("on_again").press("B")
    s.until("Settings").press("B")
    s.menu("card").until("Memory Card").shot("card_on").press("B")
    return s.exit()


SCENARIOS[-1]["unlocked"] = "files"


def _check(c):
    c.exit_ok()
    c.shot_text("on", r"Test versions .*Unlocked features: ON")
    c.shot_text("off", r"Off: nothing is asked or shown.*Unlocked features: OFF")
    c.shot_text("dimmed", r"Turn Unlocked features on first")
    c.shot_text("card_off", r"File Check \(beta\)", present=False)
    c.shot_text("on_again", r"Test versions .*Unlocked features: ON")
    c.shot_text("card_on", r"File Check \(beta\)")
    sealed(c, want=["upload"])
    hellos(c, 0)
    c.wifi(["on", "upload", "off"])
    c.ok("unlocked_features=on" in settings_of(c), "settings.ini: on again")


SCENARIOS[-1]["check"] = _check


# N5 ------------------------------------------------------------------------
@scenario("twl_unlock_opted_out", "twl", "dsi", card_twl, settings=None, args=BUILTIN + ["--unlock", ALL_UNLOCKED],
          desc="Whoever opts out of diagnostics at the first start is not asked about on the server either; it can "
               "be turned on on its own")
def _(s):
    s.consent("B")
    to_unlock(s.until("DS Medic")).shot("off").press("A").until("Unlocked features").shot("on").press("DOWN")
    s.press("A").until("msg Features unlocked", 20000).press("A").until("Unlocked features").press("B")
    s.until("Settings").press("B")
    return s.exit()


def _check(c):
    c.exit_ok()
    c.shot_text("off", r"Unlocked features: OFF")
    c.shot_text("on", r"Unlocked features: ON")
    hellos(c, 1)
    sealed(c, want=[])
    st = settings_of(c)
    c.ok("diagnostics=off" in st and "unlocked_features=on" in st, "settings.ini: diagnostics off, the other on")


SCENARIOS[-1]["check"] = _check


# N6 ------------------------------------------------------------------------
@scenario("twl_unlock_old_server", "twl", "dsi", card_twl, settings=SETTINGS_TESTER, args=BUILTIN + ["--unlock", ""],
          desc="A server that does not know the question: Check now says so, and everything stays as it was")
def _(s):
    check_now(s.boot()).until("msg Not checked", 20000).shot("not_checked").press("A").until("Unlocked features")
    s.press("B").until("Settings").press("B")
    s.menu("card").until("Memory Card").shot("card").press("B")
    return s.exit()


SCENARIOS[-1]["unlocked"] = "files"


def _check(c):
    c.exit_ok()
    c.shot_text("not_checked", r"This server does not unlock features\. What is unlocked stays as it was")
    c.shot_text("card", r"File Check \(beta\)")
    c.ok("unlocked=updates history files theme gamecard" in settings_of(c), "settings.ini: as before")


SCENARIOS[-1]["check"] = _check


# N7 ------------------------------------------------------------------------
@scenario("twl_unlock_no_answer", "twl", "dsi", card_twl,
          settings=SETTINGS_TESTER.replace("ask_after_tests=off", "ask_after_tests=on"),
          args=BUILTIN + ["--unlock", "none", "--hello-trouble", "silent"],
          desc="The report arrives, and then the server is silent: the report counts as sent, nobody hears of the "
               "question, and what is unlocked stays")
def _(s):
    s.boot().simple("firmware", "firmware").upload_prompt("A")
    s.until("msg Diagnostics sent", 40000).shot("sent").press("A")
    s.menu("card").until("Memory Card").shot("card").press("B")
    return s.exit()


SCENARIOS[-1]["unlocked"] = "files"


def _check(c):
    c.exit_ok()
    sealed(c, want=["upload"])
    hellos(c, 1)
    c.shot_text("sent", r"unlocked|did not answer", present=False)
    c.shot_text("card", r"File Check \(beta\)")


SCENARIOS[-1]["check"] = _check


# N8 ------------------------------------------------------------------------
@scenario("pico_dslite_unlock", "pico", "dslite", card_pico, basic=True, settings=SETTINGS_ASKS,
          args=BUILTIN + ["--unlock", "files"],
          desc="A DS Lite: no program can read its serial number, so it goes by its DS Medic ID, and DS Medic says so")
def _(s):
    to_unlock(s.boot()).press("DOWN").press("DOWN").press("A").until("ask Serial number and ID").shot("who")
    s.press("A").wait(5).shot("qr").press("B").until("Unlocked features").press("UP").press("A")
    s.until("msg Features unlocked", 20000).shot("come").press("A").until("Unlocked features").press("B")
    s.until("Settings").press("B")
    s.menu("card").until("Memory Card").shot("card").press("B")
    return s.exit()


def _check(c):
    c.exit_ok()
    c.shot_text("who", r"DS Medic ID: [0-9A-F]{4}(-[0-9A-F]{4}){3} .*on the label only")
    c.shot_text("who", r"Serial number: ", present=False)
    c.shot_text("come", r"File Check, in All Tests")
    c.shot_text("card", r"File Check \(beta\)")
    q = hellos(c, 1)
    c.ok(q and sorted(q[0]) == ["edition", "token", "version"] and q[0]["edition"] == "dspico",
         "no serial number, and the DSpico build")


SCENARIOS[-1]["check"] = _check


# N9 ------------------------------------------------------------------------
@scenario("twl_unlock_message", "twl", "dsi", card_twl,
          settings=SETTINGS_ASKS.replace("ask_after_tests=off", "ask_after_tests=on"),
          args=BUILTIN + ["--unlock", "none", "--says", "12|Hello|One."],
          args2=BUILTIN + ["--unlock", "none", "--says", "12|Hello|One."],
          desc="A message from the admin page is shown once, also after the next start; the next one has a higher "
               "number, and is shown")
def _(s):
    s.boot().simple("firmware", "firmware").upload_prompt("A")
    s.until("msg Diagnostics sent", 20000).press("A").until("msg Hello").shot("first").press("A")
    s.simple("firmware", "firmware").upload_prompt("A")
    s.until("msg Diagnostics sent", 20000).press("A").until("System").shot("quiet")
    return s.exit()


def _second(s):
    s.boot().simple("firmware", "firmware").upload_prompt("A")
    s.until("msg Diagnostics sent", 20000).press("A").until("System").shot("quiet")
    s.add("says 13|News|Two.")
    s.menu("firmware").until("firmware").press("B").upload_prompt("A")
    s.until("msg Diagnostics sent", 20000).press("A").until("msg News").shot("second").press("A")
    return s.exit()


SCENARIOS[-1]["script2"] = _second


def _check(c):
    c.exit_ok()
    first = c.r.first
    c.shot_text("first", r"One\.", run=first)
    c.shot_text("quiet", r"Hello", present=False, run=first)
    c.shot_text("quiet", r"Hello", present=False)
    c.shot_text("second", r"News Two\.")
    hellos(c, 2, run=first)
    hellos(c, 2)
    c.ok("last_message=13" in settings_of(c), "settings.ini: the newest message that was shown")


SCENARIOS[-1]["check"] = _check


# N10 -----------------------------------------------------------------------
def test_version_server(ctx):
    """The server has this version for everyone, and a test version for testers."""
    update_server(SELF_DSI, version=VERSION)(ctx)
    p = os.path.join(ctx["out"], "server", "update.txt")
    text = open(p, encoding="utf-8").read()
    put(ctx["out"], "server/update_test.txt",
        text.replace(f"version = {VERSION}", f"version = {NEW_VERSION}").replace("\ndate =", "\ntest = yes\ndate =")
        .encode())


@scenario("twl_test_version", "twl", "dsi", card_twl, settings=SETTINGS_TESTER, prep=test_version_server,
          args=BUILTIN + ["--unlock", "updates", "--tools", "{out}/server"],
          desc="A tester's Check for Updates offers the test version, says that it is one, and installs it; the "
               "server is told the edition and version, as for every update")
def _(s):
    s.boot()
    check_update(s).until("ask3 Test version available", 20000).shot("offer").press("A")
    s.until("msg Updated", 20000).shot("updated").press("A").until("msg Unlocked features").press("A")
    return s.exit()


SCENARIOS[-1]["unlocked"] = "files"


def _check(c):
    c.exit_ok()
    c.shot_text("offer", r"DS Medic 9\.9\.0 is a test version, only for testers so far\. You have " + re.escape(VERSION))
    c.shot_text("updated", r"is installed at /_nds/DSMedic\.nds and checked")
    c.ok(card_bytes(c, SELF_DSI) == update_files()["twl"], "the card's DS Medic is the test version")
    c.ok(card_bytes(c, SELF_DSI + ".bak") == OLD_SELF, "the old copy is kept as DSMedic.nds.bak")
    log = install_log(c)
    c.ok(re.search(r"dsmedic 9\.9\.0 -> /_nds/DSMedic\.nds: installed", log), "install_log.txt: installed")
    c.ok("dsmedic 9.9.0 -> test version: only for testers so far" in log, "install_log.txt: a test version")
    req = sealed(c, want=["get update.txt", "GET /update/DSMedic_TWL.nds", "updated"])
    c.ok(req and b"token = " in req[0][1] and serial_code(SERIAL).encode() in req[0][1] and
         SERIAL.encode() not in req[0][1], "the question for the list says who asks, with the code of the number")


SCENARIOS[-1]["check"] = _check


# N11 -----------------------------------------------------------------------
def _is_test_version(ctx):
    update_server(SELF_DSI, version="1.0.9")(ctx)
    put(ctx["card"], "DSMedic/install_log.txt",
        f"2026-12-22 10:00  dsmedic {VERSION} -> /_nds/DSMedic.nds: installed\r\n"
        f"2026-12-22 10:00  dsmedic {VERSION} -> download counter: told\r\n"
        f"2026-12-22 10:00  dsmedic {VERSION} -> test version: only for testers so far\r\n".encode())


@scenario("twl_test_version_back", "twl", "dsi", card_twl, settings=SETTINGS_TESTER, prep=_is_test_version,
          args=BUILTIN + ["--unlock", "none", "--tools", "{out}/server"],
          desc="This copy is a test version that was taken back: Check for Updates puts the newest one for everyone "
               "back, and that does not count as an update")
def _(s):
    s.boot()
    check_update(s).until("ask3 Test version", 20000).shot("offer").press("A")
    s.until("msg Updated", 20000).shot("back").press("A").until("msg Unlocked features").press("A")
    return s.exit()


SCENARIOS[-1]["unlocked"] = "files"


def _check(c):
    c.exit_ok()
    c.shot_text("offer", r"You have DS Medic " + re.escape(VERSION) + r", a test version\. The newest one for "
                         r"everyone is 1\.0\.9")
    c.shot_text("offer", r"A: Go back")
    c.ok(card_bytes(c, SELF_DSI) == update_files()["twl"], "the card's DS Medic is the one for everyone")
    c.ok(card_bytes(c, SELF_DSI + ".bak") == OLD_SELF, "the test version is kept as DSMedic.nds.bak")
    c.ok(re.search(r"dsmedic 1\.0\.9 -> /_nds/DSMedic\.nds: put back", install_log(c)), "install_log.txt: put back")
    sealed(c, want=["get update.txt", "GET /update/DSMedic_TWL.nds"])      # not counted


SCENARIOS[-1]["check"] = _check


# N12 -----------------------------------------------------------------------
@scenario("twl_history", "twl", "dsi", card_twl, settings=SETTINGS_TESTER, args=["--battery", "0x05"],
          prep=lambda ctx: put(ctx["card"], "DSMedic/history.csv",
                               b"date,check,score,parts\r\n"
                               b"2026-11-02 09:30,Quick,99,nand=100 power=100\r\n"
                               b"edited by hand, broken\r\n"
                               b"2026-12-01 18:15,Full,71,nand=40 power=100 battery=3\r\n"),
          desc="Health History: a stopped check adds nothing, a complete one adds its scores; the graph, one entry "
               "with the check before it, and deleting it all")
def _(s):
    s.boot().menu("history").until("Health History").shot("before").press("B")
    s.menu("quick").until("work").press("B").until("results", 200000).shot("stopped").press("B")
    s.menu("history").until("Health History").shot("not_stopped").press("B")
    s.quick_check().press("B")
    s.menu("history").until("Health History").shot("after").press("A").until("history").shot("entry").press("B")
    s.until("Health History").press("DOWN").shot("older").press("Y").until("ask Delete the history").press("B")
    s.until("Health History").press("Y").until("ask Delete the history").shot("sure").press("A")
    s.until("msg Health History").shot("empty").press("A")
    return s.exit()


SCENARIOS[-1]["unlocked"] = "files"


def _check(c):
    c.exit_ok()
    c.shot_text("before", r"2 checks .*2026-12-01 18:15 +Full +71.*2026-11-02 09:30 +Quick +99")
    c.shot_text("not_stopped", r"2 checks")
    c.shot_text("after", r"3 checks .*2026-12-20 10:0\d +Quick")
    c.shot_text("entry", r"Each part \S+ NAND Health: 100 \(it was 40 before\)")
    c.shot_text("empty", r"There is nothing here yet")
    c.file("DSMedic/history.csv", present=False)


SCENARIOS[-1]["check"] = _check


# N13 -----------------------------------------------------------------------
def _files_to_check(ctx):
    whole = nds_image("DSMEDICNEW", "DSMN", 0x02, 0x20000)
    put(ctx["card"], "whole.nds", whole)
    put(ctx["card"], "copy/whole.nds", whole)
    put(ctx["card"], "copy/cut.nds", whole[:0x15000])
    put(ctx["card"], "notes.txt", b"hello\n")


@scenario("twl_file_check", "twl", "dsi", card_twl, settings=SETTINGS_TESTER, prep=_files_to_check,
          desc="File Check: the checksums of a file, the same as on a PC; the same file in another folder is "
               "recognised, one that was cut off too; B goes one folder up, to where the cursor was")
def _(s):
    s.boot().menu("files").until("File Check").shot("root").press("DOWN")
    s.press("A").until("File Check").shot("folder").press("A").until("file").shot("cut").press("B")
    s.until("File Check").press("DOWN").press("A").until("file").shot("copy").press("B")
    s.until("File Check").press("B").until("File Check").shot("up")
    for _ in range(5):  # past the other folders, BOOT.NDS and nand.bin
        s.press("DOWN")
    s.shot("notes_chosen").press("A").until("file").shot("notes").press("Y").wait(5).shot("qr").press("B")
    s.until("file").press("B").until("File Check").press("DOWN").press("A").until("file").shot("whole").press("B")
    s.until("File Check").press("B")
    return s.exit()


SCENARIOS[-1]["unlocked"] = "files"


def _check(c):
    c.exit_ok()
    import hashlib
    whole = nds_image("DSMEDICNEW", "DSMN", 0x02, 0x20000)
    c.shot_text("cut", r"Name\S* cut\.nds")
    c.shot_text("cut", r"Cut off: 45,056 bytes are missing at the end")
    c.shot_text("cut", r"Nothing is missing", present=False)
    c.shot_text("copy", r"Nothing is missing at the end")
    c.shot_text("whole", r"The same, byte for byte, as /copy/whole\.nds, which you checked before")
    c.shot_text("notes", r"Size\S* 6 bytes")
    sha1 = hashlib.sha1(b"hello\n").hexdigest()
    c.shot_text("notes", sha1[:20] + " " + sha1[20:])
    c.shot_text("notes", "%08x" % (zlib.crc32(b"hello\n") & 0xFFFFFFFF))
    qr = decode_qr(c, "qr")
    if qr is not None:
        c.ok(hashlib.sha256(b"hello\n").hexdigest() in qr, "the QR code holds the SHA-256")
    c.shot_text("up", r"copy A: open this folder .* 2/8 ")
    c.ok(len(whole) == 0x20000, "the test file is whole")


SCENARIOS[-1]["check"] = _check


# N14 -----------------------------------------------------------------------
@scenario("twl_tester_colours", "twl", "dsi", card_twl, settings=SETTINGS_TESTER,
          desc="The two tester colours are at the end of the list of colours; the next start has the one chosen from "
               "the first frame")
def _(s):
    s.boot().setting("theme").until("Colours").press("UP").until("Colours").shot("last").press("UP").until("Colours").shot("aurora")
    s.press("A").until("Settings").shot("chosen").press("B")
    return s.exit()


SCENARIOS[-1]["unlocked"] = "files"


def _second(s):
    s.until("splash").shot("splash")
    s.boot()
    return s.exit()


SCENARIOS[-1]["script2"] = _second


def _check(c):
    c.exit_ok()
    c.shot_text("last", r"Aurora Sunset|Sunset", run=c.r.first)
    c.accent("last", 28, run=c.r.first)
    c.accent("aurora", 318, run=c.r.first)
    c.shot_text("chosen", r"Colours: Aurora", run=c.r.first)
    c.accent("splash", 318)
    c.accent("main_menu", 318)
    c.ok("theme=aurora" in settings_of(c), "settings.ini: theme=aurora")


SCENARIOS[-1]["check"] = _check


# N15 -----------------------------------------------------------------------
@scenario("twl_menus_dpad", "twl", "dsi", card_twl, settings=SETTINGS_TESTER, args=BUILTIN,
          desc="Every tile and every menu line once with the + Control Pad: the names and descriptions fit")
def _(s):
    s.boot()
    s.dpad = True
    for i in range(len(s.entries("home"))):
        s.press("RIGHT").shot(f"home_{i}")
    s.press("DOWN").shot("home_down").press("UP").shot("home_up").press("UP").shot("home_wrap").press("DOWN")
    s.shot("home_back").press("B").until("ask Exit").shot("home_exit").press("B")   # B on the start screen asks, too
    for menu in ("tests", "more"):
        s.menu(menu).until(MENUS[menu][0])
        for i in range(len(s.entries(menu))):
            s.shot(f"{menu}_{i}").press("RIGHT")
        s.shot(f"{menu}_wrap").press("B")
    for menu, title in [(m, MENUS[m][0]) for m in ("wireless", "card", "system", "reports", "about")] + [
            ("settings", "Settings")]:
        s.menu(menu).until(title)
        for i in range(len(MENUS[menu][2] if menu in MENUS else SETTINGS_LINES)):
            s.shot(f"{menu}_{i}").press("DOWN")
        s.press("B")
    return s.exit()


SCENARIOS[-1]["unlocked"] = "files"


def _check(c):
    c.exit_ok()
    c.shot_text("home_0", r"Battery Health Test A guided")
    c.shot_text("home_6", r"Quick Health Check Checks the whole console")      # once around
    c.shot_text("home_down", r"Battery Health Test A guided")
    c.shot_text("home_up", r"Quick Health Check Checks the whole console")
    c.shot_text("home_wrap", r"More Tools to install, updates, settings")
    c.shot_text("home_exit", r"Leave DS Medic and return to the loader\?")
    c.shot_text("tests_wrap", r"Display Test pictures for dead pixels")
    c.shot_text("tests_7", r"NAND Health The DSi's internal memory")
    c.shot_text("more_wrap", r"Install Tools Tools and replacement files")
    c.shot_text("card_3", r"File Check \(beta\) Size and checksums")


SCENARIOS[-1]["check"] = _check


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


# ---------------------------------------------------------------------------
# The three builds: the Flashcart build has what a DS has, and says so when it
# finds itself in DSi mode; the right build is one download away

FLASH_SELF = "Apps/DSMedic_Flashcart.nds"
FLASH_AT = ["--self", "fat:/" + FLASH_SELF]
DSPICO_DLDI = ["--dldi", "DSpico", "PICO", "0x23"]


# TB1 -----------------------------------------------------------------------
@scenario("flash_dslite_basic", "flash", "dslite", card_r4, basic=True, settings=None,
          desc="The Flashcart build on a DS Lite, first start: what the Basic Health Check is, then everything that a "
               "DS has. The next start says nothing first")
def _(s):
    s.until("msg Basic Health Check").shot("basic_notice").press("A").consent("B").until("DS Medic").shot("home")
    s.quick_check("basic_results").save_report()
    s.press("B")
    s.sysinfo()
    s.buttons()
    s.until("input").press("B")
    s.touch_all(dsi_mode=False)
    s.display()
    s.audio()
    s.wifi_scan()
    s.network()
    s.simple("about_app", "about", "about")
    s.full_report(exists="A")
    return s.exit()


def _second(s):
    return s.boot().exit()


SCENARIOS[-1]["script2"] = _second


def _check(c):
    c.exit_ok()
    r = c.r.first
    c.shot_text("basic_notice", r"A Nintendo DS Lite was detected\. It has no NAND, cameras or SD slot", run=r)
    c.shot_text("home", r"DS mode . Flashcart build . Basic", run=r)
    c.shot_text("about", r"DS Medic " + re.escape(VERSION) + r", Flashcart build .* This build is for flashcarts: it checks what a DS",
                run=r)
    for sid in ("nand", "camera"):
        c.ok(not r.sec[sid]["ran"], f"{sid}: not run")
    for sid in ("storage", "firmware", "power", "clock", "memory", "setup", "input", "touch", "display", "audio", "wifi",
                "network"):
        c.ok(r.sec[sid]["ran"] and (r.sec[sid]["status"] in ("PASS", "INFO") or r.sec[sid]["score"] >= 90),
             f"{sid}: fine ({r.sec[sid]['status']} {r.sec[sid]['score']})")
    c.card_text("DSMedic/DSMedic_Report.txt", r"^Build +: Flashcart build")


SCENARIOS[-1]["check"] = _check


# TB2 -----------------------------------------------------------------------
@scenario("flash_dsi_notice", "flash", "dsi", card_r4, basic=True, nand="dsinand_unl.img", args2=[],
          desc="The Flashcart build in DSi mode: the notice names the DSpico build. Here it checks what a DS has: "
               "nothing of the NAND (which has a fault) or the cameras. \"Don't show this again\" lasts")
def _(s):
    s.until("ask3 DSi mode detected").shot("notice").press("Y").until("DS Medic").shot("home")
    s.menu("tests").until("All Tests").shot("tests").press("B")
    s.quick_check("basic_results").press("B")
    s.simple("setup", "setup", "setup")
    s.sysinfo()
    s.menu("settings").until("Settings").shot("settings").press("B")
    s.menu("repair").until("msg Repair Mode").press("A").until("repair list").shot("repair").press("B")
    return s.exit()


def _second(s):
    return s.boot().exit()


SCENARIOS[-1]["script2"] = _second


def _check(c):
    c.exit_ok()
    r = c.r.first
    c.ok(r.head.get("basic") == "1" and r.head.get("dsi_mode") == "1", "the Basic Health Check, in DSi mode")
    c.shot_text("notice", r"DSi mode detected on a flashcart\. This Flashcart build only has the DS features\. If this is a "
                          r"DSpico, please get the DSpico build: it has the DSi features too, and still works in DS mode\.",
                run=r)
    c.shot_text("notice", r"A: Get the DSpico build Y: Don't show this again B: Not now", run=r)
    c.shot_text("home", r"DSi mode . Flashcart build . Basic", run=r)
    c.shot_text("tests", r"NAND|Camera", present=False, run=r)
    c.shot_text("setup", r"NAND and cameras: not in this build", run=r)
    c.shot_text("sysinfo_nand", r"NAND\.* ?not in the Flashcart build", run=r)
    c.shot_text("settings", r"DSiWare", present=False, run=r)
    c.shot_text("repair", r"NAND", present=False, run=r)
    for sid in ("nand", "camera"):
        c.ok(not r.sec[sid]["ran"], f"{sid}: not run")
    c.card_text("DSMedic/settings.ini", r"^dsi_mode_notice=off")
    c.ok(not any("build_notice" in x for x in c.r.screens), "the next start does not say it again")


SCENARIOS[-1]["check"] = _check


# TB3 -----------------------------------------------------------------------
@scenario("flash_dsi_get_dspico", "flash", "dsi", card_pico, basic=True, settings=SETTINGS_SERVER,
          prep=update_server(FLASH_SELF, version=VERSION), args=TOOLS_ARGS + DSPICO_DLDI + FLASH_AT,
          desc="The notice on a DSpico, whose driver says that it is one: Get the DSpico build. It is put next to this "
               "copy, which becomes a .bak, and DS Medic ends so that it can be started")
def _(s):
    s.until("ask3 DSi mode detected").shot("notice").press("A")
    s.until("ask DSpico build", 20000).shot("get").press("A")
    return s.until("ask DSpico build", 20000).shot("got").press("A").wait(200)


def _check(c):
    c.exit_ok()
    check_update_list(c, VERSION)
    c.shot_text("notice", r"Your card is a DSpico, so please get the DSpico build: it has the DSi features too")
    c.shot_text("get", r"DS Medic " + re.escape(VERSION) + r", DSpico build \(132 KB\)\. It goes to "
                       r"/Apps/DSMedic_DSpico\.nds and is checked first\. This copy is kept as \.bak\. It counts as one "
                       r"download")
    c.shot_text("got", r"is installed at /Apps/DSMedic_DSpico\.nds and checked.* This copy is now "
                       r"DSMedic_Flashcart\.nds\.bak\. Leave DS Medic now and start DSMedic_DSpico\.nds\?")
    c.ok(card_bytes(c, "Apps/DSMedic_DSpico.nds") == update_files()["dspico"], "the DSpico build is on the card")
    c.ok(card_bytes(c, FLASH_SELF + ".bak") == OLD_SELF, "this copy is kept as .bak")
    c.file(FLASH_SELF, present=False)
    c.ok(re.search(rf"dsmedic {re.escape(VERSION)} -> /Apps/DSMedic_DSpico\.nds: installed", install_log(c)) is not None,
         "install_log.txt")
    check_tool_gets(c, ["update.txt", "update/DSMedic_DSpico.nds"])


SCENARIOS[-1]["check"] = _check


# TB4 -----------------------------------------------------------------------
@scenario("flash_dsi_get_same_place", "flash", "dsi", card_r4, basic=True, settings=SETTINGS_SERVER,
          prep=update_server(SELF_DSI), args=TOOLS_ARGS,
          desc="The same for a copy with a name of its own and a newer version on the server: it takes this copy's "
               "place. Stay goes on to the start screen")
def _(s):
    s.until("ask3 DSi mode detected").press("A")
    s.until("ask DSpico build", 20000).shot("get").press("A")
    s.until("ask DSpico build", 20000).shot("got").press("B").until("DS Medic")
    return s.exit()


def _check(c):
    c.exit_ok()
    c.shot_text("get", r"DS Medic 9\.9\.0, DSpico build \(132 KB\)\. It goes to /_nds/DSMedic\.nds")
    c.shot_text("got", r"The old copy is kept as DSMedic\.nds\.bak\. Leave DS Medic now and start DSMedic\.nds\?")
    c.ok(card_bytes(c, SELF_DSI) == update_files()["dspico"], "the DSpico build has this copy's place")
    c.ok(card_bytes(c, SELF_DSI + ".bak") == OLD_SELF, "this copy is kept as .bak")


SCENARIOS[-1]["check"] = _check


# TB5 -----------------------------------------------------------------------
@scenario("flash_dsi_get_missing", "flash", "dsi", card_r4, basic=True, settings=SETTINGS_SERVER,
          prep=update_server(SELF_DSI, editions=("twl", "flashcart"), version=VERSION), args=TOOLS_ARGS, args2=[],
          desc="The server does not have the DSpico build, and at the next start there is no server: the releases page "
               "opens on the phone instead, and nothing is changed")
def _(s):
    s.until("ask3 DSi mode detected").press("A")
    s.until("ask DSpico build", 20000).shot("missing").press("A").until("qr").shot("releases_qr").press("B")
    s.until("DS Medic")
    return s.exit()


def _between(ctx):
    put(ctx["card"], "DSMedic/settings.ini", SETTINGS_OFF.encode())


SCENARIOS[-1]["between"] = _between


def _second(s):
    s.until("ask3 DSi mode detected").press("A")
    s.until("ask DSpico build").shot("no_server").press("B").until("DS Medic")
    return s.exit()


SCENARIOS[-1]["script2"] = _second


def _check(c):
    c.exit_ok()
    c.shot_text("missing", r"The DS Medic server does not have the DSpico build yet\. The releases page on your phone lists "
                           r"every file", run=c.r.first)
    c.ok(any("releases_qr" in x for x in c.r.first.screens), "the releases page as a QR code")
    c.shot_text("no_server", r"This copy of DS Medic has no server built in")
    c.ok(card_bytes(c, SELF_DSI) == OLD_SELF, "nothing changed")


SCENARIOS[-1]["check"] = _check


# TB6 -----------------------------------------------------------------------
@scenario("flash_dsi_on_sd", "flash", "dsi", card_twl, basic=True, settings=SETTINGS_SERVER,
          prep=update_server("_nds/DSMedic_Flashcart.nds", version=VERSION),
          args=TOOLS_ARGS + ["--on-sd", "--self", "sd:/_nds/DSMedic_Flashcart.nds"],
          desc="The Flashcart build started from the DSi's own SD card: the notice names the TWiLight Menu++ build, and "
               "so do Updates")
def _(s):
    s.boot().simple("setup", "setup", "setup")
    s.menu("updates").until("ask3 Check for Updates").shot("updates").press("A")
    s.until("ask TWiLight Menu++ build", 20000).shot("get").press("A")
    return s.until("ask TWiLight Menu++ build", 20000).shot("got").press("A").wait(200)


def _check(c):
    c.exit_ok()
    c.shot_text("build_notice", r"DSi mode detected on the console's own SD card\. This Flashcart build only has the DS "
                                r"features\. Please get the TWiLight Menu\+\+ build: it has the DSi features too\.")
    c.sec_text("Setup Check", r"TWiLight main menu")       # what is on the card is TWiLight's
    c.shot_text("updates", r"For the console's own SD card there is the TWiLight Menu\+\+ build of DS Medic, which checks "
                           r"more here\. Get that one, or look for a newer Flashcart build\?")
    c.ok(card_bytes(c, "_nds/DSMedic_TWL.nds") == update_files()["twl"], "the TWiLight Menu++ build is on the card")
    c.file("_nds/DSMedic_Flashcart.nds", present=False)


SCENARIOS[-1]["check"] = _check


# TB7 -----------------------------------------------------------------------
@scenario("flash_dslite_dspico", "flash", "dslite", card_pico, basic=True, settings=SETTINGS_SERVER,
          prep=update_server(FLASH_SELF, version=VERSION), args=TOOLS_ARGS + DSPICO_DLDI + FLASH_AT,
          desc="The Flashcart build on a DSpico in a DS Lite: Setup Check and Updates name the DSpico build; Updates "
               "still looks for a newer Flashcart build, and gets the DSpico build")
def _(s):
    s.boot().simple("setup", "setup", "setup")
    s.menu("updates").until("ask3 Check for Updates").shot("updates").press("B")
    s.menu("updates").until("ask3 Check for Updates").press("Y").until("ask Check for Updates").press("A")
    s.until("msg Up to date", 20000).shot("up_to_date").press("A")
    s.menu("updates").until("ask3 Check for Updates").press("A").until("ask DSpico build", 20000).press("A")
    return s.until("ask DSpico build", 20000).shot("got").press("A").wait(200)


def _check(c):
    c.exit_ok()
    c.sec_text("Setup Check", r"Your DSpico has its own build of DS Medic: it checks the card's menu\s+files too")
    c.sec_text("Setup Check", r"Pico Loader ARM9", present=False)
    c.shot_text("updates", r"Your card is a DSpico\. It has its own build of DS Medic, which checks more here\.")
    c.shot_text("updates", r"A: Get the DSpico build Y: Look for a newer Flashcart build B: Back")
    c.shot_text("up_to_date", r"You have the newest version")
    c.ok(card_bytes(c, "Apps/DSMedic_DSpico.nds") == update_files()["dspico"], "the DSpico build is on the card")
    check_tool_gets(c, ["update.txt", "update.txt", "update/DSMedic_DSpico.nds"])


SCENARIOS[-1]["check"] = _check


# TB8 -----------------------------------------------------------------------
@scenario("flash_dsi_dsmode", "flash", "dsi-dsmode", card_r4, basic=True, settings=None, args=R4_DLDI, args2=DSPICO_DLDI,
          desc="The Flashcart build on a DSi in DS mode, first start: it says which builds check the whole console, on a "
               "DSpico that Updates gets the right one; NAND and Cameras are not listed")
def _(s):
    s.until("msg Basic Health Check").shot("first").press("A").consent("B").until("DS Medic")
    s.menu("tests").until("All Tests").shot("tests").press("B")
    s.simple("setup", "setup", "setup")
    return s.exit()


def _between(ctx):
    os.remove(os.path.join(ctx["card"], "DSMedic", "settings.ini"))


SCENARIOS[-1]["between"] = _between


def _second(s):
    s.until("msg Basic Health Check").shot("first_dspico").press("A").consent("B").until("DS Medic")
    return s.exit()


SCENARIOS[-1]["script2"] = _second


def _check(c):
    c.exit_ok()
    c.shot_text("first", r"This is the Flashcart build: on your DSi it checks everything that a DS has too\. For the NAND, the "
                         r"cameras and the SD slot, start DS Medic's TWiLight Menu\+\+ build from the console's SD card, or "
                         r"the DSpico build from a DSpico\.", run=c.r.first)
    c.shot_text("tests", r"NAND|Camera", present=False, run=c.r.first)
    c.shot_text("setup", r"Original R4 / M3 Simply", run=c.r.first)
    c.shot_text("first_dspico", r"Your card is a DSpico: its own build of DS Medic checks the whole console\. More > Updates "
                                r"gets it\.")


SCENARIOS[-1]["check"] = _check


# TB9 -----------------------------------------------------------------------
@scenario("flash_dsi_interrupted_nand", "pico", "dsi", card_pico, **NAND_REPAIR, prep=nand_backup_prep,
          args=["--cut-power", "1"], args2=[],
          desc="The power fails while the DSpico build repairs the NAND, and the Flashcart build is started next: it says "
               "which build puts the NAND back, and leaves the undo data alone")
def _(s):
    s.boot().quick_check(offer="A")
    enter_from_offer(s)
    repair_open(s)
    s.until("warning strong", 200000).press("L+R+A")
    return s.wait(2000)  # the power cut ends the run


def _second(s):
    s.until("msg Interrupted repair").shot("interrupted").press("A")
    return s.boot().exit()


SCENARIOS[-1]["script2"] = _second
SCENARIOS[-1]["edition2"] = "flash"


def _check(c):
    c.exit_ok()
    c.shot_text("interrupted", r"Its undo data is kept on the card\. Start the TWiLight Menu\+\+ or DSpico build of DS "
                               r"Medic in DSi mode so it can put the original data back\.")
    c.ok(any(f == "undo.jnl" and os.path.getsize(os.path.join(c.r.card, "DSMedic", f)) > 0
             for f in os.listdir(os.path.join(c.r.card, "DSMedic"))), "the undo data is still there")


SCENARIOS[-1]["check"] = _check


# TB10 ----------------------------------------------------------------------
@scenario("pico_dsi_on_sd", "pico", "dsi", card_twl, args=["--on-sd"],
          desc="The DSpico build started from the DSi's own SD card checks the whole console, and TWiLight Menu++'s "
               "files instead of a DSpico's")
def _(s):
    s.boot().quick_check().press("B")
    return s.exit()


def _check(c):
    c.exit_ok()
    c.head("basic", 0)
    c.status("nand", "PASS", min_score=95)
    c.status("setup", "PASS", min_score=95)
    c.sec_text("Setup Check", r"TWiLight main menu")
    c.sec_text("Setup Check", r"Pico Loader", present=False)


SCENARIOS[-1]["check"] = _check


LANG = "en"  # --lang: the language that the console is set to
LANGUAGES = {"en": 1, "fr": 2, "de": 3, "it": 4, "es": 5}  # the numbers in its settings
IMG_LOCK = threading.Lock()


def nand_image(name):
    """A NAND image with the console's language in its settings (TWLCFG0.dat and TWLCFG1.dat, made by mknand.py)."""
    path = os.path.join(IMG, name)
    if LANG == "en":
        return path
    own = os.path.join(IMG, f"{LANG}_{name}")
    with IMG_LOCK:
        if not os.path.exists(own) or os.path.getmtime(own) < os.path.getmtime(path):
            tmp = sparse_copy(path, own + ".new")
            fi = FatImage(tmp, NAND_MAIN)
            for f in ("/shared1/TWLCFG0.dat", "/shared1/TWLCFG1.dat"):
                d = bytearray(fi.read_file(f))
                if any(d):  # not the blank one
                    d[0x8E] = LANGUAGES[LANG]
                    d[:20] = hashlib.sha1(d[0x88:0x1B0]).digest()
                    fi.write_over(f, bytes(d))
            os.replace(tmp, own)
    return own


def run_one(sc, bindir, outroot):
    out = os.path.join(outroot, sc["name"])
    shutil.rmtree(out, ignore_errors=True)
    os.makedirs(out)
    card = os.path.join(out, "card")
    os.makedirs(card)
    sc["card"](card)
    seed_card(card, sc["seed"])
    if sc.get("settings") is not None:
        put(card, "DSMedic/settings.ini", sc["settings"].encode())
    imgs = {}
    sd = os.path.join(IMG, sc["sd"]) if sc["sd"] else None
    nand = nand_image(sc["nand"]) if sc["nand"] and sc["profile"] in ("dsi", "3ds") else None
    if sc.get("writable"):
        os.makedirs(os.path.join(out, "img"))
        if sd:
            sd = sparse_copy(sd, os.path.join(out, "img", "sd.img"))
        if nand:
            nand = sparse_copy(nand, os.path.join(out, "img", "nand.img"))
    ctx = dict(out=out, card=card, sd=sd, nand=nand, nand_image=sc["nand"],
               exe=os.path.join(bindir, "dsmedic_sim_" + sc["edition"]))
    if sc.get("prep"):
        sc["prep"](ctx)
    if sc.get("writable"):
        # the damaged images as they were before the run, to check rollbacks byte for byte
        if sd:
            imgs["sd_orig"] = sparse_copy(sd, os.path.join(out, "img", "sd_orig.img"))
        if nand:
            imgs["nand_orig"] = sparse_copy(nand, os.path.join(out, "img", "nand_orig.img"))
    imgs.update({k: v for k, v in (("sd", sd), ("nand", nand)) if v})
    env = dict(os.environ, ASAN_OPTIONS="detect_leaks=0:abort_on_error=0:halt_on_error=1",
               UBSAN_OPTIONS="halt_on_error=1:print_stacktrace=1")

    def sim(run_out, script_fn, args, edition=sc["edition"]):
        os.makedirs(run_out, exist_ok=True)
        exe = os.path.join(bindir, "dsmedic_sim_" + edition)
        script = script_fn(Script(sc["basic"], sc["profile"] == "dsi-dsmode" and edition != "flash",
                                  sc.get("unlocked", ""), start_notice(edition, sc["profile"], card)))
        with open(os.path.join(run_out, "script.txt"), "w") as f:
            f.write(script.text())
        cmd = [exe, "--profile", sc["profile"], "--out", run_out, "--root", card, "--script",
               os.path.join(run_out, "script.txt"), "--language", str(LANGUAGES[LANG])]
        if sd:
            cmd += ["--sd", sd]
        if nand:
            cmd += ["--nand", nand]
        if sc.get("writable"):
            cmd += ["--writable"]
        for a in args:
            cmd.append(re.sub(r"\{(\w+)\}", lambda m: str(ctx[m.group(1)]), a))
        try:
            p = subprocess.run(cmd, stdout=subprocess.PIPE, stderr=subprocess.PIPE, env=env, timeout=1800)
            code, err = p.returncode, p.stderr.decode(errors="replace")
        except subprocess.TimeoutExpired:
            code, err = -9, "timeout"
        with open(os.path.join(run_out, "stderr.txt"), "w") as f:
            f.write(err)
        for name in os.listdir(run_out):
            if name.endswith(".png"):
                recompress_png(os.path.join(run_out, name))
        return code, err

    t0 = time.time()
    first = None
    if sc.get("script2"):
        # two starts of DS Medic on the same card (for example after a power cut)
        code1, err1 = sim(os.path.join(out, "run1"), sc["script_fn"], sc["args"])
        first = Run(sc, os.path.join(out, "run1"), code1, 0, err1)
        if sc.get("between"):
            sc["between"](ctx)
        code, err = sim(out, sc["script2"], sc["args2"] or [], sc.get("edition2", sc["edition"]))
        err = err1 + err
    else:
        code, err = sim(out, sc["script_fn"], sc["args"])
    wall = time.time() - t0
    r = Run(sc, out, code, wall, err)
    r.first = first
    r.imgs = imgs
    r.ctx = ctx
    c = Checker(r)
    c.no_sanitizer_errors()
    c.no_clipped_text()
    try:
        sc["check"](c)
    except Exception as e:  # a broken check is a failed check
        c.ok(False, f"check raised {type(e).__name__}: {e}")
    if ctx.get("stop"):
        ctx["stop"]()
    if not KEEP:
        # the image copies and NAND backups are big: keep them only when asked
        shutil.rmtree(os.path.join(out, "img"), ignore_errors=True)
        for dirpath, _, files in os.walk(card):
            for name in files:
                p = os.path.join(dirpath, name)
                if os.path.getsize(p) > 32 << 20:
                    os.remove(p)
    return r, c


def main(doc=__doc__, title="DS Medic simulator scenarios"):
    ap = argparse.ArgumentParser(description=doc, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("bindir")
    ap.add_argument("outdir")
    ap.add_argument("--only", default="")
    ap.add_argument("--list", action="store_true")
    ap.add_argument("--jobs", type=int, default=max(1, min(8, os.cpu_count() or 1)))
    ap.add_argument("--keep", action="store_true", help="keep the image copies and NAND backups of the repair runs")
    ap.add_argument("--lang", default="en", choices=list(LANGUAGES), help="the console's language: every text has to "
                    "fit its place on the screen, and reports, logs and what is sent stay in English")
    a = ap.parse_args()
    global KEEP, LANG
    KEEP = a.keep
    LANG = a.lang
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
    lines = [f"{title}: {len(results) - nbad}/{len(results)} passed, "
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
