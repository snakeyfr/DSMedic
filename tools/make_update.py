#!/usr/bin/env python3
"""Puts a DS Medic release on your DS Medic server for More > Updates.

    make_update.py --data DIR --zip DSMedic_v1.3.0.zip [--notes TEXT ...]
    make_update.py --data DIR --nds build/DSMedic_TWL.nds build/DSMedic_DSpico.nds build/DSMedic_Flashcart.nds \
                   --version 1.5.0.1 --branch beta

Copies the release's .nds files to DIR/update/ and writes DIR/update.txt with
their sizes and SHA-1s, which tools/diag_server.py then serves:

    GET <prefix>update.txt        the newest version on Main, and what changed
    GET <prefix>beta.txt          the same for Beta (--branch beta)
    GET <prefix>update/<file>     the files (DS Medic checks size and SHA-1)

A console on Beta only reads beta.txt. So when a finished version is newer than
the last beta, put it on both.

From a release zip (dist/DSMedic_v<version>.zip, or the one on the releases
page) the version comes from the zip's name. If that version was built more
than once, give the full number with --version (DM_VERSION_FULL in
src/core/common/dm_common.h), or DS Medic takes the file for an older one.
--notes lines (up to 8) are shown on the console before it updates; without
them the console shows none.

Only the DS Medic files are taken from a zip, by name, and nothing in it is
run or unpacked anywhere else. Standard library only.
SPDX-License-Identifier: MIT
"""
import argparse
import datetime
import hashlib
import os
import re
import sys
import zipfile

MAX_SIZE = 16 * 1024 * 1024  # as the console (src/core/online/update.h)
MAX_NOTES = 8
VERSION = re.compile(r"^\d{1,4}(\.\d{1,4}){0,3}$")
FILES = {"twl": "DSMedic_TWL.nds", "dspico": "DSMedic_DSpico.nds", "flashcart": "DSMedic_Flashcart.nds"}
LISTS = {"main": "update.txt", "beta": "beta.txt", "tester": "tester.txt"}  # by branch
NAMES = {name: ed for ed, name in FILES.items()}
NAMES["DSMedic_Pico.nds"] = "flashcart"  # version 1.0.0's name for it


def die(msg):
    sys.exit(f"make_update.py: {msg}")


def edition_of(name):
    base = os.path.basename(name)
    if base in NAMES:
        return NAMES[base]
    low = base.lower()
    return next((ed for ed in FILES if low.endswith(".nds") and ed in low), None)


def version_in(name):
    """The version in a zip's name: 1.4.0, or 1.5.0.2 for the beta DSMedic_v1.5.0-beta.2.zip."""
    m = re.search(r"DSMedic_v(\d{1,4}(?:\.\d{1,4}){0,3}|\d{1,4}(?:\.\d{1,4}){2}-beta\.\d{1,4})\.zip$", name)
    return m.group(1).replace("-beta", "") if m else None


def from_zip(path):
    """{edition: (file name, bytes)} and the version from the zip's name."""
    found = {}
    with zipfile.ZipFile(path) as z:
        for info in z.infolist():
            base = info.filename.replace("\\", "/").rsplit("/", 1)[-1]
            if base not in NAMES or info.is_dir():
                continue
            if info.file_size > MAX_SIZE:
                die(f"{info.filename} is over {MAX_SIZE // (1024 * 1024)} MB")
            ed = NAMES[base]
            if ed in found:
                die(f"the zip has two {ed} files")
            found[ed] = (FILES[ed], z.read(info))
    return found, version_in(os.path.basename(path))


def from_files(paths):
    found = {}
    for p in paths:
        ed = edition_of(p)
        if not ed:
            die(f"{p}: cannot tell the build from the name (want ...TWL....nds, ...DSpico....nds or "
                "...Flashcart....nds)")
        if ed in found:
            die(f"two {ed} files given")
        size = os.path.getsize(p)
        if size <= 0 or size > MAX_SIZE:
            die(f"{p}: size {size} is not allowed")
        with open(p, "rb") as f:
            found[ed] = (FILES[ed], f.read())
    return found


def clean_note(s):
    s = "".join(c for c in s if 0x20 <= ord(c) < 0x7F).strip()
    if len(s) > 99:
        s = s[:96].rstrip() + "..."
    return s


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--data", required=True, help="the server's data folder (diag_server.py --data)")
    src = ap.add_mutually_exclusive_group(required=True)
    src.add_argument("--zip", help="a release zip, DSMedic_v<version>.zip")
    src.add_argument("--nds", nargs="+", help="the .nds files of one version")
    ap.add_argument("--version", help="the version of the files (needed with --nds)")
    ap.add_argument("--branch", choices=LISTS, default="main", help="who gets it (default: main)")
    ap.add_argument("--date", default=datetime.date.today().isoformat(), help="release date (default: today)")
    ap.add_argument("--notes", action="append", default=[], help="a line on what changed (repeat, up to 8)")
    a = ap.parse_args()

    if a.zip:
        found, zip_version = from_zip(a.zip)
        version = a.version or zip_version
    else:
        found = from_files(a.nds)
        version = a.version
    if not version:
        die("give --version (it could not be read from the zip's name)")
    if not VERSION.match(version):
        die(f"version {version!r} is not like 1.3.0")
    if not found:
        die("no DS Medic .nds files found")
    notes = [n for n in (clean_note(x) for x in a.notes) if n]
    if len(notes) > MAX_NOTES:
        die(f"at most {MAX_NOTES} --notes lines")
    date = "".join(c for c in a.date if 0x20 <= ord(c) < 0x7F)[:15]

    folder = "" if a.branch == "main" else a.branch + "/"  # so that the files of two branches do not get mixed up
    up = os.path.join(a.data, "update", folder)
    os.makedirs(up, exist_ok=True)
    lines = ["# DS Medic update list, made by tools/make_update.py. Served by tools/diag_server.py",
             f"# as <prefix>{LISTS[a.branch]}; the files below are in update/.",
             "[update]", f"version = {version}", f"date = {date}"]
    if a.branch != "main":
        lines.append(f"branch = {a.branch}")
    lines += [f"notes = {n}" for n in notes]
    for ed in FILES:
        if ed not in found:
            continue
        name, data = found[ed]
        tmp = os.path.join(up, name + ".tmp")
        with open(tmp, "wb") as f:
            f.write(data)
        os.replace(tmp, os.path.join(up, name))
        lines += ["[file]", f"edition = {ed}", f"file = {folder}{name}", f"size = {len(data)}",
                  f"sha1 = {hashlib.sha1(data).hexdigest()}"]
        print(f"  {ed:9} update/{folder}{name}  {len(data)} bytes")
    out = os.path.join(a.data, LISTS[a.branch])
    with open(out + ".tmp", "w", newline="\r\n") as f:
        f.write("\n".join(lines) + "\n")
    os.replace(out + ".tmp", out)
    print(f"{out}: DS Medic {version}, {len(found)} file(s)")
    return 0


if __name__ == "__main__":
    sys.exit(main())
