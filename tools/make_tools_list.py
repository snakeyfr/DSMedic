#!/usr/bin/env python3
"""Makes the tools list (tools.txt) a DS Medic server offers to Install Tools.

    python3 tools/make_tools_list.py --data dsmedic-data
    python3 tools/make_tools_list.py --data dsmedic-data --template my_tools.in

Reads a template (tools/tools.in by default: [tool] blocks without sizes or
checksums), looks for each tool's file under <data>/tools/, and writes
<data>/tools.txt with the size and SHA-1 of every file it finds. Tools whose
file is missing, or whose entry DS Medic would refuse, are left out with a
warning, so the list only offers what the server really has. [link] blocks
(pages that DS Medic opens on a phone with a QR code) need no file.
tools/diag_server.py then serves <prefix>tools.txt and <prefix>tools/<file>.

Holds no addresses and no keys. Standard library only.
SPDX-License-Identifier: MIT
"""
import argparse
import datetime
import hashlib
import os
import re
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
MAX_TOOLS = 24                    # DM_TOOLS_MAX
MAX_SIZE = 32 * 1024 * 1024       # DM_TOOL_MAX_SIZE
MAX_LIST = 48 * 1024 - 1          # what the DS downloads at most
LIMITS = {"id": 23, "name": 39, "version": 15, "file": 63, "install": 95, "fixes": 95, "card": 31, "url": 95}
OFF_LIMITS = {"dsmedic", "sys", "title", "ticket", "shared1", "shared2", "import", "tmp", "progress"}
PLAIN = re.compile(r"^[A-Za-z0-9._+\-/]+$")
URL = re.compile(r"""^https://[^/"<>\\^`{|}\x00-\x20\x7f-\U0010ffff][^"<>\\^`{|}\x00-\x20\x7f-\U0010ffff]*$""")
CHOICES = {"where": ("any", "sd", "card"), "console": ("any", "dsi", "dsi-family", "ds"),
           "kind": ("file", "installer"), "nand": ("yes", "no")}


def path_ok(p):
    """dm_tool_path_ok: an absolute file path DS Medic may install to."""
    if not p.startswith("/") or not PLAIN.match(p) or p.endswith("/"):
        return False
    parts = p[1:].split("/")
    if any(not x or x.startswith(".") for x in parts):
        return False
    return parts[0].lower() not in OFF_LIMITS


def file_ok(f):
    """dm_tool_file_ok: a relative name under <data>/tools/."""
    return bool(f) and PLAIN.match(f) is not None and not f.startswith("/") and \
        all(x and not x.startswith(".") for x in f.split("/"))


def sha1_of(path):
    h = hashlib.sha1()
    with open(path, "rb") as f:
        for chunk in iter(lambda: f.read(1 << 16), b""):
            h.update(chunk)
    return h.hexdigest()


def read_blocks(text):
    """[(header, [lines])]: the lines before the first block have header None."""
    blocks, cur = [], (None, [])
    for raw in text.splitlines():
        line = raw.strip()
        if line.startswith("[") and line.endswith("]"):
            blocks.append(cur)
            cur = (line, [])
        else:
            cur[1].append(raw.rstrip())
    blocks.append(cur)
    return blocks


def keys_of(lines):
    out = {}
    for line in lines:
        s = line.strip()
        if not s or s[0] in ";#" or "=" not in s:
            continue
        k, v = (x.strip() for x in s.split("=", 1))
        out.setdefault(k, []).append(v)
    return out


def check_tool(keys, link=False):
    """Why DS Medic would refuse this entry, or None."""
    one = {k: v[0] for k, v in keys.items()}
    for k in ("id", "name", "url") if link else ("id", "name", "file", "install"):
        if not one.get(k):
            return f"no {k}"
    if not re.match(r"^[A-Za-z0-9_\-]+$", one["id"]):
        return "bad id"
    for k, n in LIMITS.items():
        if len(one.get(k, "")) > n:
            return f"{k} is longer than {n} characters"
    if link and not URL.match(one["url"]):
        return "url must start with https:// and hold plain characters"
    if not link and not file_ok(one["file"]):
        return "bad file name"
    if not link and not path_ok(one["install"]):
        return "install path not allowed"
    for k, allowed in CHOICES.items():
        if k in one and one[k] not in allowed:
            return f"{k} must be {', '.join(allowed)}"
    return None


def is_key(line):
    s = line.strip()
    return bool(s) and s[0] not in ";#" and "=" in s


def make_list(template, tools_dir, today, source="tools.in"):
    blocks = read_blocks(template)
    out = ["; DS Medic tools list, made by tools/make_tools_list.py from " + source + ".",
           "; Each size and SHA-1 is of the file in the server's tools folder.", ""]
    warnings, n = [], 0
    for head, lines in blocks:
        if head is None:
            continue  # the template's instructions
        # comments and blank lines after a block's last key belong to the next part
        last = max((i for i, ln in enumerate(lines) if is_key(ln)), default=-1)
        own, tail = lines[:last + 1], lines[last + 1:]
        if head == "[tools]":
            out.append(head)
            out.extend(f"updated = {today}" if re.match(r"\s*updated\s*=", ln) else ln for ln in own)
            out.extend(tail)
            continue
        link = head == "[link]"
        if head != "[tool]" and not link:
            warnings.append(f"skipped an unknown block {head}")
            out.extend(tail)
            continue
        keys = keys_of(own)
        tid = (keys.get("id") or ["?"])[0]
        why = check_tool(keys, link)
        path = os.path.join(tools_dir, *keys["file"][0].split("/")) if not why and not link else None
        if not why and not link and not os.path.isfile(path):
            why = f"no file {keys['file'][0]} in {tools_dir}"
        size = 0
        if not why and not link:
            size = os.path.getsize(path)
            if size == 0 or size > MAX_SIZE:
                why = f"{keys['file'][0]} is {size} bytes (1 byte to 32 MB)"
        if not why and n == MAX_TOOLS:
            why = f"DS Medic shows {MAX_TOOLS} tools and links at most"
        if why:
            warnings.append(f"left out {tid}: {why}")
        else:
            n += 1
            out.append(head)
            out.extend(ln for ln in own if not re.match(r"\s*(size|sha1)\s*=", ln))
            if not link:
                out.append(f"size = {size}")
                out.append(f"sha1 = {sha1_of(path)}")
        out.extend(tail)
    text = "\n".join(out).rstrip("\n") + "\n"
    text = re.sub(r"\n{3,}", "\n\n", text)
    return text, n, warnings


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--data", required=True, help="the server's data folder (files in <data>/tools/)")
    ap.add_argument("--template", default=os.path.join(HERE, "tools.in"), help="default: tools/tools.in")
    ap.add_argument("--out", help="default: <data>/tools.txt")
    ap.add_argument("--date", help="the list's date (default: today)")
    a = ap.parse_args()
    tools_dir = os.path.join(a.data, "tools")
    with open(a.template, encoding="utf-8") as f:
        template = f.read()
    text, n, warnings = make_list(template, tools_dir, a.date or datetime.date.today().isoformat(),
                                  os.path.basename(a.template))
    for w in warnings:
        print("warning: " + w, file=sys.stderr)
    if len(text.encode("utf-8")) > MAX_LIST:
        print(f"error: the list is {len(text)} bytes; the DS reads {MAX_LIST} at most (shorten the comments)",
              file=sys.stderr)
        return 1
    if not text.isascii():
        print("warning: the list has characters that are not plain ASCII", file=sys.stderr)
    out = a.out or os.path.join(a.data, "tools.txt")
    os.makedirs(os.path.dirname(os.path.abspath(out)), exist_ok=True)
    tmp = out + ".tmp"
    with open(tmp, "w", encoding="utf-8", newline="\n") as f:
        f.write(text)
    os.replace(tmp, out)
    print(f"{out}: {n} tool(s)")
    return 0


if __name__ == "__main__":
    sys.exit(main())
