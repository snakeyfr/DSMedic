#!/usr/bin/env python3
# DS Medic - checks the texts in the C code, without running it.
# SPDX-License-Identifier: MIT
#
# 1. The DS font has ASCII letters and a few symbols only: an accented letter
#    or a typographic quote in a string would show as "?" on the console.
# 2. A hint is one sec_note(). Two in a row that make up one sentence break it
#    in the middle of a line on the console and in the report.
import re
import sys
from pathlib import Path


def tokens(text):
    """Yields (kind, start, content) for string literals, and (";", start, "") etc. for code."""
    i, n = 0, len(text)
    while i < n:
        c = text[i]
        if text.startswith("//", i):
            j = text.find("\n", i)
            i = n if j < 0 else j
        elif text.startswith("/*", i):
            j = text.find("*/", i)
            i = n if j < 0 else j + 2
        elif c == '"':
            j = i + 1
            while j < n and text[j] != '"':
                j += 2 if text[j] == "\\" else 1
            yield "str", i, text[i + 1:j]
            i = j + 1
        elif c == "'":
            j = i + 1
            while j < n and text[j] != "'":
                j += 2 if text[j] == "\\" else 1
            i = j + 1
        elif c.isalpha() or c == "_":
            j = i
            while j < n and (text[j].isalnum() or text[j] == "_"):
                j += 1
            yield "word", i, text[i:j]
            i = j
        else:
            if not c.isspace():
                yield c, i, ""
            i += 1


def notes(toks):
    """Yields (position, text, index after the call) for every sec_note(...); call."""
    k = 0
    while k < len(toks):
        kind, pos, word = toks[k]
        if kind == "word" and word == "sec_note" and k + 1 < len(toks) and toks[k + 1][0] == "(":
            depth, j, text = 0, k + 1, ""
            while j < len(toks):
                t, _, content = toks[j]
                depth += {"(": 1, ")": -1}.get(t, 0)
                if t == "str":
                    text += content
                if depth == 0:
                    break
                j += 1
            yield k, pos, text, j + 1
        k += 1


def check(path, text):
    bad = []

    def at(pos):
        return f"{path}:{text.count(chr(10), 0, pos) + 1}"

    toks = list(tokens(text))
    for kind, pos, content in toks:
        if kind == "str" and not content.isascii():
            odd = "".join(sorted({c for c in content if not c.isascii()}))
            bad.append(f"{at(pos)}: the DS font has no {odd!r}: \"{content[:60]}\"")
    starts = {}
    calls = list(notes(toks))
    for k, *_ in calls:
        starts[k] = True
    for k, pos, content, after in calls:
        # "sec_note(...);" directly followed by another one, and no end of a sentence in between
        end = re.sub(r"%[-+ #0-9.*]*(?:hh|h|ll|l|z)?[a-zA-Z]$", "", content)  # a value may end a hint
        if after < len(toks) and toks[after][0] == ";" and after + 1 in starts and re.search(r"[a-z,]$", end):
            bad.append(f"{at(pos)}: one sentence in two hints: \"{content[-60:]}\"")
    return bad


def main():
    root = Path(sys.argv[1]) if len(sys.argv) > 1 else Path(__file__).resolve().parents[2] / "src"
    files = sorted(p for p in root.rglob("*") if p.suffix in (".c", ".h"))
    bad = [line for p in files for line in check(p, p.read_text(encoding="utf-8"))]
    # the checks themselves, on code that has each problem
    demo = 'void f(void) {\n    sec_note(s, "One half of");\n    sec_note(s, "a sentence.");\n    g("caf\u00e9"); // caf\u00e9\n}\n'
    if len(check("demo", demo)) != 2:
        bad.append("check_texts.py no longer finds the problems in its own example")
    for line in bad:
        print(line)
    if not files or bad:
        print(f"texts: {len(bad)} problem(s) in {len(files)} files")
        return 1
    print(f"texts: {len(files)} files ok")
    return 0


if __name__ == "__main__":
    sys.exit(main())
