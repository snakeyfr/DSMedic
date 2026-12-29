"""Emulator tests: what a scenario is made of, and how it is run.

A scenario is a ROM, the card and (for a DSi) the NAND it starts with, a script of what the user does, and checks of
what came out of it. It looks like the ones for the simulator (tests/sim/harness.py), whose script builder, made-up
cards and disk images are used here too.

SPDX-License-Identifier: MIT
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
import tempfile
import threading
import time
import zlib

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.abspath(os.path.join(HERE, "..", ".."))
sys.path.insert(0, os.path.join(ROOT, "tests", "sim"))
sys.path.insert(0, os.path.join(ROOT, "tests", "tools"))
import nandcrypt  # noqa: E402
from cards import card_pico, card_twl, put  # noqa: E402
from config import IMG  # noqa: E402
from harness import SETTINGS_OFF  # noqa: E402
from screens import Script, start_notice  # noqa: E402

from signing import SERIAL, device_id, make_tester, public_key  # noqa: E402

# melonDS's generated firmware: these must never appear in a privacy-mode report
FW_MAC = "00:09:BF:11:22:33"
FW_NICK = "melonDS"

# The server built into the ROMs, and its two keys. "make SERVER=" builds them without one.
_server = os.path.join(ROOT, "build", "server.txt")
SERVER = open(_server).read().strip() if os.path.exists(_server) else ""


BUILDS = {"DSMedic_TWL.nds": "twl", "DSMedic_DSpico.nds": "pico", "DSMedic_Flashcart.nds": "flash"}
NAND_LOCK = threading.Lock()  # one at a time: a whole NAND is 240 MB


def encrypted(name, outroot):
    """A NAND image of build/testimg as it is in a DSi: encrypted, for a console that does not exist."""
    image, nand = os.path.join(IMG, name), os.path.join(outroot, name + ".encrypted")
    with NAND_LOCK:
        if not os.path.exists(nand) or os.path.getmtime(nand) < os.path.getmtime(image):
            with open(nand + ".new", "wb") as f:
                f.write(nandcrypt.encrypt(open(image, "rb").read()))
            os.replace(nand + ".new", nand)
    return nand


def another_server(ctx, url=None, key=None, sign_key=None):
    """This run gets a copy of the ROM with another server in it, or only with other keys (None: as they are)."""
    rom = open(os.path.join(ctx["roms"], ctx["rom"]), "rb").read()
    built_in = SERVER.split()
    if len(built_in) != 3:
        raise RuntimeError("build the ROMs with SERVER, SERVER_KEY and SERVER_SIGN_KEY")
    for old, new in zip(built_in, (url, key, sign_key)):
        old = old.encode() + b"\0"
        if new is not None:
            if rom.count(old) != 1 or len(new) >= len(old):
                raise RuntimeError(f"{old} is in the ROM {rom.count(old)} times")
            rom = rom.replace(old, new.encode().ljust(len(old), b"\0"))
    ctx["roms"] = os.path.join(ctx["out"], "roms")
    put(ctx["roms"], ctx["rom"], rom)


def card_dsi(root):
    """TWiLight Menu++ on a DSi's own SD card."""
    card_twl(root)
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

    def section(self, title, *allowed):
        m = re.search(r"^\[" + re.escape(title) + r"\]\s+Status: (\w+)", self.r.report or "", re.M)
        if not m:
            return self.ok(False, f"[{title}] in the report")
        return self.ok(m.group(1) in allowed, f"[{title}] status in {'/'.join(allowed)} (got {m.group(1)})")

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

    def no_problems(self):
        m = re.search(r"^RESULT: (\d+) with a problem", self.r.report or "", re.M)
        return self.ok(m is not None and m.group(1) == "0", f"no check found a problem (got {m.group(1) if m else None})")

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
        """Makes c.r.imgs["nand"], the NAND after the run as an image that FatImage and fsck.fat can read."""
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
             settings=SETTINGS_OFF, tester="", prep=None, dsi=None, dldi=False, slot=None, then=None, again=()):
    """card: function filling the SD folder (fresh 64 MB FAT16 image synced
    with it); sd_image: a card image from build/testimg, copied for the run;
    sd_prep(path): damages that copy first; args: more harness options;
    settings: DSMedic/settings.ini on the card before the run, as in the
    simulator scenarios (None: no file, a first start); tester: the features
    that the server unlocked before, as there; prep(ctx): starts
    what the run needs, with ctx["out"] and ctx["sd"], and can set
    ctx["args"] and ctx["stop"]; dsi: the console is a DSi in DSi mode, with
    this NAND from build/testimg (the run gets a copy of it), and its card is
    in its own SD slot, or with dldi in a flashcart; slot: function filling a
    second card, the one in the DSi's slot besides the flashcart's (its folder
    is slot in the output folder); then(s): the user at a
    second start with the same card and NAND (args are for the first one,
    which is c.r.first, and again for this one)."""
    def deco(fn):
        SCENARIOS.append(dict(name=name, rom=rom, card=card, jit=jit, sd_image=sd_image, script_fn=fn,
                              desc=desc, args=list(args), sd_prep=sd_prep, settings=settings, tester=tester, prep=prep,
                              dsi=dsi, dldi=dldi, slot=slot, then=then, again=list(again)))
        return fn
    return deco


def _part(key):
    """A decorator: the function belongs to the scenario right before it."""
    def deco(fn):
        SCENARIOS[-1][key] = fn
        return fn
    return deco


check = _part("check")
second_start = _part("then")


# ---------------------------------------------------------------------------
# runner

def run_one(sc, harness, romdir, outroot):
    out = os.path.join(outroot, sc["name"])
    shutil.rmtree(out, ignore_errors=True)
    os.makedirs(out)
    sd = os.path.join(out, "sd")
    os.makedirs(sd)
    image = None
    own = os.path.join(out, "own")  # DS Medic's own files from before: the settings, and what was unlocked
    settings = sc["settings"]
    if sc["tester"]:
        settings = make_tester(own, settings, sc["tester"], device_id(FW_MAC, 0x57 if sc["dsi"] else 0x20),
                               SERIAL if sc["dsi"] else None)
    if settings is not None:
        put(own, "DSMedic/settings.ini", settings.encode())
    if sc["sd_image"]:
        image = os.path.join(out, "card.img")
        subprocess.run(["cp", "--sparse=always", os.path.join(IMG, sc["sd_image"]), image], check=True)
        # before the damage: mtools must not meet a damaged file system
        for name in os.listdir(os.path.join(own, "DSMedic")) if settings is not None else ():
            with open(os.path.join(own, "DSMedic", name), "rb") as f:
                image_put(image, "DSMedic/" + name, f.read(), out)
        if sc["sd_prep"]:
            sc["sd_prep"](image)
    else:
        sc["card"](sd)
        if settings is not None:
            shutil.copytree(own, sd, dirs_exist_ok=True)
    ctx = dict(out=out, sd=sd, card=sd, roms=romdir, rom=sc["rom"], args=[], stop=lambda: None)
    if sc["tester"]:
        another_server(ctx, sign_key=public_key())
    if sc["dsi"]:
        ctx["nand"], ctx["nand_before"] = os.path.join(out, "nand.bin"), encrypted(sc["dsi"], outroot)
        shutil.copyfile(ctx["nand_before"], ctx["nand"])
    if sc["slot"]:
        os.makedirs(os.path.join(out, "slot"))
        sc["slot"](os.path.join(out, "slot"))
    if sc["prep"]:
        sc["prep"](ctx)
    try:
        return run_script(sc, harness, ctx["roms"], out, sd, image, ctx)
    finally:
        ctx["stop"]()
        # large, and only useful while running
        for where in (out, sd, os.path.join(sd, "DSMedic")):
            for name in os.listdir(where) if os.path.isdir(where) else ():
                if name.startswith("nand") and os.path.getsize(os.path.join(where, name)) > 1 << 20:
                    os.remove(os.path.join(where, name))


def start(sc, harness, romdir, out, sd, image, ctx, user, args):
    """Turns the console on once: user(s) writes down what the scripted user does."""
    notice = start_notice(BUILDS[sc["rom"]], "dsi" if sc["dsi"] else "dslite", sd)
    if image:  # its settings.ini is not in the folder
        notice = None if "last_version=" in (sc["settings"] or "") else "basic"
    s = Script(basic=not sc["dsi"], unlocked=sc["tester"], notice=notice, nand=bool(sc["dsi"]))
    user(s)
    os.makedirs(out, exist_ok=True)
    script = os.path.join(out, "script.txt")
    with open(script, "w") as f:
        f.write(s.text())
    cmd = [harness, os.path.join(romdir, sc["rom"]), out, "--script", script]
    cmd += ["--sd-image", image] if image else ["--sd", sd]
    if sc["dsi"]:
        cmd += ["--nand", ctx["nand"]] + ([] if sc["dldi"] else ["--sd-slot"])
    if sc["slot"]:
        cmd += ["--slot-sd", os.path.join(ctx["out"], "slot")]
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
        manifest = os.path.join(IMG, sc["sd_image"] + ".manifest")
        inspect_image(image, sd, out, manifest if os.path.exists(manifest) else None)
    # FAT image files are large and only useful while running
    for junk in ("sd.img", "sd.img.idx", "slot.img", "slot.img.idx", "card.img", "partition.img", "run1/sd.img",
                 "run1/sd.img.idx"):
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


def hidden_pico(image):
    """A DSpico's card where everything of Pico Launcher is hidden. Pico Launcher lists no hidden files since 1.2.0, so
    guides tell people to hide its own: https://sanrax.github.io/flashcart-guides/tutorials/dsiware/"""
    part = f"{image}@@{partition_of(image)[0] * 512}"
    with tempfile.TemporaryDirectory() as files:
        card_pico(files)
        for name in ("_pico", "_picoboot.nds"):
            subprocess.run(["mcopy", "-s", "-Q", "-i", part, os.path.join(files, name), "::/"], check=True)
    subprocess.run(["mattrib", "+h", "+s", "-i", part, "::/_pico", "::/_picoboot.nds"], check=True)
    subprocess.run(["mattrib", "+h", "-/", "-i", part, "::/_pico"], check=True)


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


def main(doc):
    ap = argparse.ArgumentParser(description=doc, formatter_class=argparse.RawDescriptionHelpFormatter)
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
