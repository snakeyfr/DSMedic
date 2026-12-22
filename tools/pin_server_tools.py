#!/usr/bin/env python3
"""Pins the tools DS Medic's server offers to exact files of official releases.

    python3 tools/pin_server_tools.py            check every pinned file
    python3 tools/pin_server_tools.py --latest   move to each project's newest release

server/content/tools.json names each tool's GitHub project and release file.
This script downloads those files, and writes the version, size and SHA-1 (and
where the tool sits inside a zip) next to them. The server hands out only what
is pinned here, and DS Medic checks every download against the same size and
SHA-1, so a file changed later on never reaches a console.

Look at what --latest changed (git diff) before you commit it: that is the
moment a new version is accepted. Nothing that is downloaded is ever run.
Needs curl. Standard library only. SPDX-License-Identifier: MIT
"""
import argparse
import datetime
import hashlib
import io
import json
import os
import re
import struct
import subprocess
import sys
import zipfile
import zlib

HERE = os.path.dirname(os.path.abspath(__file__))
TOOLS = os.path.join(HERE, "..", "server", "content", "tools.json")
MAX_SIZE = 32 * 1024 * 1024  # DM_TOOL_MAX_SIZE in the app
REPO = re.compile(r"^[A-Za-z0-9_.-]+/[A-Za-z0-9_.-]+$")
FILE = re.compile(r"^[A-Za-z0-9_.+-]+$")


def die(msg):
    sys.exit(f"pin_server_tools.py: {msg}")


def curl(*args):
    r = subprocess.run(["curl", "-sS", "--proto", "=https", "--max-time", "120", *args], capture_output=True)
    if r.returncode:
        die(f"curl: {r.stderr.decode(errors='replace').strip()}")
    return r.stdout


def newest_tag(repo):
    """The tag of the newest release (not a pre-release)."""
    where = curl("-o", os.devnull, "-w", "%{redirect_url}", f"https://github.com/{repo}/releases/latest/download/x")
    m = re.search(r"/releases/download/([^/]+)/x$", where.decode())
    if not m:
        die(f"{repo}: no newest release found")
    return m.group(1)


def fetch(url):
    data = curl("-L", "--fail", url)
    if not data or len(data) > MAX_SIZE:
        die(f"{url}: {len(data)} bytes")
    return data


def pin(tool, tag, cache):
    """The fields that pin a tool to its file in one release."""
    if not REPO.match(tool["repo"]) or not FILE.match(tool["asset"]):
        die(f"{tool['id']}: odd project or file name")
    url = f"https://github.com/{tool['repo']}/releases/download/{tag}/{tool['asset']}"
    if url not in cache:
        cache[url] = fetch(url)
    data = cache[url]
    out = {"tag": tag, "version": tag.lstrip("v")}
    if "entry" in tool:
        with zipfile.ZipFile(io.BytesIO(data)) as z:
            info = z.getinfo(tool["entry"])
        if info.compress_type != zipfile.ZIP_DEFLATED or info.flag_bits & 1 or info.file_size > MAX_SIZE:
            die(f"{tool['id']}: {tool['entry']} is not packed the way the server reads")
        name_len, extra_len = struct.unpack_from("<HH", data, info.header_offset + 26)
        at = info.header_offset + 30 + name_len + extra_len
        packed = data[at:at + info.compress_size]
        data = zlib.decompress(packed, -15)
        if len(data) != info.file_size or zlib.crc32(data) != info.CRC:
            die(f"{tool['id']}: the zip is damaged")
        out.update(at=at, packed=info.compress_size)
    if data[0xC0:0xC4] != b"\x24\xff\xae\x51":
        die(f"{tool['id']}: not a DS program")
    out.update(size=len(data), sha1=hashlib.sha1(data).hexdigest())
    return out


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--latest", action="store_true", help="pin each project's newest release")
    a = ap.parse_args()
    with open(TOOLS, encoding="utf-8") as f:
        doc = json.load(f)
    cache, tags, wrong, changed = {}, {}, 0, 0
    for t in doc["tools"]:
        if a.latest or "tag" not in t:
            if not a.latest:
                die(f"{t['id']} is not pinned yet: use --latest")
            tag = tags.setdefault(t["repo"], None) or newest_tag(t["repo"])
            tags[t["repo"]] = tag
        else:
            tag = t["tag"]
        got = pin(t, tag, cache)
        same = all(t.get(k) == v for k, v in got.items())
        print(f"  {'ok     ' if same else 'changed'} {t['id']:24} {got['version']:10} {got['size']:>9} bytes  "
              f"{got['sha1']}")
        if not same:
            if a.latest:
                t.update(got)
                changed += 1
            else:
                wrong += 1
    if changed:
        doc["updated"] = datetime.date.today().isoformat()
        with open(TOOLS + ".tmp", "w", encoding="utf-8", newline="\n") as f:
            json.dump(doc, f, indent=2)
            f.write("\n")
        os.replace(TOOLS + ".tmp", TOOLS)
        print(f"{changed} tool(s) pinned in server/content/tools.json: look at the changes before you commit them")
    if wrong:
        die(f"{wrong} file(s) are not what was pinned")


if __name__ == "__main__":
    main()
