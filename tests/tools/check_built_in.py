#!/usr/bin/env python3
"""Checks the files that nobody can read, or that nobody wrote for DS Medic.

    check_built_in.py

* Code and fonts by others have to be the ones that the README beside them names, by their SHA-256.
* Files that a script makes are made again and compared: the tips (tools/gen_fixes.py), and the letters, icons and
  pictures (tools/gen_assets.py, which needs freetype-py and pillow).

SPDX-License-Identifier: MIT
"""
import glob
import hashlib
import importlib.util
import os
import re
import subprocess
import sys

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
BY_OTHERS = ["src/third_party/*", "server/vendor/*", "tools/fonts"]
KINDS = (".c", ".h", ".js", ".ttf")


def by_others():
    count, wrong = 0, []
    for folder in (d for pattern in BY_OTHERS for d in sorted(glob.glob(os.path.join(ROOT, pattern)))):
        with open(os.path.join(folder, "README.md"), encoding="utf-8") as f:
            listed = dict(re.findall(r"^\| ([\w./-]+) \| ([0-9a-f]{64}) \|$", f.read(), re.M))
        for name in sorted(set(listed) | {n for n in os.listdir(folder) if n.endswith(KINDS)}):
            path = os.path.join(folder, name)
            count += 1
            if name not in listed:
                wrong.append(f"{os.path.relpath(path, ROOT)} is not in the list of its README")
            elif not os.path.exists(path) or hashlib.sha256(open(path, "rb").read()).hexdigest() != listed[name]:
                wrong.append(f"{os.path.relpath(path, ROOT)} is not the file that its README lists")
    print("\n".join(wrong + [f"files by others: {count}, {len(wrong)} changed"]))
    return not wrong


def made_again():
    def run(*command):
        return subprocess.run([sys.executable, *command], cwd=ROOT).returncode == 0
    ok = run("tools/gen_fixes.py", "--check")
    if importlib.util.find_spec("freetype") and importlib.util.find_spec("PIL"):
        return run("tools/gen_assets.py", ".", "--check") and ok
    print("assets: not compared, because freetype-py and pillow are not installed")
    return ok


if __name__ == "__main__":
    results = [by_others(), made_again()]
    sys.exit(0 if all(results) else 1)
