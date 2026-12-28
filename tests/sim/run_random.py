#!/usr/bin/env python3
"""Somebody who presses and taps at random.

    python3 tests/sim/run_random.py BINDIR OUTDIR [--runs N] [--steps N] [--first N] [--jobs N] [--lang LANG]
                                    [--trouble="--card-locked"]

Each run starts DS Medic on another made-up console, with other settings and something else that does not work, and
does whatever comes along: buttons, taps, strokes, the lid, the charger. DS Medic must not crash, get stuck or touch
memory that is not its own, every text has to fit its place, and the file systems have to stay whole.

The number of a run decides everything in it, so --first 123 --runs 1 does run 123 again, with a picture of every
screen (in OUTDIR/random_123).

SPDX-License-Identifier: MIT
"""
import argparse
import concurrent.futures
import os
import random
import shutil
import sys
import time

import config
from cards import card_empty, card_pico, card_pico_broken, card_r4, card_twl, card_twl_bare, card_twl_damaged
from config import LANGUAGES
from harness import SCENARIOS, SETTINGS_OFF, scenario
from images import card_faults, fsck_fat, nand_backup
from pretend_server import BUILTIN, SETTINGS_ASKS, SETTINGS_ON, TOOLS_ARGS, tools_server
from runner import run_one
from signing import ALL_UNLOCKED

CARDS = {"twl": [card_twl, card_twl, card_twl_bare, card_twl_damaged, card_empty],
         "pico": [card_pico, card_pico, card_pico_broken, card_empty],
         "flash": [card_r4, card_r4, card_empty]}
CONSOLES = {"twl": ["dsi", "dsi", "dsi", "3ds", "dsi-dsmode", "dslite"],
            "pico": ["dsi", "3ds", "dsi-dsmode", "dslite", "ds"],
            "flash": ["dslite", "ds", "dsi", "3ds"]}
# settings.ini, and what the server has unlocked before
SETTINGS = [(None, ""), (SETTINGS_OFF, ""), (SETTINGS_ON, ""), (SETTINGS_ASKS, ALL_UNLOCKED),
            (SETTINGS_ASKS + "experimental=on\r\n", ALL_UNLOCKED), (SETTINGS_OFF + "experimental=on\r\n", ""),
            (SETTINGS_OFF + "thorough=on\r\n", "")]
TROUBLES = [["--rtc-reset"], ["--rtc-stopped"], ["--rtc-invalid"], ["--rtc-write-fail"], ["--rtc-drift", "900"],
            ["--fw-bad-copy"], ["--fw-bad-copies"], ["--fw-bad-crc"], ["--fw-write-fail"], ["--wifi-fail"],
            ["--no-wfc"], ["--dhcp-fail"], ["--net-portal"], ["--net-local"], ["--server-fail"], ["--server-cut"],
            ["--net-trouble", "refused,ok,cut,ok,silent"], ["--tools-bad", "GodMode9i.nds"], ["--mic-dead"],
            ["--cam-dead"], ["--speaker-dead", "left"], ["--touch-noise", "5"],
            ["--fail-write", "3"], ["--fail-write", "2:6"], ["--corrupt-write", "2"], ["--card-free-mb", "1"],
            ["--card-lost-mb", "3"], ["--card-repeat-mb", "4"], ["--slot1", "none"], ["--temp", "480"],
            ["--card-locked"], ["--card-full", "N"], ["--fail-read", "N:3"], ["--no-memory", "N"], ["--no-memory", "N:4"],
            ["--no-memory", "N:9999"]]  # N: any number up to 400


WITH_N = ("--card-full", "--fail-read", "--no-memory")


def add_run(number, steps, pictures, always):
    """The console, the card, the settings and the troubles of a run, as a scenario of its own."""
    r = random.Random(number)
    build = r.choice(["twl", "twl", "pico", "flash"])
    console = r.choice(CONSOLES[build])
    dsi = console in ("dsi", "3ds") and build != "flash"
    nand = r.choice(["dsinand.img", "dsinand_unl.img", "dsinand_new.img"]) if dsi else None
    faults = r.sample(["lost", "fatdiff", "dirty", "fsinfo", "backup"], r.choice([0, 0, 1, 3]))
    backup = dsi and r.random() < 0.4
    args = list(BUILTIN)
    for t in r.sample(TROUBLES, r.choice([0, 1, 1, 2, 3])) + ([always] if always else []):
        args += [a.replace("N", str(r.randint(1, 400))) if t[0] in WITH_N else a for a in t]
    online = "--tools-bad" in args or r.random() < 0.5
    if online:
        args += TOOLS_ARGS

    def prep(ctx):
        if online:
            tools_server(ctx)
        if faults:
            card_faults(ctx, faults)
        if backup:
            nand_backup(ctx)

    card, (settings, tester) = r.choice(CARDS[build]), r.choice(SETTINGS)

    @scenario(f"random_{number}", build, console, card, nand=nand, settings=settings, tester=tester,
              args=args + (["--snap-all"] if pictures else []), writable=True, prep=prep,
              desc=f"{build} on a {console}, card {'+'.join(faults) or 'fine'}{', NAND backup' if backup else ''}: "
                   + " ".join(args[len(BUILTIN):]))
    def _(s):
        s.lines.append(f"random {steps} {number}")
        return s
    SCENARIOS[-1]["check"] = check


def check(c):
    c.ok(c.r.code == 0, f"no crash, and nothing stuck (exit code {c.r.code}: {c.r.head.get('why', '')})")
    for key in ("sd", "nand"):  # DS Medic may have repaired something, but not broken anything
        if c.r.imgs.get(key) and not c.image_unchanged(key):
            c.results.pop()
            before = fsck_fat(c.r.imgs[key + "_orig"], os.path.join(c.r.dir, "img", key + "_orig.part"))[0]
            after = fsck_fat(c.r.imgs[key], os.path.join(c.r.dir, "img", key + ".part"))[0]
            c.ok(after == 0 or before != 0, f"the file system of the {key} image is not worse than before")


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("bindir")
    ap.add_argument("outdir")
    ap.add_argument("--runs", type=int, default=40)
    ap.add_argument("--steps", type=int, default=1500, help="buttons, taps and so on in each run")
    ap.add_argument("--first", type=int, default=1, help="the number of the first run")
    ap.add_argument("--jobs", type=int, default=max(1, min(8, os.cpu_count() or 1)))
    ap.add_argument("--lang", default="en", choices=list(LANGUAGES))
    ap.add_argument("--trouble", default="", help="something that goes wrong in every run, like --trouble='--no-memory N:4'")
    a = ap.parse_args()
    config.LANG = a.lang
    for n in range(a.first, a.first + a.runs):
        add_run(n, a.steps, a.runs == 1, a.trouble.split())
    os.makedirs(a.outdir, exist_ok=True)
    start, bad = time.time(), 0
    with concurrent.futures.ThreadPoolExecutor(max_workers=a.jobs) as ex:
        for f in concurrent.futures.as_completed([ex.submit(run_one, sc, a.bindir, a.outdir) for sc in SCENARIOS]):
            r, c = f.result()
            wrong = [w for ok, w in c.results if not ok]
            if wrong:
                bad += 1
                print(f"[FAIL] {r.sc['name']}: {r.sc['desc']}")
                for w in wrong:
                    print("         x " + w)
            elif a.runs > 1:
                shutil.rmtree(r.dir)
    print(f"{a.runs - bad} of {a.runs} random users found nothing wrong ({a.steps} steps each, "
          f"{time.time() - start:.0f} s)")
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
