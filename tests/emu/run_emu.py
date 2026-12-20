#!/usr/bin/env python3
"""DS Medic emulator integration tests.

Boots the real ROMs (DSMedic_Pico.nds and DSMedic_TWL.nds) in melonDS through
tests/emu/emu_harness: DS mode on an emulated DS Lite (FreeBIOS, generated
firmware, direct boot) with a DLDI SD card that is synced with a folder. The
same scripted user as the simulator scenarios (tests/sim/run_scenarios.py)
drives the ROMs: the ROM names every screen it draws on the no$gba debug
port, so the script can wait for screens. Each run is checked: the screens
reached, the report the ROM wrote to the SD card, the section verdicts and
the privacy masking.

    run_emu.py HARNESS ROMDIR OUTDIR [--only a,b] [--list] [--jobs N]

DSi mode cannot be tested this way: melonDS needs the console's own DSi
BIOS and NAND dumps for it, which cannot be shipped.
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

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.abspath(os.path.join(HERE, "..", ".."))
sys.path.insert(0, os.path.join(ROOT, "tests", "sim"))
import run_scenarios as sim  # noqa: E402  (shared script builder and card contents)

# melonDS's generated firmware: these must never appear in a privacy-mode report
FW_MAC = "00:09:BF:11:22:33"
FW_NICK = "melonDS"


class EmuRun:
    def __init__(self, sc, outdir, code, wall, log):
        self.sc = sc
        self.dir = outdir
        self.code = code
        self.wall = wall
        self.log = log
        self.sd = os.path.join(outdir, "sd")

        def read(*p):
            path = os.path.join(outdir, *p)
            return open(path, encoding="utf-8", errors="replace").read() if os.path.exists(path) else None

        self.snaps = (read("snapshots.txt") or "").splitlines()
        self.screens = (read("screens.txt") or "").split()
        self.result = dict(l.split("=", 1) for l in (read("result.txt") or "").splitlines() if "=" in l)
        self.report = read("sd", "DSMedic", "DSMedic_Report.txt")
        self.fsck = read("fsck.txt")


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

    def fsck_clean(self):
        """fsck.fat found nothing to repair on the card image after the run."""
        out = self.r.fsck or "(fsck not run)"
        good = out.startswith("rc=0") and not re.search(r"(?i)dirty|corrupt|lost|differ|invalid|free cluster summary wrong", out)
        return self.ok(good, "fsck.fat: card file system consistent after the ROM wrote to it" +
                       ("" if good else ": " + " / ".join(out.splitlines()[:4])))

    def no_emulator_errors(self):
        bad = [l for l in self.r.log.splitlines()
               if re.search(r"undefined instruction|data abort|prefetch abort|exception|guru", l, re.I)]
        return self.ok(not bad, "no CPU exceptions in the emulator log" + (f": {bad[0]}" if bad else ""))


# ---------------------------------------------------------------------------
# scenarios

SCENARIOS = []


def scenario(name, rom, card=None, jit=True, sd_image=None, desc=""):
    """card: function filling the SD folder (fresh 64 MB FAT16 image synced
    with it); sd_image: a card image from build/testimg used as it is."""
    def deco(fn):
        SCENARIOS.append(dict(name=name, rom=rom, card=card, jit=jit, sd_image=sd_image, script_fn=fn,
                              desc=desc))
        fn.check = None
        return fn
    return deco


def common_basic(c, edition, storage=("PASS", "WARN"), storage_min=85):
    c.exit_ok("powered off")
    c.no_emulator_errors()
    c.reached("splash", "msg Basic Health Check", "DS Medic", "work", "results", "msg Report saved")
    c.report_saved()
    c.text(r"^Edition   : " + re.escape(edition) + "$")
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
    c.text(r"Model \.+ Nintendo DS Lite")
    c.text(r"Emulator \.+ melonDS detected")
    c.text(r"^\s+ITCM \.+ 32 KB, window 32 MB @ 00000000")
    c.text(r"NAND \.+ none \(DS/DS Lite\)")
    c.privacy()


@scenario("pico_dslite_basic", "DSMedic_Pico.nds", sim.card_pico,
          desc="DSpico edition on a DS Lite: Basic Health Check, report, every System Info page, exit")
def _(s):
    s.boot().quick_check().save_report()
    s.press("B").sysinfo().exit()


def _check(c):
    common_basic(c, "DSpico Edition")
    c.reached(*sim.INFO_PAGES, "ask Exit")
    c.section("Setup Check", "PASS", min_score=100)
    c.text(r"\[PASS\] Pico Launcher \(_picoboot\.nds\) OK")
    c.text(r"Card \.+ in use by the DSpico \(running from it\)")
    c.text(r"^Run from  : fat:/DSMedic_Pico\.nds$")
    for page in sim.INFO_PAGES:
        c.ok(any(re.match(r"\d+_sysinfo_" + page[2:] + r"\.png$", f) for f in c.r.screens),
             f"screenshot sysinfo_{page[2:]}")


SCENARIOS[-1]["check"] = _check


@scenario("pico_dslite_basic_interp", "DSMedic_Pico.nds", sim.card_pico, jit=False,
          desc="the same on melonDS's interpreter (no JIT): slower, closer timing")
def _(s):
    s.boot().quick_check().save_report()
    s.press("B").exit()


def _check(c):
    common_basic(c, "DSpico Edition")


SCENARIOS[-1]["check"] = _check


@scenario("twl_dslite_basic", "DSMedic_TWL.nds", sim.card_twl,
          desc="TWiLight Menu++ edition on a DS Lite flashcart: basic check, Setup Check, slots")
def _(s):
    s.boot().quick_check().save_report()
    s.press("B")
    s.simple("setup", "setup", "setup_check")
    s.simple("slots", "slots", "slots")
    s.exit()


def _check(c):
    # melonDS's own 64 MB card is FAT16 with 4 KB clusters: the TWiLight
    # edition must give the nds-bootstrap advice
    common_basic(c, "TWiLight Menu++ Edition", storage=("WARN",), storage_min=75)
    c.text(r"\[WARN\] FAT16 - nds-bootstrap needs FAT32 for best results")
    c.text(r"\[WARN\] Cluster size 4\.0 KB - 32 KB recommended")
    c.reached("setup", "slots", "ask Exit")
    c.section("Setup Check", "PASS", "WARN")
    c.text(r"TWiLight Menu\+\+")
    c.text(r"nds-bootstrap")


SCENARIOS[-1]["check"] = _check


@scenario("twl_dslite_fat32", "DSMedic_TWL.nds", sd_image="fat32.img",
          desc="TWiLight edition on a well-prepared 2.2 GB FAT32 card: checks, storage speed test, fsck")
def _(s):
    s.boot().quick_check().save_report()
    s.press("B")
    s.simple("speed", "speed", "speed")
    s.simple("setup", "setup", "setup_check")
    s.exit()


def _check(c):
    common_basic(c, "TWiLight Menu++ Edition", storage=("PASS",), storage_min=100)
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


@scenario("pico_dslite_interactive", "DSMedic_Pico.nds", sim.card_pico,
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
    c.text(r"Wi-Fi radio works: 1 network\(s\) found")  # melonDS's built-in access point
    # DSWiFi takes ARM9 timer 3: the clock must survive the Wi-Fi scan
    c.number(r"Scan time \.+ (\d+) ms", 500, 30000)
    c.section("Clock (RTC)", "PASS", min_score=100)
    c.text(r"\[PASS\] RTC is ticking")
    c.durations_sane()
    c.overall(90)
    c.privacy()


SCENARIOS[-1]["check"] = _check


@scenario("pico_dslite_network", "DSMedic_Pico.nds", sim.card_pico,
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
    else:
        sc["card"](sd)
    s = sim.Script(basic=True)
    sc["script_fn"](s)
    script = os.path.join(out, "script.txt")
    with open(script, "w") as f:
        f.write(s.text())
    cmd = [harness, os.path.join(romdir, sc["rom"]), out, "--script", script]
    cmd += ["--sd-image", image] if image else ["--sd", sd]
    if not sc["jit"]:
        cmd.append("--no-jit")
    t0 = time.time()
    try:
        p = subprocess.run(cmd, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=900)
        code, log = p.returncode, p.stdout.decode("utf-8", "replace")
    except subprocess.TimeoutExpired as e:
        code, log = -1, (e.stdout or b"").decode("utf-8", "replace") + "\n(timed out)"
    wall = time.time() - t0
    with open(os.path.join(out, "harness.txt"), "w") as f:
        f.write(log)
    if image:
        inspect_image(image, sd, out)
    # FAT image files are large and only useful while running
    for junk in ("sd.img", "sd.img.idx", "card.img", "partition.img"):
        try:
            os.remove(os.path.join(out, junk))
        except OSError:
            pass
    run = EmuRun(sc, out, code, wall, log)
    c = EmuChecker(run)
    try:
        sc["check"](c)
    except Exception as e:  # a broken check is a failed check
        c.ok(False, f"check raised {type(e).__name__}: {e}")
    return run, c


def inspect_image(image, sd, out):
    """Copies the report out of a card image (mtools) and checks the file
    system with fsck.fat (read-only)."""
    with open(image, "rb") as f:
        mbr = f.read(512)
    lba, count = struct.unpack_from("<II", mbr, 0x1BE + 8)
    if mbr[510:512] != b"\x55\xaa" or mbr[0x1BE + 4] == 0:
        lba, count = 0, os.path.getsize(image) // 512  # no partition table
    os.makedirs(os.path.join(sd, "DSMedic"), exist_ok=True)
    subprocess.run(["mcopy", "-n", "-i", f"{image}@@{lba * 512}", "::/DSMedic/DSMedic_Report.txt",
                    os.path.join(sd, "DSMedic", "DSMedic_Report.txt")],
                   stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    part = os.path.join(out, "partition.img")
    subprocess.run(["dd", f"if={image}", f"of={part}", "bs=512", f"skip={lba}", f"count={count}",
                    "conv=sparse", "status=none"], check=True)
    p = subprocess.run(["fsck.fat", "-n", part], stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
    with open(os.path.join(out, "fsck.txt"), "w") as f:
        f.write(f"rc={p.returncode}\n" + p.stdout.decode("utf-8", "replace"))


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
