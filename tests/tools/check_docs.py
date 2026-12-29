#!/usr/bin/env python3
"""Checks what the project says about its own files.

    check_docs.py

* The links in all .md files: the file or folder must exist, and the heading too. So the maps of the code
  (src/README.md, tests/README.md) cannot point to files that were moved.
* The links of the website, the app and the documents to the project's page on GitHub, in the same way.
* The files that comments and documents name ("src/core/nand/nandblocks.c").

Links to other websites are not opened.

SPDX-License-Identifier: MIT
"""
import os
import re
import subprocess
import sys

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
PAGE = "https://github.com/snakeyfr/DSMedic"
TEXT = re.compile(r"\.(c|h|cpp|js|mjs|py|md|sh|txt|po)$|(^|/)(Makefile|Dockerfile)$")
OTHERS = re.compile(r"(^|/)(third_party|vendor)/")
# A file of the project: with one of its folders in front.
NAMED = re.compile(r"(?<![\w./:@$}~-])((?:src|server|arm7|tests|tools|lang|docs|assets|core|app|plat)/[\w./-]*\w\.(?:c|h|cpp|js|mjs|py|md|sh|po|in|txt|png))\b")


def files():
    """All text files of the project, whether committed yet or not."""
    r = subprocess.run(["git", "ls-files", "-co", "--exclude-standard"], cwd=ROOT, capture_output=True, text=True)
    names = r.stdout.splitlines()
    if r.returncode != 0:  # not a git checkout, but the unpacked source
        names = [os.path.relpath(os.path.join(p, f), ROOT) for p, _, fs in os.walk(ROOT) for f in fs
                 if not re.search(r"/(build|deps|dist|node_modules|\.[^/]+)(/|$)", p[len(ROOT):] + "/")]
    return {n: open(os.path.join(ROOT, n), encoding="utf-8").read() for n in sorted(set(names))
            if TEXT.search(n) and not OTHERS.search(n) and os.path.isfile(os.path.join(ROOT, n))}


def anchor(heading):
    """The name that GitHub gives a heading, for links to it."""
    heading = re.sub(r"\[([^\]]*)\]\([^)]*\)", r"\1", heading)
    return re.sub(r"[^\w\- ]", "", re.sub(r"[`*]", "", heading.strip().lower())).replace(" ", "-")


def outside_code(markdown):
    return re.sub(r"```.*?```", "", markdown, flags=re.S)


class Checker:
    def __init__(self):
        self.text = files()
        self.headings = {d: {anchor(h) for h in re.findall(r"^#+ (.*)$", outside_code(t), re.M)}
                         for d, t in self.text.items() if d.endswith(".md")}
        self.count = self.bad = 0

    def wrong(self, where, what):
        print(f"{where}: {what}")
        self.bad += 1

    def target(self, where, link, path, heading):
        """path is the file from the project's folder on. For a folder, GitHub shows its README."""
        self.count += 1
        path = os.path.normpath(path)
        if not os.path.exists(os.path.join(ROOT, path)):
            return self.wrong(where, f"{link} does not exist")
        if os.path.isdir(os.path.join(ROOT, path)):
            path = os.path.normpath(os.path.join(path, "README.md"))
        if heading and heading not in self.headings.get(path, ()):
            self.wrong(where, f"{link}: no such heading")

    def links(self, doc, text):
        text = outside_code(text)
        for link in re.findall(r"\]\(([^)\s]+)\)", text) + re.findall(r'(?:src|href)="([^"]+)"', text):
            if re.match(r"[a-z]+:", link):
                continue
            path, _, heading = link.partition("#")
            self.target(doc, link, os.path.join(os.path.dirname(doc), path) if path else doc, heading)

    def github(self, name, text):
        """Links to files and headings on the project's page."""
        text = text.replace("${PROJECT}", PAGE)
        for m in re.finditer(re.escape(PAGE) + r"(?:/(?:blob|tree)/\w+/([\w./-]+))?(?:#([\w-]+))?", text):
            if m[1] or m[2]:
                self.target(name, m[0], m[1] or "README.md", m[2])

    def named(self, name, text):
        """A name can start at the project's folder, at src, or at a folder that the file itself is in."""
        for path in sorted(set(NAMED.findall(text))):
            self.count += 1
            starts, here = ["", "src"], os.path.dirname(name)
            while here:
                starts.append(here)
                here = os.path.dirname(here)
            if not any(os.path.exists(os.path.join(ROOT, s, path)) for s in starts):
                self.wrong(name, f"there is no {path}")


# Files of other projects that a comment names, together with the project.
ELSEWHERE = {"tools/fixes.txt", "src/core/online/fixes_builtin.c"}


def main():
    c = Checker()
    for name, text in c.text.items():
        if name.endswith(".md"):
            c.links(name, text)
        c.github(name, text)
        if name not in ELSEWHERE:
            c.named(name, text)
    print(f"docs: {len(c.text)} files, {c.count} links and names of files, {c.bad} wrong")
    return 1 if c.bad else 0


if __name__ == "__main__":
    sys.exit(main())
