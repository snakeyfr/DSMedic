#!/usr/bin/env python3
"""Checks the links in all .md files of the project: the file or folder must exist, and the heading too.

    check_docs.py

So the maps of the code (src/README.md, tests/README.md) cannot point to files that were moved. Links to the web are
not opened.

SPDX-License-Identifier: MIT
"""
import os
import re
import sys

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
SKIP = {"build", "deps", "dist", "node_modules"}


def documents():
    for path, dirs, files in os.walk(ROOT):
        dirs[:] = sorted(d for d in dirs if d not in SKIP and not d.startswith("."))
        yield from (os.path.relpath(os.path.join(path, f), ROOT) for f in sorted(files) if f.endswith(".md"))


def anchor(heading):
    """The name that GitHub gives a heading, for links to it."""
    heading = re.sub(r"\[([^\]]*)\]\([^)]*\)", r"\1", heading)
    return re.sub(r"[^\w\- ]", "", re.sub(r"[`*]", "", heading.strip().lower())).replace(" ", "-")


def main():
    text = {d: open(os.path.join(ROOT, d), encoding="utf-8").read() for d in documents()}
    plain = {d: re.sub(r"```.*?```", "", t, flags=re.S) for d, t in text.items()}
    headings = {d: {anchor(h) for h in re.findall(r"^#+ (.*)$", t, re.M)} for d, t in plain.items()}
    links = bad = 0
    for doc, t in plain.items():
        for link in re.findall(r"\]\(([^)\s]+)\)", t) + re.findall(r'(?:src|href)="([^"]+)"', t):
            if re.match(r"[a-z]+:", link):
                continue
            links += 1
            path, _, heading = link.partition("#")
            target = os.path.normpath(os.path.join(os.path.dirname(doc), path)) if path else doc
            if not os.path.exists(os.path.join(ROOT, target)):
                print(f"{doc}: {link} does not exist")
                bad += 1
            elif heading and heading not in headings.get(target, ()):
                print(f"{doc}: {link}: no such heading")
                bad += 1
    print(f"docs: {len(text)} files, {links} links, {bad} wrong")
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
