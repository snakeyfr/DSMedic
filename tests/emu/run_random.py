#!/usr/bin/env python3
"""Somebody who presses and taps at random, with the real ROMs.

    python3 tests/emu/run_random.py HARNESS ROMDIR OUTDIR [--runs N] [--steps N] [--first N] [--jobs N]

The same idea as tests/sim/run_random.py. That one is faster, knows more kinds of trouble and looks at every text; this
one has what the simulator cannot have: the memory of a DS, both processors and the drivers. Afterwards the user has to
find back to the start screen, and what is in the NAND has to be whole.

The number of a run decides everything in it: --first 123 --runs 1 does run 123 again and keeps its files.

SPDX-License-Identifier: MIT
"""
import argparse
import concurrent.futures
import os
import random
import shutil
import socket
import sys
import threading
import time

from emulator import SCENARIOS, card_dsi, run_one, scenario  # first: it knows where the others are
from cards import card_empty, card_pico, card_pico_broken, card_r4, card_twl
from harness import SETTINGS_OFF
from images import fsck_fat
from pretend_server import SETTINGS_ASKS, SETTINGS_ON
from signing import ALL_UNLOCKED

# settings.ini, and what the server has unlocked before
SETTINGS = [(None, ""), (SETTINGS_OFF, ""), (SETTINGS_ON, ""), (SETTINGS_ASKS, ALL_UNLOCKED),
            (SETTINGS_ASKS + "experimental=on\r\n", ALL_UNLOCKED), (SETTINGS_OFF + "thorough=on\r\n", "")]
TROUBLES = [["--fw-bad-copy"], ["--fw-bad-copies"], ["--rtc-reset"], ["--rtc-low"]]
ANSWERS = {"nobody": None, "silent": b"", "a web page": b"HTTP/1.1 200 OK\r\nContent-Length: 5\r\n\r\nhello",
           "nonsense": bytes(range(256)) * 40, "an endless page": b"HTTP/1.1 200 OK\r\n\r\n" + b"x" * 200000}


def internet(ctx, answer):
    """What is behind the access point: every connection of the DS gets this answer."""
    s = socket.create_server(("127.0.0.1", 0))
    ctx["args"] += ["--net", str(s.getsockname()[1])]
    ctx["stop"] = s.close
    if ANSWERS[answer] is None:
        s.close()  # the port stays as it is: nobody there
        return

    def talk(c):
        try:
            c.settimeout(60)
            while c.recv(4096):
                if ANSWERS[answer]:
                    c.sendall(ANSWERS[answer])
                    break
        except OSError:
            pass
        c.close()

    def serve():
        while True:
            try:
                threading.Thread(target=talk, args=(s.accept()[0],), daemon=True).start()
            except OSError:
                return
    threading.Thread(target=serve, daemon=True).start()


def add_run(number, steps):
    r = random.Random(number)
    rom, cards = r.choice([("DSMedic_TWL.nds", [card_dsi, card_dsi, card_empty]), ("DSMedic_DSpico.nds", [card_pico, card_pico_broken]),
                           ("DSMedic_Flashcart.nds", [card_r4, card_empty])])
    dsi = r.choice(["dsinand.img", "dsinand_unl.img", "dsinand_new.img"]) if r.random() < 0.6 else None
    card = r.choice(cards)
    if card is card_dsi and not dsi:
        card = card_twl
    args = r.choice(TROUBLES) if r.random() < 0.4 else []
    answer = r.choice([None, *ANSWERS])
    settings, tester = r.choice(SETTINGS)

    @scenario(f"random_{number}", rom, card, dsi=dsi, dldi=rom != "DSMedic_TWL.nds", args=args, settings=settings, tester=tester,
              prep=(lambda ctx: internet(ctx, answer)) if answer else None,
              desc=f"{rom} on a {'DSi' if dsi else 'DS Lite'}, {card.__name__}, online: {answer} " + " ".join(args))
    def _(s):
        s.add(f"random {steps} {number}", "home", "quit")
    SCENARIOS[-1]["check"] = check


def check(c):
    c.exit_ok("quit")
    c.no_emulator_errors()
    if c.r.nand and c.nand_changes():  # DS Medic may have repaired something, but not broken anything
        c.decrypt_nand()
        c.ok(fsck_fat(c.r.imgs["nand"], os.path.join(c.r.dir, "img", "nand.part"))[0] == 0, "the NAND's file system is whole")


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("harness")
    ap.add_argument("romdir")
    ap.add_argument("outdir")
    ap.add_argument("--runs", type=int, default=20)
    ap.add_argument("--steps", type=int, default=400, help="buttons, taps and so on in each run")
    ap.add_argument("--first", type=int, default=1, help="the number of the first run")
    ap.add_argument("--jobs", type=int, default=max(1, min(6, os.cpu_count() or 1)))
    a = ap.parse_args()
    for n in range(a.first, a.first + a.runs):
        add_run(n, a.steps)
    out = os.path.abspath(a.outdir)
    os.makedirs(out, exist_ok=True)
    start, bad, frames = time.time(), 0, 0
    with concurrent.futures.ThreadPoolExecutor(max_workers=a.jobs) as ex:
        runs = [ex.submit(run_one, sc, os.path.abspath(a.harness), os.path.abspath(a.romdir), out) for sc in SCENARIOS]
        for f in concurrent.futures.as_completed(runs):
            r, c = f.result()
            frames += int(r.result.get("frames", 0))
            wrong = [w for ok, w in c.results if not ok]
            if wrong:
                bad += 1
                print(f"[FAIL] {r.sc['name']}: {r.sc['desc']}")
                for w in wrong:
                    print("         x " + w)
            elif a.runs > 1:
                shutil.rmtree(r.dir)
    print(f"{a.runs - bad} of {a.runs} random users found nothing wrong ({a.steps} steps each, "
          f"{frames / 3600:.0f} minutes on the DS, {time.time() - start:.0f} s here)")
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
