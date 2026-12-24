#!/usr/bin/env python3
"""Runs the unit tests, several at once: each test case in a process of its own.

    python3 tests/unit/run.py build/host/unittest [WORD] [--jobs N]
"""
import argparse
import concurrent.futures
import os
import re
import subprocess
import sys
import time


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("program")
    ap.add_argument("word", nargs="?", default="", help="only the test cases with this in their name")
    ap.add_argument("--jobs", type=int, default=max(1, min(8, os.cpu_count() or 1)))
    a = ap.parse_args()
    names = [n for n in subprocess.run([a.program, "--list"], stdout=subprocess.PIPE, text=True, check=True).stdout.split()
             if a.word in n]
    if len(set(names)) != len(names) or not names:
        sys.exit("no such test case" if not names else "two test cases have the same name")

    def one(name):
        t = time.time()
        p = subprocess.run([a.program, "--case", name], stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
        return name, p.returncode, p.stdout.decode(errors="replace"), time.time() - t

    t0, checks, failures, broken = time.time(), 0, 0, []
    with concurrent.futures.ThreadPoolExecutor(a.jobs) as pool:
        for name, code, out, took in pool.map(one, names):
            end = re.search(r"\n1 test cases, (\d+) checks, (\d+) failures\n$", out)
            if end:
                checks += int(end.group(1))
                failures += int(end.group(2))
            if code or not end:
                broken.append(name)
                print(out.rstrip())
            print(f"{name:34} {'FAILED' if name in broken else 'ok'}" + (f"  ({took:.1f} s)" if took > 2 else ""), flush=True)
    print(f"\n{len(names)} test cases, {checks} checks, {failures} failures ({time.time() - t0:.0f} s)")
    if broken:
        print("FAILED: " + ", ".join(broken))
    return 1 if broken else 0


if __name__ == "__main__":
    sys.exit(main())
