"""Simulator tests: the pretend DS Medic server (src/plat/sim/server.c). What it hands out (tools, updates), the
settings of consoles that use it, and what they sent to it.

SPDX-License-Identifier: MIT
"""
import hashlib
import json
import os
import re
import subprocess
import sys

from cards import nds_image, put
from config import HERE, ROOT, VERSION
from harness import PRIVATE, SETTINGS_OFF

SERVER = "http://diag.example/dsmedic/"


# the tools that write to the NAND are turned on (they are off until the user does that)
SETTINGS_SERVER = SETTINGS_OFF + f"server={SERVER}\r\n"
# the public key of the simulator's pretend server (src/plat/sim/server.c)
SERVER_KEY = "13be4feaeaf204c7fd3358fc9c00721881d174278128227ec674f37f7fe97b6d"


# the files that the test server offers
TOOLS_TEST = os.path.join(HERE, "tools_test.in")
TOOLS_ARGS = ["--tools", "{out}/server"]


def tool_files():
    """The files of the test server, by their name under <data>/tools/."""
    return {
        "godmode9i/GodMode9i.nds": nds_image("GODMODE9I", "GM9I", 0x00, 0x18000),
        "nds-bootstrap/nds-bootstrap-release.nds": nds_image("NDSBOOTSTRAP", "NDSB", 0x02, 0x24000),
        "twlmenu/main.srldr": nds_image("TWLMENUPP", "SRLA", 0x02, 0x30000),
        "unlaunch/UNLAUNCH.DSI": bytes((i * 13 + 5) & 0xFF for i in range(0x9000)),
        "pico/picoLoader7.bin": bytes((i * 3 + 1) & 0xFF for i in range(0x2400)),
        "broken.nds": nds_image("BROKEN", "BRKN", 0x00, 0x10000),
        "cutoff.nds": nds_image("CUTOFF", "CUTF", 0x00, 0x10000),
        "dsitool.nds": nds_image("DSITOOL", "DSIT", 0x03, 0x10000),
    }


def tools_server(ctx):
    """The test server's data folder, set up like a real one: the files in tools/, then
    tools/make_tools_list.py writes tools.txt."""
    data = os.path.join(ctx["out"], "server")
    for rel, blob in tool_files().items():
        put(os.path.join(data, "tools"), rel, blob)
    p = subprocess.run([sys.executable, os.path.join(ROOT, "tools", "make_tools_list.py"), "--data", data,
                        "--template", TOOLS_TEST, "--date", "2026-12-20"], stdout=subprocess.PIPE,
                       stderr=subprocess.PIPE)
    with open(os.path.join(ctx["out"], "make_tools_list.txt"), "wb") as f:
        f.write(p.stdout + p.stderr)


def uploads(run_dir):
    """Requests the simulated server received: [(head, body)], in order (a sealed one opened: "<op>\\n<body>")."""
    out = []
    names = [n for n in os.listdir(run_dir) if re.match(r"net_\d+\.txt$", n)] if os.path.isdir(run_dir) else []
    for name in sorted(names, key=lambda n: int(re.findall(r"\d+", n)[0])):
        raw = open(os.path.join(run_dir, name), "rb").read()
        head, _, body = raw.partition(b"\r\n\r\n")
        out.append((head.decode(errors="replace"), body))
    return out


def sealed(c, run=None, want=None):
    """Requests to the built-in server: [(op, body)], in order. Checks that each was encrypted, and says
    nothing to others on the network. want: the ops, in order. A plain GET of a file is "GET <path>"."""
    run_dir = (run or c.r).dir
    out = []
    for i, (head, body) in enumerate(uploads(run_dir)):
        line = head.split("\r\n", 1)[0]
        if line.startswith("GET "):
            c.ok(re.fullmatch(r"GET /(tools|update)/[\w.+/-]+ HTTP/1\.1", line) is not None,
                 f"request {i + 1}: only files come unencrypted ({line})")
            out.append((line[:-len(" HTTP/1.1")], b""))
            continue
        p = os.path.join(run_dir, f"net_{i + 1}.bin")
        raw = open(p, "rb").read() if os.path.exists(p) else b""
        op, _, text = body.partition(b"\n")
        c.ok(line == "POST /box HTTP/1.1" and "Content-Type: application/octet-stream" in head and
             f"\r\nContent-Length: {len(raw)}\r\n" in head + "\r\n", f"request {i + 1}: POST /box, {len(raw)} bytes")
        c.ok(raw[:4] == b"DSM1" and len(raw) == 52 + len(body), f"request {i + 1}: sealed")
        # every 6 bytes in a row of what is sent, and what identifies the console
        shown = [body[k:k + 6] for k in range(0, len(body) - 5) if body[k:k + 6] in raw]
        c.ok(not shown and op not in raw, f"request {i + 1}: nothing of it can be read on the network ({shown[:3]})")
        rest = re.sub(r"\r\n(User-Agent|Host): [^\r]*", "", head)
        leaks = [p for p in DIAG_PRIVATE + [r"TW\d{10}", r"Cookie", r"device", re.escape(op.decode())]
                 if re.search(p, rest, re.I)]
        c.ok(not leaks, f"request {i + 1}: the head says nothing about it ({leaks})")
        out.append((op.decode(errors="replace"), text))
    if want is not None:
        got = [o for o, _ in out]
        c.ok(got == want, f"requests {got} == {want}")
    return out


def outbox_of(c):
    p = os.path.join(c.r.card, "DSMedic", "outbox")
    return sorted(os.listdir(p)) if os.path.isdir(p) else []


DIAG_PRIVATE = PRIVATE + [r"192\.168\.1\.1\b", r"OldRouter", r"(?<!DS )Medic", r"Neighbour5G", r"CoffeeShop"]


def check_payload(c, body, what, serial=None, mode="DSi", sysver=None, trigger=None):
    """The report is JSON with the expected device facts and nothing private in it."""
    try:
        j = json.loads(body)
    except Exception as e:  # not JSON
        return c.ok(False, f"{what}: valid JSON ({e})")
    c.ok(j.get("schema") == "dsmedic-diag/1", f"{what}: schema dsmedic-diag/1")
    dev = j.get("device") or {}
    c.ok(dev.get("serial") == serial, f"{what}: device.serial = {serial} (got {dev.get('serial')})")
    c.ok(dev.get("mode") == mode, f"{what}: device.mode = {mode} (got {dev.get('mode')})")
    if sysver is not None:
        c.ok(dev.get("system_version") == sysver,
             f"{what}: device.system_version = {sysver} (got {dev.get('system_version')})")
    c.ok(re.fullmatch(r"[0-9A-F]{4}(-[0-9A-F]{4}){3}", dev.get("id") or "") is not None,
         f"{what}: random device ID ({dev.get('id')})")
    if trigger:
        got = (j.get("upload") or {}).get("trigger")
        c.ok(got == trigger, f"{what}: upload.trigger = {trigger} (got {got})")
    # nothing private: the console's own serial number is the one identifier sent
    rest = dict(j, device={k: v for k, v in dev.items() if k != "serial"})
    text = json.dumps(rest, ensure_ascii=False)
    for p in DIAG_PRIVATE:
        m = re.search(p, text)
        c.ok(m is None, f"{what}: holds no /{p}/" + (f" (found '{text[max(0, m.start() - 30):m.end() + 30]}')"
                                                     if m else ""))
    return j


def check_post(c, head, body, host="diag.example", path="/dsmedic/upload"):
    c.ok(head.startswith(f"POST {path} HTTP/1.1\r\n"), f"request is POST {path} (got {head.splitlines()[0]})")
    c.ok(f"\r\nHost: {host}\r\n" in head + "\r\n", f"Host: {host}")
    c.ok("Content-Type: application/json" in head, "Content-Type: application/json")
    m = re.search(r"Content-Length: (\d+)", head)
    c.ok(m and int(m.group(1)) == len(body), f"Content-Length matches the body ({len(body)} bytes)")
    c.ok("User-Agent: DSMedic/" in head, "User-Agent names DS Medic")


def server_file(c, rel):
    return tool_files()[rel]


def check_tool_gets(c, want):
    """The requests: GET <server>tools.txt and GET <server>tools/<file>, in order, with nothing private."""
    reqs = uploads(c.r.dir)
    lines = [h.split("\r\n", 1)[0] for h, _ in reqs]
    c.ok(lines == [f"GET /dsmedic/{w} HTTP/1.1" for w in want], f"requests {lines} == {want}")
    for i, (head, body) in enumerate(reqs):
        c.ok("\r\nHost: diag.example" in head and re.search(r"\r\nUser-Agent: DSMedic/[\d.]+ "
                                                           r"\(Nintendo DS\)", head) is not None and not body,
             f"request {i + 1}: Host, the app version only, no body")
        rest = re.sub(r"\r\nUser-Agent: [^\r]*", "", head.split("\r\n", 1)[-1])
        leaks = [p for p in DIAG_PRIVATE + [r"TW\d{10}", r"Cookie", r"device"] if re.search(p, rest, re.I)]
        c.ok(not leaks, f"request {i + 1}: nothing private ({leaks})")


NEW_VERSION = "9.9.0"
OLD_SELF = nds_image("DSMEDICOLD", "DSMO", 0x02, 0x1C000)  # the copy of DS Medic the card has
SELF_DSI = "_nds/DSMedic.nds"  # where the simulator says DS Medic was started from (argv[0])
SELF_DS = "DSMedic.nds"


def update_files():
    return {"twl": nds_image("DSMEDICNEW", "DSMN", 0x02, 0x20000),
            "dspico": nds_image("DSMEDICNEWP", "DSMP", 0x02, 0x21000),
            "flashcart": nds_image("DSMEDICNEWF", "DSMF", 0x02, 0x22000)}


RELEASE = {"twl": "DSMedic_TWL.nds", "dspico": "DSMedic_DSpico.nds", "flashcart": "DSMedic_Flashcart.nds"}


def update_server(self_rel, editions=tuple(RELEASE), version=NEW_VERSION, branch="main"):
    """prep: the server's update/ folder and the list of a branch (update.txt, beta.txt or tester.txt), made by
    tools/make_update.py from the release's files, and the card's own (older) copy of DS Medic at self_rel."""
    def prep(ctx):
        data = os.path.join(ctx["out"], "server")
        rel = os.path.join(ctx["out"], "release")
        files = []
        for ed in editions:
            name = RELEASE[ed]
            put(rel, name, update_files()[ed])
            files.append(os.path.join(rel, name))
        p = subprocess.run([sys.executable, "-I", os.path.join(ROOT, "tools", "make_update.py"), "--data", data,
                            "--nds", *files, "--version", version, "--date", "2027-01-15", "--branch", branch,
                            "--notes", "Faster checks on big cards", "--notes", "Support for more flashcarts"],
                           stdout=subprocess.PIPE, stderr=subprocess.PIPE)
        with open(os.path.join(ctx["out"], "make_update.txt"), "wb") as f:
            f.write(p.stdout + p.stderr)
        put(ctx["card"], self_rel, OLD_SELF)
    return prep


def check_update_list(c, version=NEW_VERSION, n=3):
    p = os.path.join(c.r.dir, "make_update.txt")
    text = open(p, encoding="utf-8", errors="replace").read() if os.path.exists(p) else ""
    c.ok(f"update.txt: DS Medic {version}, {n} file(s)" in text, f"make_update.py wrote the list ({text[-80:]!r})")


def check_update(s, branch="main", switch=False):
    """More > Updates, and the branch, which is then asked for something newer. switch: this copy follows another
    one, so the question comes first."""
    s.tester = s.tester or branch == "tester"
    s.menu(branch)
    if switch:
        s.until("ask Switch to " + branch.capitalize()).shot("switch_to_" + branch).press("A")
    return s


def no_private(c, text, what):
    text = text.replace("github.com/snakeyfr/DSMedic", "github.com/(project)")  # the project's page is public
    for p in DIAG_PRIVATE:
        m = re.search(p, text)
        c.ok(m is None, f"{what}: holds no /{p}/" + (f" (found '{text[max(0, m.start() - 30):m.end() + 30]}')"
                                                     if m else ""))


BUILTIN = ["--builtin-server", "http://dsmedic.example/", "--builtin-key", SERVER_KEY]


SECRET = "00112233445566778899aabbccddeeff"
SETTINGS_120 = ("diagnostics=on\r\nask_after_tests=on\r\ntheme=console\r\nsimple_view=no\r\nlast_version=1.2.0\r\n"
                f"uploads=0\r\nreports=2\r\ndevice_secret={SECRET}\r\n")


def old_device_id(mac, console_type):
    """The device ID DS Medic 1.2.0 made."""
    h = hashlib.sha1(b"DSMedic device id v1" + bytes.fromhex(SECRET) + mac + bytes([console_type])).hexdigest().upper()
    return "-".join(h[i:i + 4] for i in range(0, 16, 4))


OLD_ID = {"dsi": old_device_id(bytes.fromhex("0009BF123456"), 0x57),  # the simulated consoles' MAC address
          "dslite": old_device_id(bytes.fromhex("0009BF123456"), 0x20)}


SETTINGS_ON = f"diagnostics=on\r\nask_after_tests=on\r\nlast_version={VERSION}\r\ntold_server=yes\r\n"


SETTINGS_ASKS = (f"diagnostics=on\r\nask_after_tests=off\r\nlast_version={VERSION}\r\ntold_server=yes\r\n"
                 f"unlocked_features=on\r\ndevice_secret={SECRET}\r\n")
ALL_UNLOCKED = "updates history files theme gamecard signal readtest space"
SETTINGS_TESTER = SETTINGS_ASKS + f"tester=yes\r\nunlocked={ALL_UNLOCKED}\r\n"
SERIAL = "TW1234567890"  # of the test NAND


def hellos(c, n, run=None):
    """The questions about unlocked features: [{name: value}], in order. Checks that there were n, that each was
    encrypted, and that they say who the console is without its serial number."""
    run_dir = (run or c.r).dir
    names = sorted((x for x in os.listdir(run_dir) if re.match(r"hello_\d+\.txt$", x)),
                   key=lambda x: int(re.findall(r"\d+", x)[0])) if os.path.isdir(run_dir) else []
    out = []
    for i, name in enumerate(names):
        raw = open(os.path.join(run_dir, name), "rb").read()
        head, _, body = raw.partition(b"\r\n\r\n")
        p = os.path.join(run_dir, name[:-4] + ".bin")
        box = open(p, "rb").read() if os.path.exists(p) else b""
        op, _, text = body.partition(b"\n")
        c.ok(op == b"hello" and head.startswith(b"POST /box HTTP/1.1\r\n"), f"question {i + 1}: POST /box, op hello")
        shown = [body[k:k + 6] for k in range(0, len(body) - 5) if body[k:k + 6] in box]
        c.ok(box[:4] == b"DSM1" and not shown, f"question {i + 1}: sealed, nothing of it can be read ({shown[:3]})")
        c.ok(SERIAL.encode() not in raw, f"question {i + 1}: a code made from the serial number, not the number")
        out.append(dict(line.split(" = ", 1) for line in text.decode().splitlines() if " = " in line))
    c.ok(len(out) == n, f"{len(out)} question(s) about unlocked features == {n}")
    return out


def serial_code(serial):
    return hashlib.sha512(b"DSMedic serial v1" + serial.encode()).hexdigest()[:32]


FLASH_SELF = "Apps/DSMedic_Flashcart.nds"
FLASH_AT = ["--self", "fat:/" + FLASH_SELF]
