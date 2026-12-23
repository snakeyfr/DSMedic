"""Simulator tests: what a scenario is made of.

A scenario is a script (what the user does), the made-up console it runs on, and checks of what came out of it:

    @scenario("name", BUILD, CONSOLE, CARD, ..., desc="what this is about")
    def _(s):              # the script: see Script in screens.py
        ...

    @check
    def _(c):              # what must be true afterwards: see Checker here
        ...

@second_start is the script of a second start with the same card, and @between is something that happens to the
card in between.

SPDX-License-Identifier: MIT
"""
import os
import re

import config
from config import VERSION
from images import files_equal, fsck_fat
from pictures import accent_hue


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
        if config.LANG != "en":  # other words, but the same screens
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


SCENARIOS = []


# DSMedic/settings.ini of most scenarios: this version has been started before and its question about diagnostics was
# answered (off), so neither that question, nor "What's new", nor "Upload info?" get in the way
SETTINGS_OFF = f"diagnostics=off\r\nask_after_tests=on\r\nlast_version={VERSION}\r\n"


def scenario(name, edition, profile, card, sd="fat32_small.img", nand="dsinand.img", args=(), basic=False,
             seed=None, desc="", writable=False, prep=None, args2=None, settings=SETTINGS_OFF, unlocked="",
             edition2=None):
    """edition: the build ("twl", "pico" for the DSpico, "flash"); profile: the console ("dsi", "dsi-dsmode", "dslite",
    "ds", "3ds"); card(folder): puts the files on its card; sd, nand: disk images of build/testimg.
    args: options of the simulator (src/plat/sim/start.c has them all). basic: the start screen of a DS.
    seed: {file: "healthy" or "worn"}, logs of an earlier battery test.
    unlocked: the unlocked features that the script counts on ("files", ...).
    writable: the scenario works on copies of the disk images (repairs write to them).
    prep(ctx): makes faults in those copies or adds files to the card before the run. ctx holds out, card, sd and
    nand; what prep adds to it can be named in args, like {out} (the scenario's folder), and is c.r.ctx for the
    checks. ctx["stop"], if set, is called after them.
    args2, edition2: options and build of a second start with the same card and images (its script: @second_start).
    settings: contents of DSMedic/settings.ini before the run (None: no file, a first start)."""
    def deco(fn):
        SCENARIOS.append(dict(name=name, edition=edition, profile=profile, card=card, sd=sd, nand=nand,
                              args=list(args), basic=basic, script_fn=fn, seed=seed, desc=desc,
                              writable=writable, prep=prep, args2=None if args2 is None else list(args2),
                              settings=settings, unlocked=unlocked, edition2=edition2))
        return fn
    return deco


PRIVATE = [r"00:09:BF:12:34:56", r"DS Medic test unit", r"HomeNet", r"12345678", r"192\.168\.1\.50"]


def check_privacy(c, masked=True):
    for p in PRIVATE[:4]:
        c.text(p, "report", present=not masked)


SETTINGS_GAMECARD = SETTINGS_OFF + "unlocked_features=on\r\nunlocked=gamecard\r\n"


def _part(key):
    """A decorator: the function belongs to the scenario right before it."""
    def deco(fn):
        SCENARIOS[-1][key] = fn
        return fn
    return deco


check = _part("check")
second_start = _part("script2")
between = _part("between")
