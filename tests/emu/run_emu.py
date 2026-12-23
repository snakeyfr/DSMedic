#!/usr/bin/env python3
"""DS Medic emulator integration tests.

Boots the real ROMs (DSMedic_TWL.nds, DSMedic_DSpico.nds and DSMedic_Flashcart.nds)
in melonDS through tests/emu/emu_harness: DS mode on an emulated DS Lite (FreeBIOS, generated
firmware, direct boot) with a DLDI SD card that is synced with a folder. The
same scripted user as the simulator scenarios (tests/sim/run_scenarios.py)
drives the ROMs: the ROM names every screen it draws on the no$gba debug
port, so the script can wait for screens. Each run is checked: the screens
reached, the report the ROM wrote to the SD card, the section verdicts and
the privacy masking.

    run_emu.py HARNESS ROMDIR OUTDIR [--only a,b] [--list] [--jobs N]

The same in DSi mode is in run_dsi.py, and with a network in run_online.py.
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
import threading
import time
import urllib.parse
import zlib

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.abspath(os.path.join(HERE, "..", ".."))
sys.path.insert(0, os.path.join(ROOT, "tests", "sim"))
sys.path.insert(0, os.path.join(ROOT, "tests", "tools"))
import nandcrypt  # noqa: E402
import run_scenarios as sim  # noqa: E402  (shared script builder and card contents)

# melonDS's generated firmware: these must never appear in a privacy-mode report
FW_MAC = "00:09:BF:11:22:33"
FW_NICK = "melonDS"

# The server built into the ROMs. "make SERVER=" builds them without one.
_server = os.path.join(ROOT, "build", "server.txt")
SERVER = open(_server).read().strip() if os.path.exists(_server) else ""


BUILDS = {"DSMedic_TWL.nds": "twl", "DSMedic_DSpico.nds": "pico", "DSMedic_Flashcart.nds": "flash"}
NAND_LOCK = threading.Lock()  # one at a time: a whole NAND is 240 MB


def encrypted(name, outroot):
    """A NAND image of build/testimg as it is in a DSi: encrypted, for a console that does not exist."""
    image, nand = os.path.join(sim.IMG, name), os.path.join(outroot, name + ".encrypted")
    with NAND_LOCK:
        if not os.path.exists(nand) or os.path.getmtime(nand) < os.path.getmtime(image):
            with open(nand + ".new", "wb") as f:
                f.write(nandcrypt.encrypt(open(image, "rb").read()))
            os.replace(nand + ".new", nand)
    return nand


def card_dsi(root):
    """TWiLight Menu++ on a DSi's own SD card."""
    sim.card_twl(root)
    os.remove(os.path.join(root, "nand.bin"))  # only zeros, and larger than the emulated card


class EmuRun:
    def __init__(self, sc, outdir, code, wall, log, sd):
        self.sc = sc
        self.dir = outdir
        self.code = code
        self.wall = wall
        self.log = log
        self.sd = self.card = sd
        self.first = None  # the run before this one, with the same card and NAND
        self.nand = self.nand_before = None  # a DSi's NAND after the run and before it, encrypted
        self.imgs = {}

        def read(*p):
            path = os.path.join(sd, *p[1:]) if p[0] == "sd" else os.path.join(outdir, *p)
            return open(path, encoding="utf-8", errors="replace").read() if os.path.exists(path) else None

        self.snaps = (read("snapshots.txt") or "").splitlines()
        self.screens = (read("screens.txt") or "").split()
        self.result = dict(l.split("=", 1) for l in (read("result.txt") or "").splitlines() if "=" in l)
        self.report = read("sd", "DSMedic", "DSMedic_Report.txt")
        self.repair_log = read("sd", "DSMedic", "repair_log.txt")
        self.settings = read("sd", "DSMedic", "settings.ini")
        self.fsck = read("fsck.txt")
        self.files = read("files.txt")


class EmuChecker:
    def __init__(self, run):
        self.r = run
        self.results = []

    def ok(self, cond, what):
        self.results.append((bool(cond), what))
        return cond

    def exit_ok(self, reason=None):
        why = self.r.result.get("reason", "?")
        good = self.r.code == 0 and (reason is None or reason in why)
        return self.ok(good, f"harness exit 0{' (' + reason + ')' if reason else ''} "
                             f"(got {self.r.code}: {why}, last screen '{self.r.result.get('last_screen', '-')}')")

    def reached(self, *names):
        """The screens were drawn, in this order."""
        pos = 0
        for n in names:
            pat = n[:-1] if n.endswith("*") else None
            while pos < len(self.r.snaps) and not (
                    self.r.snaps[pos].startswith(pat) if pat is not None else self.r.snaps[pos] == n):
                pos += 1
            if not self.ok(pos < len(self.r.snaps), f"screen '{n}' reached"):
                return False
            pos += 1
        return True

    def report_saved(self):
        return self.ok(self.r.report is not None and len(self.r.report) > 2000,
                       "SD card has DSMedic/DSMedic_Report.txt (%d bytes)" % len(self.r.report or ""))

    def text(self, pattern, present=True):
        found = re.search(pattern, self.r.report or "", re.M) is not None
        return self.ok(found == present, f"report {'contains' if present else 'lacks'} /{pattern}/")

    def sec_text(self, title, pattern, present=True):
        """Like text(), but only inside one section of the report."""
        m = re.search(r"^\[" + re.escape(title) + r"\].*?(?=^\[|\Z)", self.r.report or "", re.M | re.S)
        found = m is not None and re.search(pattern, m.group(0), re.M) is not None
        return self.ok(m is not None and found == present,
                       f"[{title}] {'contains' if present else 'lacks'} /{pattern}/" + ("" if m else " (no section)"))

    def log_text(self, pattern, count=None):
        """DSMedic/repair_log.txt on the card has the pattern (count times)."""
        n = len(re.findall(pattern, self.r.repair_log or "", re.M))
        if count is not None:
            return self.ok(n == count, f"repair_log.txt has /{pattern}/ {count} time(s) (got {n})")
        return self.ok(n > 0, f"repair_log.txt contains /{pattern}/")

    def section(self, title, *allowed, min_score=None):
        m = re.search(r"^\[" + re.escape(title) + r"\]\s+(?:Score: (\d+)/100 \(\w+\)\s+)?Status: (\w+)",
                      self.r.report or "", re.M)
        if not m:
            return self.ok(False, f"[{title}] in the report")
        score = int(m.group(1)) if m.group(1) else None
        good = m.group(2) in allowed and (min_score is None or (score is not None and score >= min_score))
        return self.ok(good, f"[{title}] status in {'/'.join(allowed)}"
                             f"{', score >= %d' % min_score if min_score is not None else ''} "
                             f"(got {m.group(2)} {score})")

    def durations_sane(self, max_ms=600000):
        """Every section's run time is plausible (catches a clock that jumps)."""
        bad = [(t, int(ms)) for t, ms in re.findall(r"^\[(.+?)\].*\((\d+) ms\)$", self.r.report or "", re.M)
               if int(ms) > max_ms]
        return self.ok(not bad, f"section run times under {max_ms // 1000} s" + (f" (got {bad[:3]})" if bad else ""))

    def number(self, pattern, lo, hi):
        """A number captured by pattern's first group is within [lo, hi]."""
        m = re.search(pattern, self.r.report or "", re.M)
        got = float(m.group(1)) if m else None
        return self.ok(got is not None and lo <= got <= hi, f"report /{pattern}/ in [{lo}, {hi}] (got {got})")

    def section_absent(self, title):
        return self.ok(not re.search(r"^\[" + re.escape(title) + r"\]", self.r.report or "", re.M),
                       f"[{title}] not in the report")

    def overall(self, lo):
        m = re.search(r"^OVERALL HEALTH: (\d+)/100", self.r.report or "", re.M)
        got = int(m.group(1)) if m else None
        return self.ok(got is not None and got >= lo, f"overall health >= {lo} (got {got})")

    def file(self, rel, present=True):
        return self.ok(os.path.exists(os.path.join(self.r.sd, rel)) == present,
                       f"SD card {'has' if present else 'lacks'} {rel}")

    def privacy(self):
        rep = self.r.report or ""
        self.ok(FW_MAC not in rep, "firmware MAC address masked")
        self.ok("00:09:BF:xx:xx:xx" in rep, "masked MAC shown as 00:09:BF:xx:xx:xx")
        self.ok(re.search(r"Nickname \.+ \(hidden, %d chars\)" % len(FW_NICK), rep) is not None,
                "nickname hidden")

    def shot_text(self, name, pattern, run=None):
        """There is a screenshot of this name. The emulator's pictures have no text to compare, unlike the simulator's."""
        r = run or self.r
        return self.ok(any(re.match(r"\d+_" + re.escape(name) + r"\.png$", s) for s in r.screens), f"screenshot {name}")

    def nand_changes(self):
        """The numbers of the NAND's sectors that are not what they were before the run."""
        out, step = [], 1 << 20
        with open(self.r.nand, "rb") as now, open(self.r.nand_before, "rb") as old:
            for at in range(0, max(os.path.getsize(self.r.nand), os.path.getsize(self.r.nand_before)), step):
                a, b = now.read(step), old.read(step)
                if a != b:
                    out += [(at + i) // 512 for i in range(0, step, 512) if a[i:i + 512] != b[i:i + 512]]
        return out

    def nand_unchanged(self):
        n = self.nand_changes()
        return self.ok(not n, "not one byte of the NAND was changed" + (f": sectors {n[:8]}..." if n else ""))

    def decrypt_nand(self):
        """Makes c.r.imgs["nand"], the NAND after the run as an image that sim.FatImage and fsck.fat can read."""
        img = os.path.join(self.r.dir, "nand.img")
        os.makedirs(os.path.join(self.r.dir, "img"), exist_ok=True)
        with NAND_LOCK, open(img, "wb") as f:
            f.write(nandcrypt.decrypt(open(self.r.nand, "rb").read()))
        self.r.imgs["nand"] = img
        return img

    def fsck_clean(self):
        """fsck.fat found nothing to repair on the card image after the run."""
        out = self.r.fsck or "(fsck not run)"
        good = out.startswith("rc=0") and not re.search(r"(?i)dirty|corrupt|lost|differ|invalid|free cluster summary wrong", out)
        return self.ok(good, "fsck.fat: card file system consistent after the ROM wrote to it" +
                       ("" if good else ": " + " / ".join(out.splitlines()[:4])))

    def files_intact(self):
        """Every file of the card image's manifest is still there, unchanged."""
        first = (self.r.files or "(not checked)").splitlines()[0]
        m = re.match(r"ok (\d+) bad (\d+)", first)
        good = m is not None and int(m.group(1)) > 0 and int(m.group(2)) == 0
        return self.ok(good, "every file on the card is unchanged (size and CRC-32): " + first +
                       ("" if good else " " + " / ".join((self.r.files or "").splitlines()[1:4])))

    def no_emulator_errors(self):
        bad = [l for l in self.r.log.splitlines()
               if re.search(r"undefined instruction|data abort|prefetch abort|exception|guru", l, re.I)]
        return self.ok(not bad, "no CPU exceptions in the emulator log" + (f": {bad[0]}" if bad else ""))


# ---------------------------------------------------------------------------
# scenarios

SCENARIOS = []


def scenario(name, rom, card=None, jit=True, sd_image=None, desc="", args=(), sd_prep=None,
             settings=sim.SETTINGS_OFF, prep=None, dsi=None, dldi=False, then=None, again=()):
    """card: function filling the SD folder (fresh 64 MB FAT16 image synced
    with it); sd_image: a card image from build/testimg, copied for the run;
    sd_prep(path): damages that copy first; args: more harness options;
    settings: DSMedic/settings.ini on the card before the run, as in the
    simulator scenarios (None: no file, a first start); prep(ctx): starts
    what the run needs, with ctx["out"] and ctx["sd"], and can set
    ctx["args"] and ctx["stop"]; dsi: the console is a DSi in DSi mode, with
    this NAND from build/testimg (the run gets a copy of it), and its card is
    in its own SD slot, or with dldi in a flashcart; then(s): the user at a
    second start with the same card and NAND (args are for the first one,
    which is c.r.first, and again for this one)."""
    def deco(fn):
        SCENARIOS.append(dict(name=name, rom=rom, card=card, jit=jit, sd_image=sd_image, script_fn=fn,
                              desc=desc, args=list(args), sd_prep=sd_prep, settings=settings, prep=prep,
                              dsi=dsi, dldi=dldi, then=then, again=list(again)))
        fn.check = None
        return fn
    return deco


def common_basic(c, build, storage=("PASS", "WARN"), storage_min=85):
    c.exit_ok("powered off")
    c.no_emulator_errors()
    c.reached("splash", "DS Medic", "work", "results", "msg Report saved")
    c.ok(not any(n.startswith(("msg Basic", "ask3 DSi")) for n in c.r.snaps), "after the first start it says no more")
    c.report_saved()
    c.text(r"^Build     : " + re.escape(build) + "$")
    c.text(r"^Console   : Nintendo DS Lite / emulator: melonDS \(DS mode \(Basic Health Check\)\)")
    c.text(r"^Generated : 2026-12-20 12:0\d \(console clock\)")
    c.overall(90)
    c.section("Firmware & Settings", "PASS", min_score=100)
    c.section("Storage / SD Card", *storage, min_score=storage_min)
    c.section("Battery & Power", "PASS", min_score=100)
    c.section("Clock (RTC)", "PASS", min_score=100)
    c.section("Memory Test", "PASS", min_score=100)
    c.durations_sane()
    c.text(r"\[PASS\] RTC is ticking")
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


@scenario("flash_dslite_basic", "DSMedic_Flashcart.nds", sim.card_r4,
          desc="Flashcart build on a DS Lite: Basic Health Check, report, every System Info page, exit")
def _(s):
    s.boot().quick_check().save_report()
    s.press("B").sysinfo().exit()


def _check(c):
    common_basic(c, "Flashcart build")
    c.reached(*sim.INFO_PAGES, "ask Exit")
    c.section("Setup Check", "PASS", "INFO")
    c.text(r"Pico Launcher|_pico", present=False)  # this card is no DSpico, so it needs none of its files


SCENARIOS[-1]["check"] = _check


@scenario("pico_dslite_basic", "DSMedic_DSpico.nds", sim.card_pico,
          desc="DSpico build on a DS Lite: Basic Health Check, report, every System Info page, exit")
def _(s):
    s.boot().quick_check().save_report()
    s.press("B").sysinfo().exit()


def _check(c):
    common_basic(c, "DSpico build")
    c.reached(*sim.INFO_PAGES, "ask Exit")
    c.section("Setup Check", "PASS", min_score=100)
    c.text(r"\[PASS\] Pico Launcher \(_picoboot\.nds\) OK")
    c.text(r"Card \.+ in use by your .+ \(running from\s+it\)")  # long card names wrap
    for page in sim.INFO_PAGES:
        c.ok(any(re.match(r"\d+_sysinfo_" + page[2:] + r"\.png$", f) for f in c.r.screens),
             f"screenshot sysinfo_{page[2:]}")


SCENARIOS[-1]["check"] = _check


@scenario("pico_dslite_basic_interp", "DSMedic_DSpico.nds", sim.card_pico, jit=False,
          desc="the same on melonDS's interpreter (no JIT): slower, closer timing")
def _(s):
    s.boot().quick_check().save_report()
    s.press("B").exit()


def _check(c):
    common_basic(c, "DSpico build")


SCENARIOS[-1]["check"] = _check


@scenario("twl_dslite_basic", "DSMedic_TWL.nds", sim.card_twl,
          desc="TWiLight Menu++ build on a DS Lite flashcart: basic check, Setup Check, slots")
def _(s):
    s.boot().quick_check().save_report()
    s.press("B")
    s.simple("setup", "setup", "setup_check")
    s.simple("slots", "slots", "slots")
    s.exit()


def _check(c):
    # melonDS's own 64 MB card is FAT16 with 4 KB clusters: the TWiLight
    # build must give the nds-bootstrap advice
    common_basic(c, "TWiLight Menu++ build", storage=("WARN",), storage_min=75)
    c.text(r"\[WARN\] FAT16 - nds-bootstrap needs FAT32 for best results")
    c.text(r"\[WARN\] Cluster size 4\.0 KB - 32 KB recommended")
    c.reached("setup", "slots", "ask Exit")
    c.section("Setup Check", "PASS", "WARN")
    c.text(r"TWiLight Menu\+\+")
    c.text(r"nds-bootstrap")


SCENARIOS[-1]["check"] = _check


@scenario("twl_dslite_fat32", "DSMedic_TWL.nds", sd_image="fat32.img",
          desc="TWiLight Menu++ build on a well-prepared 2.2 GB FAT32 card: checks, storage speed test, fsck")
def _(s):
    s.boot().quick_check().save_report()
    s.press("B")
    s.simple("speed", "speed", "speed")
    s.simple("setup", "setup", "setup_check")
    s.exit()


def _check(c):
    common_basic(c, "TWiLight Menu++ build", storage=("PASS",), storage_min=100)
    c.text(r"File system \.+ FAT32")
    c.text(r"\[PASS\] Cluster size 32 KB \(recommended\)")
    c.text(r"\[PASS\] Partition aligned to 4 MB \(sector 8192\)")
    c.text(r"\[PASS\] Backup boot sector matches")
    c.text(r"\[PASS\] FAT copies are identical")
    c.text(r"Partition 1 \.+ 0C FAT32 \(LBA\) @8192")
    c.text(r"\[INFO\] No NAND on this console: nothing to back up")
    c.text(r"\[PASS\] BOOT\.NDS \(TWiLight launcher\) OK")
    c.reached("speed", "setup", "ask Exit")
    c.section("Setup Check", "PASS", min_score=100)
    c.fsck_clean()


SCENARIOS[-1]["check"] = _check


@scenario("pico_dslite_interactive", "DSMedic_DSpico.nds", sim.card_pico,
          desc="digitizer suite, buttons and hinge, display, speakers and mic, Wi-Fi scan, full report")
def _(s):
    s.boot()
    s.touch_all(dsi_mode=False)
    s.buttons()
    s.until("input").press("B")
    s.display()
    s.audio()
    s.wifi_scan()
    s.full_report(thorough=True)
    s.exit()


def _check(c):
    c.exit_ok("powered off")
    c.no_emulator_errors()
    c.reached("touch_accuracy_result", "touch_jitter_result", "touch_paint", "touch", "buttons",
              "display", "audio", "wifi_scan", "wifi", "msg Report saved", "ask Exit")
    c.report_saved()
    c.section("Touch Screen", "PASS", min_score=90)
    c.section("Buttons & Hinge", "PASS", min_score=90)
    c.section("Display", "PASS", min_score=90)
    c.section("Audio", "PASS", "WARN")
    c.section("Wi-Fi Scan", "PASS", "WARN", "INFO")
    c.text(r"Wi-Fi radio works: 1 network found")  # melonDS's built-in access point
    # DSWiFi takes ARM9 timer 3: the clock must survive the Wi-Fi scan
    c.number(r"Scan time \.+ (\d+) ms", 500, 30000)
    c.section("Clock (RTC)", "PASS", min_score=100)
    c.text(r"\[PASS\] RTC is ticking")
    c.durations_sane()
    c.overall(90)
    c.privacy()


SCENARIOS[-1]["check"] = _check


@scenario("flash_dslite_network", "DSMedic_Flashcart.nds", sim.card_r4,
          desc="Network test: melonDS's access point lets the DS join but hands out no address")
def _(s):
    s.boot()
    s.network()
    s.full_report()
    s.exit()


def _check(c):
    c.exit_ok("powered off")
    c.no_emulator_errors()
    c.reached("ask Network Test", "network", "msg Report saved", "ask Exit")
    c.report_saved()
    c.section("Network", "FAIL", "WARN")
    c.number(r"Connected to access point in (\d+) ms", 1, 30000)
    c.text(r"\[FAIL\] No IP address \(DHCP failed\)")
    c.text(r"DHCP timed out")
    c.text(r"Signal 0%", present=False)  # not measured is not 0%
    c.durations_sane()
    c.privacy()


SCENARIOS[-1]["check"] = _check


@scenario("flash_dslite_first_start", "DSMedic_Flashcart.nds", sim.card_r4, settings=None,
          desc="a first start on a DS Lite: the diagnostics question (opt out), results in plain words and with scores, "
               "the clock accuracy test against the clock chip, Install Tools (cancelled), the changelog, "
               "Show IDs and hiding them again; settings.ini written through the card's FAT driver")
def _(s):
    s.until("splash").shot("splash").until("msg Basic Health Check").shot("basic_notice").press("A")
    s.consent("B").until("DS Medic").shot("main_menu")
    s.quick_check().press("Y").until("results scores").shot("scores").press("B")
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
    s.until("results scores").shot("report_results").press("B")
    s.exit()


def _check(c):
    c.exit_ok("powered off")
    c.no_emulator_errors()
    c.reached("splash", "msg Basic Health Check", "ask Diagnostics", "DS Medic", "results", "results scores",
              "ask3 Clock Accuracy", "extra", ("ask" if SERVER else "msg") + " Install Tools", "changelog",
              "ask Show IDs?", "msg Report saved",
              "results scores", "ask Exit")
    c.ok(not any(n.startswith("msg What's new") for n in c.r.snaps), "no \"What's new\" at a first start")
    st = c.r.settings or ""
    c.ok("diagnostics=off" in st, "settings.ini: diagnostics=off (opted out)")
    c.ok("last_version=" + sim.VERSION in st, f"settings.ini: last_version={sim.VERSION}")
    c.ok("results=scores" in st, "settings.ini: results=scores (Y on the results)")
    c.file("DSMedic/settings.tmp", present=False)
    c.file("DSMedic/outbox", present=False)  # opted out: nothing waits to be sent
    c.report_saved()
    c.section("More Tests", "PASS", "INFO")
    c.number(r"Clock rate \.+ ([+-]?\d+) ppm", -60, 60)  # the clock chip and the CPU agree
    c.durations_sane()
    c.privacy()  # the IDs were hidden again before the report


SCENARIOS[-1]["check"] = _check


EMU_FEEDBACK = "Hi from melonDS! 2 ideas: (a) more tests, (b) a faster scan?"
EMU_FEEDBACK_SENT = EMU_FEEDBACK.replace(FW_NICK, "(hidden)")  # the console's nickname is hidden


@scenario("flash_dslite_feedback", "DSMedic_Flashcart.nds", sim.card_r4,
          desc="Send Feedback on the real ROM, which cannot reach a server here: an idea typed with the stylus "
               "on the on-screen keyboard (Shift, symbols; the console's nickname in it is hidden), the QR code "
               "for a GitHub issue, and a copy saved through the card's FAT driver")
def _(s):
    s.boot().menu("feedback").until("Send Feedback").press("DOWN").press("A")
    s.until("How is DS Medic?")
    for _ in range(5):  # to "Skip the rating"
        s.press("DOWN")
    s.press("A").until("keyboard").shot("keyboard")
    sim.kb_type(s, EMU_FEEDBACK).shot("typed")
    sim.kb_tap(s, sim.KB_DONE)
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


def _check(c):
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
    text = sim.decode_qr(c, "issue_qr")
    if text is not None:
        c.ok(text.startswith("https://github.com/snakeyfr/DSMedic/issues/new?title=Feedback%3A+Idea+"),
             f"the QR code on the real ROM opens a new issue ({text[:80]!r})")
        body = (urllib.parse.parse_qs(urllib.parse.urlsplit(text).query).get("body") or [""])[0]
        c.ok(body.startswith(EMU_FEEDBACK_SENT + "\n\n---\n"), f"the issue body starts with the message ({body[:70]!r})")
        c.ok(EMU_FEEDBACK not in body, "the console's nickname is not in the QR code's message")


SCENARIOS[-1]["check"] = _check


# kinds of damage made, problems that must be gone afterwards, repairs Repair Mode makes. On FAT32 the
# console's own FAT driver (FatFs) rewrites a damaged FSInfo sector as soon as DS Medic saves the report,
# so that problem is gone before Repair Mode gets to it: four repairs for five problems.
CARD_FAULTS = {
    "fat32": (["lost", "fatdiff", "dirty", "fsinfo", "backup"],
              [r"FAT copies differ", r"not safely removed", r"FSInfo sector damaged", r"Backup boot sector differs",
               r"lost cluster"], 4),
    "fat16": (["lost", "fatdiff", "dirty"], [r"FAT copies differ", r"not safely removed", r"lost cluster"], 3),
}


def card_repairs(s, n):
    """Full Report (thorough), then n card repairs from Repair Mode, then the report again."""
    s.boot().menu("report").until("ask Generate Full Report").press("A")
    s.until("msg Report saved", 400000).press("A")
    s.until("ask Problems found").shot("offer").press("A")
    s.until("msg Repair Mode").press("A")
    for i in range(n):
        s.until("repair list").press("A").until("repair detail").press("A")
        s.until("warning").press("A")
        s.until("msg Repaired", 200000).shot(f"repaired_{i + 1}").press("A")
    s.until("repair list").shot("repair_list_after").press("B")
    s.until("results").save_report(exists="A")
    return s.press("B").exit()


def check_card_repairs(c, fs):
    kinds, problems, n = CARD_FAULTS[fs]
    c.exit_ok("powered off")
    c.no_emulator_errors()
    c.reached("ask Problems found", "msg Repair Mode", "repair list", *(["msg Repaired"] * n), "results",
              "msg Report saved", "ask Exit")
    c.report_saved()
    c.text(r"^\[Repair Mode\]")
    c.log_text(r"Card: .*: repaired and verified", count=n)
    c.log_text(r"put back|failed", count=0)
    for t in problems:
        c.sec_text("Storage / SD Card", t, present=False)
    c.fsck_clean()
    c.files_intact()
    c.privacy()


# fat32.img: melonDS's own FAT driver cannot mount fat32_small.img (too few clusters for FAT32, the
# quirk DS Medic warns about) and would format a new card instead
@scenario("twl_dslite_repair_card", "DSMedic_TWL.nds", sd_image="fat32.img",
          sd_prep=lambda img: sim.card_faults(dict(sd=img), CARD_FAULTS["fat32"][0]),
          desc="Repair Mode on a FAT32 card with five faults, through the DLDI driver: each repair is written, "
               "read back and checked, and fsck.fat agrees afterwards")
def _(s):
    card_repairs(s, CARD_FAULTS["fat32"][2])


def _check(c):
    check_card_repairs(c, "fat32")


SCENARIOS[-1]["check"] = _check


@scenario("flash_dslite_repair_fat16", "DSMedic_Flashcart.nds", sd_image="fat16.img",
          sd_prep=lambda img: sim.card_faults(dict(sd=img), CARD_FAULTS["fat16"][0]),
          desc="Flashcart build: the same on a FAT16 card with files (FAT copies differ, dirty flag, lost "
               "clusters); no file may change")
def _(s):
    card_repairs(s, CARD_FAULTS["fat16"][2])


def _check(c):
    check_card_repairs(c, "fat16")


SCENARIOS[-1]["check"] = _check


@scenario("flash_dslite_clock_power", "DSMedic_Flashcart.nds", sim.card_r4, args=["--rtc-reset"], again=["--rtc-low"],
          then=lambda s: s.boot().quick_check(offer="B").save_report(exists="A").press("B").exit(),
          desc="A clock chip that had no power, and at the second start one whose power was only low: DS Medic sees both "
               "signs although reading them clears them, and the date that is still right stays")
def _(s):
    s.boot().quick_check(offer="B").save_report().press("B").exit()


def _check(c):
    c.exit_ok("powered off")
    c.no_emulator_errors()
    c.report_saved()
    first, now = c.r.first.report or "", c.r.report or ""
    c.ok("Power-loss flag set" in first and "Clock is at its reset value (2000-01-01)" in first,
         "first start: the clock had no power and shows its first day")
    c.ok("Low-voltage flag" not in first, "first start: no other sign")
    c.ok("Low-voltage flag set" in now and "Date/time valid: 2026-12-20" in now, "second start: low power, the date is still there")
    c.ok("Power-loss flag" not in now, "second start: no other sign")


SCENARIOS[-1]["check"] = _check


def keep_firmware(ctx):
    ctx["args"] += ["--save-firmware", os.path.join(ctx["out"], "firmware.bin")]


@scenario("pico_dslite_repair_fw_clock", "DSMedic_DSpico.nds", sim.card_pico, args=["--fw-bad-copy", "--rtc-reset"],
          prep=keep_firmware,
          desc="Repair Mode on the real firmware flash and clock chip (emulated): damaged settings copy rebuilt "
               "(after the L+R+A warning and a firmware backup), reset clock set, Stuck Pixel Fixer run")
def _(s):
    s.boot().display(answers=("A", "B", "B", "B"))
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
    s.until("msg Still stuck").press("A")
    s.until("repair list").shot("repair_list_after").press("B")
    s.until("results").save_report()
    s.press("B").exit()


def _check(c):
    c.exit_ok("powered off")
    c.no_emulator_errors()
    c.reached("ask Problems found", "warning strong", "msg Repaired", "clock editor", "msg Clock set",
              "pixel run", "msg Still stuck", "results", "msg Report saved", "ask Exit")
    c.report_saved()
    c.section("Clock (RTC)", "PASS", min_score=100)
    c.section("Firmware & Settings", "PASS", min_score=100)
    c.text(r"One settings copy is damaged", present=False)
    c.log_text(r"Clock: wrong or reset: clock set to \d{4}-\d\d-\d\d \d\d:\d\d and checked", count=1)
    c.log_text(r"settings copy B rebuilt from copy A and verified", count=1)
    c.log_text(r"Stuck Pixel Fixer: Both screens, whole screen for \d+ min: the pixel is still stuck", count=1)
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


SCENARIOS[-1]["check"] = _check


# ---------------------------------------------------------------------------
# runner

def run_one(sc, harness, romdir, outroot):
    out = os.path.join(outroot, sc["name"])
    shutil.rmtree(out, ignore_errors=True)
    os.makedirs(out)
    sd = os.path.join(out, "sd")
    os.makedirs(sd)
    image = None
    if sc["sd_image"]:
        image = os.path.join(out, "card.img")
        subprocess.run(["cp", "--sparse=always", os.path.join(sim.IMG, sc["sd_image"]), image], check=True)
        if sc["settings"] is not None:  # before the damage: mtools must not meet a damaged file system
            image_put(image, "DSMedic/settings.ini", sc["settings"].encode(), out)
        if sc["sd_prep"]:
            sc["sd_prep"](image)
    else:
        sc["card"](sd)
        if sc["settings"] is not None:
            sim.put(sd, "DSMedic/settings.ini", sc["settings"].encode())
    ctx = dict(out=out, sd=sd, card=sd, roms=romdir, args=[], stop=lambda: None)
    if sc["dsi"]:
        ctx["nand"], ctx["nand_before"] = os.path.join(out, "nand.bin"), encrypted(sc["dsi"], outroot)
        shutil.copyfile(ctx["nand_before"], ctx["nand"])
    if sc["prep"]:
        sc["prep"](ctx)
    try:
        return run_script(sc, harness, romdir, out, sd, image, ctx)
    finally:
        ctx["stop"]()
        # large, and only useful while running
        for where in (out, sd, os.path.join(sd, "DSMedic")):
            for name in os.listdir(where) if os.path.isdir(where) else ():
                if name.startswith("nand") and os.path.getsize(os.path.join(where, name)) > 1 << 20:
                    os.remove(os.path.join(where, name))


def start(sc, harness, romdir, out, sd, image, ctx, user, args):
    """Turns the console on once: user(s) writes down what the scripted user does."""
    notice = sim.start_notice(BUILDS[sc["rom"]], "dsi" if sc["dsi"] else "dslite", sd)
    if image:  # its settings.ini is not in the folder
        notice = None if "last_version=" in (sc["settings"] or "") else "basic"
    s = sim.Script(basic=not sc["dsi"], notice=notice)
    user(s)
    os.makedirs(out, exist_ok=True)
    script = os.path.join(out, "script.txt")
    with open(script, "w") as f:
        f.write(s.text())
    cmd = [harness, os.path.join(romdir, sc["rom"]), out, "--script", script]
    cmd += ["--sd-image", image] if image else ["--sd", sd]
    if sc["dsi"]:
        cmd += ["--nand", ctx["nand"]] + ([] if sc["dldi"] else ["--sd-slot"])
    if not sc["jit"]:
        cmd.append("--no-jit")
    cmd += args + ctx["args"]
    t0 = time.time()
    try:
        p = subprocess.run(cmd, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=900)
        code, log = p.returncode, p.stdout.decode("utf-8", "replace")
    except subprocess.TimeoutExpired as e:
        code, log = -1, (e.stdout or b"").decode("utf-8", "replace") + "\n(timed out)"
    wall = time.time() - t0
    with open(os.path.join(out, "harness.txt"), "w") as f:
        f.write(log)
    return code, wall, log


def run_script(sc, harness, romdir, out, sd, image, ctx):
    first = None
    if sc["then"]:
        d = os.path.join(out, "run1")
        first = EmuRun(sc, d, *start(sc, harness, romdir, d, sd, image, ctx, sc["script_fn"], sc["args"]), sd)
        code, wall, log = start(sc, harness, romdir, out, sd, image, ctx, sc["then"], sc["again"])
        wall += first.wall
    else:
        code, wall, log = start(sc, harness, romdir, out, sd, image, ctx, sc["script_fn"], sc["args"])
    if image:
        manifest = os.path.join(sim.IMG, sc["sd_image"] + ".manifest")
        inspect_image(image, sd, out, manifest if os.path.exists(manifest) else None)
    # FAT image files are large and only useful while running
    for junk in ("sd.img", "sd.img.idx", "card.img", "partition.img", "run1/sd.img", "run1/sd.img.idx"):
        try:
            os.remove(os.path.join(out, junk))
        except OSError:
            pass
    run = EmuRun(sc, out, code, wall, log, sd)
    run.ctx, run.first = ctx, first
    run.nand, run.nand_before = ctx.get("nand"), ctx.get("nand_before")
    c = EmuChecker(run)
    try:
        sc["check"](c)
    except Exception as e:  # a broken check is a failed check
        c.ok(False, f"check raised {type(e).__name__}: {e}")
    return run, c


def check_files(image, lba, manifest, out):
    """Compares every file of the image's manifest ("F /path size crc32") with the card after the run."""
    tmp = os.path.join(out, "files")
    shutil.rmtree(tmp, ignore_errors=True)
    os.makedirs(tmp)
    subprocess.run(["mcopy", "-s", "-n", "-i", f"{image}@@{lba * 512}", "::/", tmp],
                   stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    ok, bad = 0, []
    for line in open(manifest, encoding="utf-8"):
        f = line.rstrip("\n").split(" ")
        if f[0] != "F":
            continue
        path, size, crc = " ".join(f[1:-2]), int(f[-2]), f[-1]
        p = os.path.join(tmp, path.lstrip("/"))
        data = open(p, "rb").read() if os.path.exists(p) else None
        if data is not None and len(data) == size and "%08x" % (zlib.crc32(data) & 0xFFFFFFFF) == crc:
            ok += 1
        else:
            bad.append(f"{path}: {'missing' if data is None else 'changed'}")
    shutil.rmtree(tmp, ignore_errors=True)
    with open(os.path.join(out, "files.txt"), "w") as fo:
        fo.write(f"ok {ok} bad {len(bad)}\n" + "".join(b + "\n" for b in bad))


def partition_of(image):
    """First sector and length of the card image's file system."""
    with open(image, "rb") as f:
        mbr = f.read(512)
    lba, count = struct.unpack_from("<II", mbr, 0x1BE + 8)
    if mbr[510:512] != b"\x55\xaa" or mbr[0x1BE + 4] == 0:
        lba, count = 0, os.path.getsize(image) // 512  # no partition table
    return lba, count


def image_put(image, rel, data, out):
    """Writes a file onto a card image (mtools), making its folders."""
    img = f"{image}@@{partition_of(image)[0] * 512}"
    parts = rel.split("/")
    for i in range(1, len(parts)):
        subprocess.run(["mmd", "-i", img, "::/" + "/".join(parts[:i])],
                       stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)  # fails when it is there already
    tmp = os.path.join(out, "put.tmp")
    with open(tmp, "wb") as f:
        f.write(data)
    subprocess.run(["mcopy", "-o", "-i", img, tmp, "::/" + rel], check=True,
                   stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    os.remove(tmp)


def inspect_image(image, sd, out, manifest=None):
    """Copies the report and the repair log out of a card image (mtools),
    checks the file system with fsck.fat (read-only) and, with a manifest,
    that every file is unchanged."""
    lba, count = partition_of(image)
    os.makedirs(os.path.join(sd, "DSMedic"), exist_ok=True)
    for name in ("DSMedic_Report.txt", "repair_log.txt"):
        subprocess.run(["mcopy", "-n", "-i", f"{image}@@{lba * 512}", "::/DSMedic/" + name,
                        os.path.join(sd, "DSMedic", name)],
                       stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    part = os.path.join(out, "partition.img")
    subprocess.run(["dd", f"if={image}", f"of={part}", "bs=512", f"skip={lba}", f"count={count}",
                    "conv=sparse", "status=none"], check=True)
    p = subprocess.run(["fsck.fat", "-n", part], stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
    with open(os.path.join(out, "fsck.txt"), "w") as f:
        f.write(f"rc={p.returncode}\n" + p.stdout.decode("utf-8", "replace"))
    if manifest:
        check_files(image, lba, manifest, out)


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("harness")
    ap.add_argument("romdir")
    ap.add_argument("outdir")
    ap.add_argument("--only", default="")
    ap.add_argument("--list", action="store_true")
    ap.add_argument("--jobs", type=int, default=min(4, os.cpu_count() or 1))
    a = ap.parse_args()
    if a.list:
        for sc in SCENARIOS:
            print(f"{sc['name']:28} {sc['desc']}")
        return 0
    only = set(x for x in a.only.split(",") if x)
    todo = [sc for sc in SCENARIOS if not only or sc["name"] in only]
    os.makedirs(a.outdir, exist_ok=True)
    results = []
    with concurrent.futures.ThreadPoolExecutor(max_workers=max(1, a.jobs)) as ex:
        futs = {ex.submit(run_one, sc, os.path.abspath(a.harness), os.path.abspath(a.romdir),
                          os.path.abspath(a.outdir)): sc for sc in todo}
        for f in concurrent.futures.as_completed(futs):
            results.append(f.result())
    results.sort(key=lambda rc: [s["name"] for s in SCENARIOS].index(rc[0].sc["name"]))
    lines, summary, failed = [], [], 0
    total = passed = 0
    for run, c in results:
        bad = [w for ok, w in c.results if not ok]
        total += len(c.results)
        passed += len(c.results) - len(bad)
        failed += bool(bad)
        frames = run.result.get("frames", "?")
        lines.append(f"{'PASS' if not bad else 'FAIL'}  {run.sc['name']:28} {len(c.results) - len(bad):3}/"
                     f"{len(c.results):<3} checks  {frames:>6} frames  {run.wall:5.1f} s  {run.sc['desc']}")
        for w in bad:
            lines.append(f"      x {w}")
        summary.append(dict(name=run.sc["name"], ok=not bad, checks=len(c.results), failed=bad,
                            frames=frames, seconds=round(run.wall, 1),
                            results=[dict(ok=ok, what=w) for ok, w in c.results]))
    lines.append(f"\n{len(results) - failed}/{len(results)} emulator scenarios passed, "
                 f"{passed}/{total} checks OK")
    text = "\n".join(lines) + "\n"
    print(text, end="")
    with open(os.path.join(a.outdir, "summary.txt"), "w") as f:
        f.write(text)
    with open(os.path.join(a.outdir, "summary.json"), "w") as f:
        json.dump(summary, f, indent=1)
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
