"""Simulator tests: runs the scenarios, several at a time, and writes what came out.

SPDX-License-Identifier: MIT
"""
import argparse
import concurrent.futures
import json
import os
import re
import shutil
import subprocess
import time

import config
from cards import put, seed_card
from config import IMG, LANGUAGES
from harness import SCENARIOS, Checker, Run
from images import nand_image, sparse_copy
from pictures import recompress_png
from screens import Script, start_notice
from signing import SERIAL, device_id, make_tester, public_key

SIGN_KEY = public_key()  # of the pretend server
CONSOLE_TYPE = {"dslite": 0x20, "ds": 0xFF}  # byte 1D of the firmware; 0x57 for the others


def run_one(sc, bindir, outroot):
    out = os.path.join(outroot, sc["name"])
    shutil.rmtree(out, ignore_errors=True)
    os.makedirs(out)
    card = os.path.join(out, "card")
    os.makedirs(card)
    sc["card"](card)
    seed_card(card, sc["seed"])
    settings = sc.get("settings")
    if sc.get("tester"):
        console = CONSOLE_TYPE.get(sc["profile"], 0x57)
        settings = make_tester(card, settings, sc["tester"], device_id("00:09:BF:12:34:56", console),
                               SERIAL if console == 0x57 else None)
    if settings is not None:
        put(card, "DSMedic/settings.ini", settings.encode())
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
                                  sc["unlocked"], start_notice(edition, sc["profile"], card),
                                  nand=sc["profile"] == "dsi" and bool(nand)))
        with open(os.path.join(run_out, "script.txt"), "w") as f:
            f.write(script.text())
        cmd = [exe, "--profile", sc["profile"], "--out", run_out, "--root", card, "--script",
               os.path.join(run_out, "script.txt"), "--language", str(LANGUAGES[config.LANG]),
               "--builtin-sign-key", SIGN_KEY]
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
        code, err = sim(out, sc["script2"], sc["args2"] or [], sc["edition2"] or sc["edition"])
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
    if not config.KEEP:
        # the image copies and NAND backups are big: keep them only when asked
        shutil.rmtree(os.path.join(out, "img"), ignore_errors=True)
        for dirpath, _, files in os.walk(card):
            for name in files:
                p = os.path.join(dirpath, name)
                if os.path.getsize(p) > 32 << 20:
                    os.remove(p)
    return r, c


def main(doc, title="DS Medic simulator scenarios"):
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
    config.KEEP = a.keep
    config.LANG = a.lang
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
                     f"{r.head.get('frames')} frames")
        for sid, s in r.sec.items():
            if s["ran"]:
                lines.append(f"       {sid:9} {s['status']:4} {s['summary']}")
        for ok, w in c.results:
            lines.append(f"       {'ok ' if ok else 'BAD'} {w}")
        lines.append("")
        summary.append(dict(name=r.sc["name"], edition=r.sc["edition"], profile=r.sc["profile"],
                            desc=r.sc["desc"], passed=not bad, checks=len(c.results), failed=bad,
                            frames=r.head.get("frames"),
                            sections={k: v for k, v in r.sec.items() if v["ran"]}))
    with open(os.path.join(a.outdir, "summary.txt"), "w") as f:
        f.write("\n".join(lines))
    with open(os.path.join(a.outdir, "summary.json"), "w") as f:
        json.dump(summary, f, indent=1)
    print(lines[0])
    return 1 if nbad else 0
