#!/usr/bin/env python3
"""Runs the unit tests that need no disk images on the DS's own processor
(tests/arm), in melonDS, and checks what the encryption of a report and the
checksum of a NAND backup cost there.

    run_arm.py HARNESS ARMTEST.nds OUTDIR

SPDX-License-Identifier: MIT
"""
import os
import re
import subprocess
import sys

MAX_US = 600_000    # to encrypt the biggest report: nobody should wait for it
MAX_STACK = 3 * 1024  # of the 16 KB the whole app has


def main():
    if len(sys.argv) != 4:
        sys.exit(__doc__)
    harness, rom, out = sys.argv[1:]
    os.makedirs(out, exist_ok=True)
    script = os.path.join(out, "script.txt")
    with open(script, "w") as f:
        f.write("until done\n")
    log = os.path.join(out, "emulator.log")
    if os.path.exists(log):
        os.remove(log)
    p = subprocess.run([harness, rom, out, "--script", script, "--max-frames", "60000"], stdout=subprocess.PIPE,
                       stderr=subprocess.STDOUT, timeout=300)
    text = open(log, errors="replace").read() if os.path.exists(log) else ""
    lines = [ln.strip() for ln in text.splitlines() if ln.startswith("ARMTEST") or "FAIL" in ln]
    print("\n".join(ln.removeprefix("ARMTEST ") for ln in lines))
    bad = []
    total = re.search(r"ARMTEST total: (\d+) cases, (\d+) checks, (\d+) failures", text)
    if p.returncode or not total:
        bad.append(f"the tests did not finish (exit code {p.returncode}): {p.stdout.decode(errors='replace')[-300:]}")
    elif total.group(3) != "0" or total.group(1) == "0":
        bad.append("some tests failed")
    costs = re.findall(r"ARMTEST time (.*?): (\d+) us, (\d+) bytes of stack", text)
    if len(costs) != 5:
        bad.append(f"{len(costs)} of 5 timings")
    for what, us, stack in costs:
        if int(us) > MAX_US or int(stack) > MAX_STACK:
            bad.append(f"{what} takes {us} us and {stack} bytes of stack (at most {MAX_US} and {MAX_STACK})")
    print("DS Medic unit tests on the ARM9: " + ("; ".join(bad) if bad else "all fine"))
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
