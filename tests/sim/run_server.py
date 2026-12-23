#!/usr/bin/env python3
"""DS Medic's own code against its real server, both on this PC.

    cd server && npm ci && cd ..
    python3 tests/sim/run_server.py build/host build/server_test [--only a,b] [--jobs N]

The app runs in the simulator with --net-real, so its requests travel over a
real connection. server/ answers them: the code that Cloudflare runs, in
Cloudflare's own runtime (server/test/serve.mjs), a new one for each scenario.
The wire between the two keeps what others on the network would see, and can
change it on the way.

Uses the helpers of run_scenarios.py, which has the scenarios with a pretend
server. SPDX-License-Identifier: MIT
"""
import hashlib
import json
import os
import re
import socket
import subprocess
import sys
import threading
import zlib

import run_scenarios as R
from run_scenarios import SETTINGS_ON, VERSION, put, scenario

R.SCENARIOS.clear()
SCENARIOS = R.SCENARIOS
CONTENT = os.path.join(R.ROOT, "server", "content")
REAL = ["--net-real", "--builtin-server", "http://127.0.0.1:{port}/", "--builtin-key", "{key}"]


class Server:
    """server/ in Cloudflare's runtime on this PC. setup: what server/test/serve.mjs reads."""

    def __init__(self, out, setup):
        path, log = os.path.join(out, "setup.json"), os.path.join(out, "server.log")
        with open(path, "w") as f:
            json.dump(setup, f)
        with open(log, "wb") as err:
            self.p = subprocess.Popen(["node", os.path.join(R.ROOT, "server", "test", "serve.mjs"), path],
                                      stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=err)
        first = self.p.stdout.readline()
        if not first:
            raise RuntimeError("the server did not start: " + open(log, errors="replace").read()[-600:])
        self.key = json.loads(first)["key"]
        self.port = int(re.search(r":(\d+)/", json.loads(first)["base"]).group(1))
        self.lock = threading.Lock()  # the wire's thread asks too

    def ask(self, **what):
        with self.lock:
            self.p.stdin.write((json.dumps(what) + "\n").encode())
            self.p.stdin.flush()
            got = json.loads(self.p.stdout.readline())
        if isinstance(got, dict) and "error" in got:
            raise RuntimeError(got["error"])
        return got

    def sql(self, query, *args):
        return self.ask(sql=query, args=args)

    def admin(self, act, **fields):
        """Presses a button on the admin page, signed in. Returns what the page says."""
        return self.ask(admin=dict(fields, act=act)).get("said")

    def upload(self, what, files):
        """Sends files ({name: path}) on the admin page. Returns what the page says."""
        return self.ask(upload=dict(what=what, files=files)).get("said")

    def reports(self):
        """[(id, report)], the oldest first."""
        return [(r["id"], json.loads(r["body"])) for r in self.sql("SELECT id, body FROM reports ORDER BY n")]

    def copy(self, rid, device=None):
        """Stores the first report again under another ID, and as another device's if given."""
        rest = "at, serial, model, board, sysver, mode, flashcart, version, edition, score, fails, warns, problems, size, body"
        self.sql(f"INSERT INTO reports (id, digest, device, {rest}) SELECT ?, ?, coalesce(?, device), {rest} "
                 "FROM reports ORDER BY n LIMIT 1", rid, "copy " + rid, device)

    def stop(self):
        self.p.stdin.close()
        self.p.wait(30)


class Wire:
    """The network between the console and the server: keeps every request and answer. change(n, request, answer)
    returns the pair as others changed it: first with answer None, then with both (n counts from 1)."""

    def __init__(self, to):
        self.to = to
        self.seen = []
        self.change = lambda n, request, answer: (request, answer)
        self.listen = socket.create_server(("127.0.0.1", 0))
        self.port = self.listen.getsockname()[1]
        threading.Thread(target=self.run, daemon=True).start()

    def run(self):
        while True:
            try:
                conn, _ = self.listen.accept()
            except OSError:
                return  # stopped
            with conn:
                conn.settimeout(20)
                self.one(conn)

    def one(self, conn):
        data = b""
        while b"\r\n\r\n" not in data:
            more = conn.recv(65536)
            if not more:
                return
            data += more
        m = re.search(rb"\r\nContent-Length: (\d+)\r\n", data)
        whole = data.index(b"\r\n\r\n") + 4 + (int(m.group(1)) if m else 0)
        while len(data) < whole:
            data += conn.recv(65536)
        n = len(self.seen) + 1
        sent, _ = self.change(n, data, None)
        answer = b""
        with socket.create_connection(("127.0.0.1", self.to), 20) as up:
            up.sendall(sent)
            while True:
                more = up.recv(65536)
                if not more:
                    break
                answer += more
        self.seen.append((data, answer))
        conn.sendall(self.change(n, data, answer)[1])

    def stop(self):
        self.listen.close()


def serve(out, files=None, tools=None, updates=None, made_up=False):
    """Starts the server. files: {address: bytes}, what the internet has. made_up: a made-up file for every tool."""
    setup = dict(files={}, made_up=made_up)
    for i, (url, blob) in enumerate((files or {}).items()):
        put(out, f"internet/{i}", blob)
        setup["files"][url] = os.path.join(out, "internet", str(i))
    if tools is not None:
        setup["tools"] = tools
    if updates is not None:
        setup["updates"] = updates
    return Server(out, setup)


def real(files=None, tools=None, updates=None, more=None, made_up=False):
    """prep: starts the server and the wire to it. more: another prep to call."""
    def prep(ctx):
        ctx["server"] = serve(ctx["out"], files, tools, updates, made_up)
        ctx["wire"] = Wire(ctx["server"].port)
        ctx["key"], ctx["port"] = ctx["server"].key, ctx["wire"].port

        def stop():
            ctx["wire"].stop()
            ctx["server"].stop()
        ctx["stop"] = stop
        if more:
            more(ctx)
    return prep


def shown(c, name, pattern, run=None):
    """What a pattern's group is in the text of a screenshot, or None."""
    r = run or c.r
    for fn in r.screens:
        if re.search(r"^\d+_" + re.escape(name) + r"\.png$", fn):
            text = " ".join(re.sub(r"^\s*-?\d+,\s*-?\d+ ", "", line)
                            for line in open(os.path.join(r.dir, fn[:-4] + ".txt"), errors="replace"))
            m = re.search(pattern, re.sub(r"\s+", " ", text))
            return m.group(1) if m else None
    return None


def check_wire(c, want):
    """The requests in order ("box" or a path), and that nobody on the way could read what a sealed one says."""
    seen = c.r.ctx["wire"].seen
    lines = [q.split(b"\r\n", 1)[0].decode() for q, _ in seen]
    asked = ["POST /box HTTP/1.1" if w == "box" else f"GET {w} HTTP/1.1" for w in want]
    c.ok(lines == asked, f"requests {lines} == {asked}")
    for i, (request, answer) in enumerate(seen):
        if not request.startswith(b"POST /box "):
            continue
        body, back = request.split(b"\r\n\r\n", 1)[1], answer.split(b"\r\n\r\n", 1)[1]
        words = [b"schema", b"dsmedic", b"TW1234567890", b"upload", b"feedback", b"forget", b"get ", b"Nintendo",
                 b"\"ok\"", b"[tool", b"[fix", b"[update", b"HomeNet"]
        c.ok(body[:4] == b"DSM1" and not [w for w in words if w in body or w in back],
             f"request {i + 1} and its answer cannot be read on the way")
        c.ok(b"cache-control: no-store" in answer.lower() or answer.split(b" ", 2)[1] != b"200",
             f"answer {i + 1} may not be kept by anything on the way")


def last_sent(c):
    """The report the card keeps a copy of (View data), as the server should have it: all but the app's name."""
    p = os.path.join(c.r.card, "DSMedic", "diagnostics_last.json")
    doc = json.load(open(p)) if os.path.exists(p) else {"app": {}}
    doc["app"].pop("name", None)
    return doc


# ---------------------------------------------------------------------------


@scenario("server_reports", "twl", "dsi", R.card_twl, settings=None, prep=real(), args=REAL,
          desc="First start, a full report and a test: the server stores both reports whole, exactly as the "
               "console made them, and the console shows the ID the server gave")
def _(s):
    s.consent("A")
    s.menu("report").until("ask Generate Full Report").press("B").until("msg Report saved", 400000).press("A")
    s.until("results").press("B").upload_prompt("A")
    s.until("msg Diagnostics sent", 20000).shot("sent_full").press("A")
    s.simple("firmware", "firmware").upload_prompt("A")
    s.until("msg Diagnostics sent", 20000).shot("sent_test").press("A")
    return s.exit()


def _check(c):
    c.exit_ok()
    got = c.r.ctx["server"].reports()
    c.ok(len(got) == 2, f"the server has two reports ({len(got)})")
    if len(got) != 2:
        return
    for (rid, doc), shot in zip(got, ("sent_full", "sent_test")):
        c.ok(shown(c, shot, r"Upload ID: (\S+)") == rid, f"{shot}: the console shows the server's ID {rid}")
        R.check_payload(c, json.dumps(doc), shot, serial="TW1234567890", sysver="1.4.5U")
    full, test = got[0][1], got[1][1]
    c.ok(test == last_sent(c), "the server stored exactly what the console sent")
    c.ok(len(full["results"]) >= 8 and sum(len(r["lines"]) for r in full["results"]) > 40,
         f"the full report has {len(full['results'])} tests with their lines")
    c.ok((full["upload"]["trigger"], test["upload"]["trigger"]) == ("after-test:report", "after-test:firmware"),
         "what each was made after")
    c.ok(full["device"]["board"] and full["device"]["system_version"] == "1.4.5U" and full["overall"]["score"],
         f"motherboard, system version and score ({full['device']['board']}, {full['overall']['score']})")
    rows = c.r.ctx["server"].sql("SELECT serial, model, sysver, score FROM reports ORDER BY n LIMIT 1")
    c.ok(rows == [dict(serial="TW1234567890", model=full["device"]["model"], sysver="1.4.5U",
                       score=full["overall"]["score"])], f"its columns for the admin page ({rows})")
    check_wire(c, ["box", "box"] * 2)  # each report, then: is anything unlocked?


SCENARIOS[-1]["check"] = _check


# ---------------------------------------------------------------------------


@scenario("server_reports_lite", "pico", "dslite", R.card_pico, basic=True, settings=SETTINGS_ON, prep=real(),
          args=REAL, desc="A DS Lite with a flashcart: its report, with no serial number, is stored as sent")
def _(s):
    s.boot().quick_check()
    s.press("B").upload_prompt("A").until("msg Diagnostics sent", 20000).shot("sent").press("A")
    return s.exit()


def _check(c):
    c.exit_ok()
    got = c.r.ctx["server"].reports()
    c.ok(len(got) == 1 and got[0][1] == last_sent(c), "the server stored exactly what the console sent")
    if got:
        d = got[0][1]["device"]
        R.check_payload(c, json.dumps(got[0][1]), "report", serial=None, mode="DS")
        c.ok(d["flashcart"] and "DSpico" in d["flashcart"] and d["basic"] is True, f"the flashcart ({d['flashcart']})")
    check_wire(c, ["box"] * 2)


SCENARIOS[-1]["check"] = _check


# ---------------------------------------------------------------------------


def biggest(ctx):
    """prep: a report of about 43 KB waits on the card, close to the most that DS Medic makes."""
    lines = [["WARN", f"Line {i}: " + "x" * 90] for i in range(9)]
    doc = {"schema": "dsmedic-diag/1", "app": {"name": "DS Medic", "version": "1.2.0", "edition": "TWiLight"},
           "upload": {"trigger": "menu", "session": "E4536372", "seq": 1, "uptime_s": 9,
                      "console_time": "2026-12-20T10:00:03"},
           "device": {"id": R.OLD_ID["dsi"], "serial": "TW1234567890", "model": "Nintendo DSi", "mode": "DSi"},
           "overall": {"score": 50, "verdict": "POOR", "fails": 0},
           "results": [{"id": f"t{i}", "title": f"Test {i}", "status": "WARN", "score": 50, "ms": 5, "pass": 0,
                        "warn": len(lines), "fail": 0, "summary": "made up", "lines": lines, "cut": 0}
                       for i in range(38)], "repairs": [], "errors": []}
    text = json.dumps(doc, separators=(",", ":"))
    assert 41 * 1024 < len(text) < 44 * 1024, len(text)
    put(ctx["card"], "DSMedic/outbox/report_00001.json", text.encode())
    put(ctx["card"], "DSMedic/outbox/report_00002.json", b'{"schema":"dsmedic-diag/1","device":{"id":"' +
        R.OLD_ID["dsi"].encode() + b'"}}')


@scenario("server_waiting", "twl", "dsi", R.card_twl, settings=R.SETTINGS_120, prep=real(more=biggest), args=REAL,
          desc="After the update from 1.2.0: the biggest report DS Medic can make waits on the card and is taken; "
               "one that is not complete is refused, deleted, and does not hold up the others")
def _(s):
    s.until("ask3 Diagnostics").press("A").until("msg What's new in " + VERSION).press("A")
    s.until("msg What goes online").press("A")
    s.simple("firmware", "firmware").upload_prompt("A")
    s.until("msg Diagnostics sent", 20000).shot("sent").press("A")
    return s.exit()


def _check(c):
    c.exit_ok()
    got = c.r.ctx["server"].reports()
    c.ok(len(got) == 2, f"the server took two ({len(got)})")
    if len(got) == 2:
        c.ok(sum(len(r["lines"]) for r in got[0][1]["results"]) == 38 * 9, "the big one whole")
        c.ok(len({d["device"]["id"] for _, d in got}) == 1 and got[0][1]["device"]["id"] != R.OLD_ID["dsi"],
             "both under this console's new device ID")
    c.card_text("DSMedic/diag_log.txt", r"the server refused report_00002\.json, deleted: The report is not complete")
    c.ok(not R.outbox_of(c), "nothing waits on the card any more")
    check_wire(c, ["box"] * 4)


SCENARIOS[-1]["check"] = _check


# ---------------------------------------------------------------------------


@scenario("server_delete", "twl", "dsi", R.card_twl, settings=SETTINGS_ON, prep=real(), args=REAL, args2=REAL,
          desc="Delete my data: every report of this console is gone from the server at once, another console's "
               "stays; asked again, there is nothing left to delete")
def _(s):
    s.boot().simple("firmware", "firmware").upload_prompt("A").until("msg Diagnostics sent", 20000).press("A")
    s.simple("clock", "clock").upload_prompt("A").until("msg Diagnostics sent", 20000).press("A")
    return s.exit()


def _between(ctx):  # a report from another console
    ctx["server"].copy("DM-2222-2222", "0000-0000-0000-0000")
    ctx["before"] = ctx["server"].sql("SELECT count(*) AS n FROM reports")[0]["n"]


SCENARIOS[-1]["between"] = _between


def _second(s):
    s.boot()
    R.diag_settings(s, 4).until("ask Delete my data").press("A").until("msg Deleted", 20000).shot("gone").press("A")
    s.until("Diagnostics").press("A").until("ask Delete my data").press("A")
    s.until("msg Deleted", 20000).shot("again").press("A")
    s.until("Diagnostics").press("B").until("Settings").press("B")
    return s.exit()


SCENARIOS[-1]["script2"] = _second


def _check(c):
    c.exit_ok()
    c.ok(c.r.ctx["before"] == 3, "the server had two reports of this console and one of another")
    c.shot_text("gone", r"Deleted: 2 reports on the server")
    c.shot_text("again", r"The server has no reports from this console and card")
    left = c.r.ctx["server"].sql("SELECT id FROM reports")
    c.ok(left == [{"id": "DM-2222-2222"}], f"only the other console's report is left ({left})")
    check_wire(c, ["box", "box"] * 2 + ["box"] * 2)  # after "Delete my data" it says nothing more about itself


SCENARIOS[-1]["check"] = _check


# ---------------------------------------------------------------------------

WORDS = "It says \"42%\" & <b>stops</b>\\ at C:/ Can't fix? {[~^|]} $5 #1"


@scenario("server_feedback", "twl", "dsi", R.card_twl, prep=real(), args=REAL,
          desc="Feedback typed with every kind of character arrives as it was typed, with the test results")
def _(s):
    s.boot().simple("firmware", "firmware")
    s.menu("feedback").until("Send Feedback").press("A").until("How is DS Medic?").press("DOWN").press("A")
    s.until("keyboard")
    R.kb_type(s, WORDS)
    R.kb_tap(s, R.KB_DONE)
    s.until("ask Add test results?").press("A").until("ask3 Send Feedback").shot("review").press("A")
    s.until("msg Thank you", 20000).shot("thanks").press("A").until("DS Medic")
    return s.exit()


def _check(c):
    c.exit_ok()
    rows = c.r.ctx["server"].sql("SELECT id, kind, rating, text, body FROM feedback")
    c.ok(len(rows) == 1, f"one message ({len(rows)})")
    if rows:
        f, doc = rows[0], json.loads(rows[0]["body"])
        c.ok(f["text"] == WORDS, f"the words as typed ({f['text']!r})")
        c.ok(f["kind"] == "problem" and f["rating"] == 4, f"kind and rating ({f['kind']}, {f['rating']})")
        c.ok([r["id"] for r in doc["results"] or []] == ["firmware"], "with the firmware check's result")
        c.ok(shown(c, "thanks", r"Feedback ID: (\S+)") == f["id"], f"the console shows its ID ({f['id']})")
        c.ok("TW1234567890" not in rows[0]["body"] and "secret" not in rows[0]["body"], "no serial number in it")
    check_wire(c, ["box"])


SCENARIOS[-1]["check"] = _check


# ---------------------------------------------------------------------------


def packed(name, blob):
    """A file inside an archive on GitHub: the archive, and where the file is in it."""
    z = zlib.compressobj(9, zlib.DEFLATED, -15)
    body = z.compress(blob) + z.flush()
    return b"PK" + b"\x03\x04" + b"." * 96 + body + b"." * 50, dict(entry=name, at=100, packed=len(body))


GM9I = R.nds_image("GODMODE9I", "GM9I", 0x00, 0x18000)
BOOTSTRAP = R.nds_image("NDSBOOTSTRAP", "NDSB", 0x02, 0x24000)
ZIP, INSIDE = packed("nds-bootstrap-release.nds", BOOTSTRAP)
GITHUB = "https://github.com/"


FILES = {"twl": "DSMedic_TWL.nds", "dspico": "DSMedic_DSpico.nds", "flashcart": "DSMedic_Flashcart.nds"}


def sums(blob):
    return dict(size=len(blob), sha1=hashlib.sha1(blob).hexdigest())


def test_tools():
    doc = json.load(open(os.path.join(CONTENT, "tools.json")))
    by = {t["id"]: t for t in doc["tools"]}
    by["godmode9i"].update(sums(GM9I))
    by["nds-bootstrap-release"].update(sums(BOOTSTRAP), **INSIDE)
    return doc


def test_updates(version="9.9.0"):
    text = f"[update]\nversion = {version}\ndate = 2027-01-15\nnotes = Faster checks on big cards\n"
    for ed, name in FILES.items():
        s = sums(R.update_files()[ed])
        text += f"[file]\nedition = {ed}\nfile = {version}/{name}\nsize = {s['size']}\nsha1 = {s['sha1']}\n"
    return text


def release(tools, version="9.9.0"):
    """What GitHub has: the pinned tools' downloads and DS Medic 9.9.0."""
    by = {t["id"]: t for t in tools["tools"]}
    out = {f"{GITHUB}{t['repo']}/releases/download/{t['tag']}/{t['asset']}": blob
           for t, blob in ((by["godmode9i"], GM9I), (by["nds-bootstrap-release"], ZIP))}
    for ed, name in FILES.items():
        out[f"{GITHUB}snakeyfr/DSMedic/releases/download/v{version}/{name}"] = R.update_files()[ed]
    return out


def counted(c):
    """The updates on a DS that the server's download counter has: {file: how many}."""
    rows = c.r.ctx["server"].sql("SELECT file, n FROM downloads WHERE place = 'console'")
    return {r["file"]: r["n"] for r in rows}


def told(c):
    """What install_log.txt says about updates of DS Medic, without the times."""
    lines = [ln.split("  ", 1)[1] for ln in R.install_log(c).splitlines()]
    return [ln[len("dsmedic "):] for ln in lines if ln.startswith("dsmedic ")]


@scenario("server_downloads", "twl", "dsi", R.card_twl, args=REAL,
          prep=real(files=release(test_tools()), tools=test_tools(), updates=test_updates(),
                    more=lambda ctx: put(ctx["card"], R.SELF_DSI, R.OLD_SELF)),
          desc="From the real server: a tool, one that its project packs in an archive, the fixes list and an "
               "update, each fetched from GitHub's place and installed. Tools without a file are not on the list")
def _(s):
    s.boot().menu("tools").until("ask Install Tools").press("A").until("Install Tools", 20000).shot("list")
    s.press("A").until("ask Install?").shot("bootstrap").press("A")
    s.until("msg Installed", 40000).press("A").until("Install Tools").press("DOWN").press("A")
    s.until("ask Install?").shot("gm9i").press("A").until("msg Installed", 40000).press("A")
    s.until("Install Tools").press("B")
    R.repair_from_menu(s)
    R.online_check(s, "online_detail", "Fixes list updated", "online_updated")
    s.until("repair list").press("B")
    R.check_update(s).until("ask3 Update available", 20000).shot("update").press("A")
    s.until("msg Updated", 40000).press("A")
    return s.exit()


def _check(c):
    c.exit_ok()
    c.ok(R.card_bytes(c, "_nds/nds-bootstrap-release.nds") == BOOTSTRAP, "nds-bootstrap, out of its archive")
    c.ok(R.card_bytes(c, "GodMode9i.nds") == GM9I, "GodMode9i")
    c.shot_text("list", r"nds-bootstrap \(release\)(?!.*(homebrew|Safe NAND)).*GodMode9i")
    c.ok(R.card_bytes(c, R.SELF_DSI) == R.update_files()["twl"], "DS Medic 9.9.0 took this copy's place")
    c.shot_text("update", r"DS Medic 9\.9\.0 is out")
    here = open(os.path.join(R.ROOT, "tools", "fixes.txt"), "rb").read()
    c.ok(R.card_bytes(c, "DSMedic/fixes.txt") == here, "the fixes list is tools/fixes.txt")
    check_wire(c, ["box", "/tools/nds-bootstrap-release-2.17.0.nds", "/tools/GodMode9i-3.10.0.nds", "box", "box",
                   "/update/9.9.0/DSMedic_TWL.nds", "box"])
    c.ok(counted(c) == {"9.9.0/DSMedic_TWL.nds": 1}, f"the download counter has one update on a DS ({counted(c)})")
    c.ok(told(c) == ["9.9.0 -> /_nds/DSMedic.nds: installed", "9.9.0 -> download counter: told"], f"the log: {told(c)}")


SCENARIOS[-1]["check"] = _check


# ---------------------------------------------------------------------------


def damaged(ctx):
    """prep: a file arrives damaged the first two times (DS Medic asks for it once more by itself)."""
    files = []

    def change(n, request, answer):
        if answer and request.startswith(b"GET /update/"):
            files.append(n)
            if len(files) <= 2:
                answer = flip(answer, len(answer) - 9)
        return request, answer
    ctx["wire"].change = change


@scenario("server_not_counted", "twl", "dsi", R.card_twl, args=REAL,
          prep=real(files=release(test_tools()), updates=test_updates(),
                    more=lambda ctx: (put(ctx["card"], R.SELF_DSI, R.OLD_SELF), damaged(ctx))),
          desc="What is no update on the download counter: looking for one, a download that arrived damaged twice, and "
               "one that was only saved in DSMedic/Downloads")
def _(s):
    s.boot()
    R.check_update(s).until("ask3 Update available", 20000).shot("update").press("B").until("DS Medic")
    R.check_update(s).until("ask3 Update available", 20000).press("A")
    s.until("msg Not updated", 40000).shot("damaged").press("A")
    R.check_update(s).until("ask3 Update available", 20000).press("Y").until("msg Saved", 40000).press("A")
    return s.exit()


def _check(c):
    c.exit_ok()
    c.shot_text("update", r"counts as one download")
    c.shot_text("damaged", r"SHA-1 differs")
    c.ok(R.card_bytes(c, R.SELF_DSI) == R.OLD_SELF, "the running copy is unchanged")
    file = "/update/9.9.0/DSMedic_TWL.nds"
    check_wire(c, ["box", "box", file, file, "box", file])
    c.ok(counted(c) == {}, f"no update counted ({counted(c)})")
    c.ok(len(told(c)) == 2 and told(c)[0].startswith("9.9.0 -> /_nds/DSMedic.nds: The download does not match") and
         told(c)[1] == "9.9.0 -> /DSMedic/Downloads/DSMedic_TWL.nds: installed", f"the log: {told(c)}")


SCENARIOS[-1]["check"] = _check


# ---------------------------------------------------------------------------


@scenario("server_counts_late", "pico", "dslite", R.card_pico, basic=True, args=REAL, args2=REAL,
          prep=real(files=release(test_tools(), R.VERSION), updates=test_updates(R.VERSION), more=lambda ctx: put(
              ctx["card"], "DSMedic/install_log.txt",
              f"2026-12-20 09:00:00  dsmedic {R.VERSION} -> /DSMedic.nds: The server did not answer\r\n"
              f"2026-12-20 09:05:00  dsmedic {R.VERSION} -> /DSMedic.nds: installed\r\n"
              "2026-12-20 09:09:00  godmode9i 3.10.0 -> /GodMode9i.nds: installed\r\n".encode())),
          desc="This version was installed by 1.3.0, which cannot say so yet: it says so itself, the first time it "
               "asks the server for something, and only once")
def _(s):
    s.boot()
    R.check_update(s).until("msg Up to date", 20000).press("A").until("DS Medic")
    R.check_update(s).until("msg Up to date", 20000).press("A")
    return s.exit()


def _second(s):  # and not after a restart either
    s.boot()
    R.check_update(s).until("msg Up to date", 20000).press("A")
    return s.exit()


SCENARIOS[-1]["script2"] = _second


def _check(c):
    c.exit_ok()
    check_wire(c, ["box", "box", "box", "box"])
    c.ok(counted(c) == {f"{R.VERSION}/DSMedic_DSpico.nds": 1}, f"one update on a DS counted ({counted(c)})")
    c.ok(told(c)[-1] == f"{R.VERSION} -> download counter: told" and len(told(c)) == 3, f"the log: {told(c)}")


SCENARIOS[-1]["check"] = _check


# ---------------------------------------------------------------------------


@scenario("server_get_dspico", "flash", "dsi", R.card_pico, basic=True, args=list(REAL) + R.DSPICO_DLDI + R.FLASH_AT,
          prep=real(files=release(test_tools(), R.VERSION), updates=test_updates(R.VERSION),
                    more=lambda ctx: put(ctx["card"], R.FLASH_SELF, R.OLD_SELF)),
          desc="The Flashcart build in DSi mode on a DSpico: the right build comes from the server and counts as one "
               "update, of that build")
def _(s):
    s.until("ask3 DSi mode detected").press("A").until("ask DSpico build", 20000).press("A")
    return s.until("ask DSpico build", 40000).shot("got").press("A").wait(200)


def _check(c):
    c.exit_ok()
    c.ok(R.card_bytes(c, "Apps/DSMedic_DSpico.nds") == R.update_files()["dspico"], "the DSpico build is on the card")
    check_wire(c, ["box", f"/update/{R.VERSION}/DSMedic_DSpico.nds", "box"])
    c.ok(counted(c) == {f"{R.VERSION}/DSMedic_DSpico.nds": 1}, f"one update of the DSpico build counted ({counted(c)})")
    c.ok(told(c) == [f"{R.VERSION} -> /Apps/DSMedic_DSpico.nds: installed", f"{R.VERSION} -> download counter: told"],
         f"the log: {told(c)}")


SCENARIOS[-1]["check"] = _check


# ---------------------------------------------------------------------------


def entries():
    doc = json.load(open(os.path.join(CONTENT, "tools.json")))
    return doc["tools"] + doc["links"]


def tools_off(ctx):
    """prep: the tools are switched off on the admin page when a console wants one that it was just offered."""
    def change(n, request, answer):
        if answer is None and request.startswith(b"GET /tools/"):
            ctx["server"].sql("INSERT OR REPLACE INTO meta VALUES ('on.tools', '0')")
        return request, answer
    ctx["wire"].change = change


@scenario("server_public_lists", "twl", "dsi", R.card_twl, settings=R.SETTINGS_NAND,
          prep=real(made_up=True, more=tools_off), args=REAL,
          desc="The lists as the public server has them: every tool and page can be read on the console, also those that "
               "change the NAND, which are only listed when the experimental NAND tools are on. A download "
               "that is refused says so and changes nothing, and there is no newer version")
def _(s):
    s.boot().menu("tools").until("ask Install Tools").press("A").until("Install Tools", 20000)
    for t in entries():
        s.shot("entry_" + t["id"].replace("-", "_")).press("DOWN")
    s.press("DOWN").press("DOWN").press("A").until("ask Install?").press("A")
    s.until("msg Not installed", 20000).shot("no_file").press("A").until("Install Tools").press("B")
    R.check_update(s).until("ask No update information", 20000).shot("no_update").press("B")
    return s.exit()


def _check(c):
    c.exit_ok()
    for t in entries():
        about = re.escape(" ".join(t["about"].split()[:6]))
        c.shot_text("entry_" + t["id"].replace("-", "_"), about)
    c.shot_text("no_file", r"The server cannot give it out right now\. Try again later\. Nothing on the card was changed")
    c.shot_text("no_update", r"The server has no update to offer")
    c.file("GodMode9i.nds", present=False)


SCENARIOS[-1]["check"] = _check


# ---------------------------------------------------------------------------


@scenario("server_enough", "twl", "dsi", R.card_twl, settings=SETTINGS_ON, prep=real(), args=REAL, args2=REAL,
          desc="The server's limits: after 20 reports from this console in a day it asks to stop, and what is "
               "switched off on its admin page is not taken; the console keeps the reports and says why")
def _(s):
    s.boot().simple("firmware", "firmware").upload_prompt("A").until("msg Diagnostics sent", 20000).press("A")
    return s.exit()


def _between(ctx):
    sv = ctx["server"]
    for i in range(19):
        sv.copy(f"DM-2222-{2222 + i}")
    sv.sql("INSERT INTO meta VALUES ('on.tools', '0'), ('on.feedback', '0')")


SCENARIOS[-1]["between"] = _between


def _second(s):
    s.boot().simple("clock", "clock").upload_prompt("A").until("msg Not sent", 20000).shot("enough").press("A")
    s.menu("tools").until("ask Install Tools").press("A").until("msg No tools list", 20000).shot("no_tools").press("A")
    return s.exit()


SCENARIOS[-1]["script2"] = _second


def _check(c):
    c.exit_ok()
    c.shot_text("enough", r"Enough reports from this console for today\. The report is saved on the card")
    c.shot_text("no_tools", r"The server offers no tools right now")
    c.ok(len(R.outbox_of(c)) == 1 and len(c.r.ctx["server"].reports()) == 20, "it waits on the card, not on the server")
    check_wire(c, ["box"] * 4)


SCENARIOS[-1]["check"] = _check


# ---------------------------------------------------------------------------


def flip(data, at):
    return data[:at] + bytes([data[at] ^ 1]) + data[at + 1:]


def tamper(ctx):
    """prep: somebody on the way changes the 1st answer, the 2nd request, and gives an old answer to the 4th."""
    def change(n, request, answer):
        if n == 1 and answer:
            answer = flip(answer, len(answer) - 3)
        if n == 2:
            request = flip(request, len(request) - 9)
        if n == 4 and answer:
            answer = ctx["wire"].seen[2][1]
        return request, answer
    ctx["wire"].change = change


@scenario("server_tampered", "twl", "dsi", R.card_twl, settings=SETTINGS_ON + "unlocked_features=off\r\n",
          prep=real(more=tamper), args=REAL,
          desc="Somebody on the way changes an answer, then a request, then plays back an old answer: DS Medic "
               "believes none of it, and the report that did arrive is not counted twice when it is sent again")
def _(s):
    s.boot().simple("firmware", "firmware").upload_prompt("A")
    s.until("msg Not sent", 20000).shot("answer_changed").press("A")
    s.simple("clock", "clock").upload_prompt("A")
    s.until("msg Not sent", 20000).shot("request_changed").press("A")
    s.simple("firmware", "firmware").upload_prompt("A")
    s.until("msg Not sent", 20000).shot("old_answer").press("A")
    s.simple("firmware", "firmware").upload_prompt("A").until("msg Diagnostics sent", 20000).shot("sent").press("A")
    return s.exit()


def _check(c):
    c.exit_ok()
    c.shot_text("answer_changed", r"The answer did not come from the DS Medic server, so it was not used")
    c.shot_text("request_changed", r"The server needs a newer DS Medic")
    c.shot_text("old_answer", r"The answer did not come from the DS Medic server, so it was not used")
    c.ok(not R.outbox_of(c), "in the end every report was sent")
    got = c.r.ctx["server"].reports()
    trig = sorted(d["upload"]["trigger"] for _, d in got)
    c.ok(trig == ["after-test:clock"] + ["after-test:firmware"] * 3, f"each is stored once ({trig})")


SCENARIOS[-1]["check"] = _check


# ---------------------------------------------------------------------------
# unlocked features: the list on the admin page decides what this console has


def taken_back(ctx):
    """prep: the admin takes the console off the list right before its 6th request; the answer to the 5th is changed
    on the way."""
    def change(n, request, answer):
        if n == 5 and answer:
            answer = flip(answer, len(answer) - 5)
        if n == 6 and answer is None:
            ctx["removed"] = ctx["server"].admin("tester-remove", who=R.SERIAL)
        return request, answer
    ctx["wire"].change = change


@scenario("server_testers", "twl", "dsi", R.card_twl, settings=None, prep=real(more=taken_back), args=REAL, args2=REAL,
          desc="The whole way: a console sends a report, whoever runs the server makes it a tester from that report "
               "and writes a message; at its next connection it has the features and shows the message. An answer "
               "that was changed on the way changes nothing. Off the list, and the features are gone")
def _(s):
    s.consent("A").until("DS Medic").simple("firmware", "firmware").upload_prompt("A")
    s.until("msg Diagnostics sent", 20000).press("A")
    R.check_now(s).until("msg Checked", 20000).shot("nothing").press("A").until("Unlocked features").press("B")
    s.until("Settings").press("B")
    return s.exit()


def _between(ctx):
    sv = ctx["server"]
    ctx["said"] = [sv.admin("tester-add", who=sv.reports()[0][0], name="Sam"),
                   sv.admin("feature", id="theme", to="off"),
                   sv.admin("news-save", title="Hello testers", text="Thank you.\nHave fun.", app="testers")]
    ctx["list"] = sv.sql("SELECT who, name FROM testers")


SCENARIOS[-1]["between"] = _between


def _second(s):
    R.check_now(s.boot()).until("msg Features unlocked", 20000).shot("come").press("A")
    s.until("msg Hello testers").shot("message").press("A").until("Unlocked features")
    s.press("A").until("msg Not checked", 20000).shot("changed").press("A").until("Unlocked features").shot("kept")
    s.press("A").until("msg Unlocked features", 20000).shot("gone").press("A").until("Unlocked features").shot("after")
    s.press("B").until("Settings").press("B")
    return s.exit()


SCENARIOS[-1]["script2"] = _second


def _check(c):
    c.exit_ok()
    ctx = c.r.ctx
    c.shot_text("nothing", r"Nothing is unlocked for this console at the moment", run=c.r.first)
    c.ok(ctx["list"] == [dict(who=R.SERIAL, name="Sam")], f"the list has the report's serial number ({ctx['list']})")
    c.ok(ctx["said"][0].startswith("Sam is a tester now. The console gets its features the next time it goes online."),
         f"the admin page says so ({ctx['said']})")
    c.shot_text("come", r"Test versions, .* Health History, .* File Check, ")
    c.shot_text("come", r"Tester colours", present=False)      # switched off for everybody
    c.shot_text("message", r"Thank you\. Have fun\.")
    c.shot_text("changed", r"The answer did not come from the DS Medic server, so it was not used")
    c.shot_text("kept", r"File Check")
    c.shot_text("gone", r"Not unlocked for this console any more: .*File Check")
    c.shot_text("after", r"Nothing at the moment")
    c.ok("is off the list" in (ctx.get("removed") or ""), f"taken off the list ({ctx.get('removed')})")
    c.ok(ctx["server"].sql("SELECT who FROM testers") == [] and ctx["server"].sql("SELECT code FROM codes") == [],
         "the server keeps nothing about it")
    check_wire(c, ["box"] * 6)


SCENARIOS[-1]["check"] = _check


# ---------------------------------------------------------------------------


def ds_medic(version, build, key):
    """A small file that says about itself what a DS Medic file does (as server/test/harness.mjs makes them)."""
    b = bytearray(b"\x11" * 0x6000)
    b[0x68:0x6C] = (0x5000).to_bytes(4, "little")  # the banner
    b[0x80:0x84] = len(b).to_bytes(4, "little")
    text = f"DSMedic/{version} (Nintendo DS)\0{key}\0".encode()
    b[0x4100:0x4100 + len(text)] = text
    b[0x5340:0x5440] = f"DS Medic\nSystem Diagnostic\n{build} build".encode("utf-16-le").ljust(0x100, b"\0")
    b[0x15E:0x160] = R.crc16(bytes(b[:0x15E])).to_bytes(2, "little")
    return bytes(b)


NEXT = "9.9.0.2"  # after 9.9.0, which everyone has


def pushed(ctx):
    """prep: two test versions' files are sent on the admin page and pushed to testers; this console is one."""
    put(ctx["card"], R.SELF_DSI, R.OLD_SELF)
    sv = ctx["server"]
    paths = {}
    for name, build in zip(FILES.values(), ("TWiLight Menu++", "DSpico", "Flashcart")):
        put(ctx["out"], "pushed/" + name, ds_medic(NEXT, build, ctx["key"]))
        paths[name] = os.path.join(ctx["out"], "pushed", name)
    ctx["said"] = [sv.upload("version", paths),
                   sv.admin("version", version=NEXT, to="testers", notes="A graph of the scores\nFaster checks"),
                   sv.admin("tester-add", who=R.SERIAL)]


@scenario("server_pushed_version", "twl", "dsi", R.card_twl, args=REAL, args2=REAL, settings=R.SETTINGS_ASKS,
          prep=real(files=release(test_tools()), updates=test_updates(), more=pushed),
          desc="A test version sent and pushed on the admin page: a tester's console is offered it and installs it. "
               "Taken back there, the same console is offered the version for everyone")
def _(s):
    s.boot()
    R.check_update(s).until("ask3 Test version available", 20000).shot("test").press("A")
    s.until("msg Updated", 40000).press("A").until("msg Features unlocked").press("A")
    return s.exit()


SCENARIOS[-1]["between"] = lambda ctx: ctx["said"].append(ctx["server"].admin("version-back", version=NEXT))


def _second(s):
    s.boot()
    R.check_update(s).until("ask3 Update available", 20000).shot("everyone").press("B")
    return s.exit()


SCENARIOS[-1]["script2"] = _second


def _check(c):
    c.exit_ok()
    ctx = c.r.ctx
    c.ok("all three builds" in (ctx["said"][0] or "") and "Testers are offered" in (ctx["said"][1] or "") and
         "is taken back" in (ctx["said"][3] or ""), f"the admin page: {ctx['said']}")
    c.shot_text("test", r"DS Medic 9\.9\.0\.2 is a test version, only for testers so far", run=c.r.first)
    c.shot_text("test", r"A graph of the scores .*Faster checks", run=c.r.first)
    c.shot_text("everyone", r"DS Medic 9\.9\.0 is out")
    c.ok(R.card_bytes(c, R.SELF_DSI) == ds_medic(NEXT, "TWiLight Menu++", ctx["key"]), "the test version is on the card")
    c.ok(f"{NEXT} -> test version: only for testers so far" in told(c), f"the log: {told(c)}")
    c.shot_text("test", r"counts as one download", run=c.r.first)
    c.ok(counted(c) == {f"{NEXT}/DSMedic_TWL.nds": 1}, f"it was really installed, so it counts ({counted(c)})")
    lines = [q.split(b"\r\n", 1)[0].decode() for q, _ in ctx["wire"].seen]
    c.ok(re.fullmatch(r"GET /update/9\.9\.0\.2/[0-9a-f]{16}/DSMedic_TWL\.nds HTTP/1\.1", lines[2]) is not None,
         f"its file has an address that only testers are told ({lines})")


SCENARIOS[-1]["check"] = _check


if __name__ == "__main__":
    if not os.path.isdir(os.path.join(R.ROOT, "server", "node_modules")):
        sys.exit("server/node_modules is missing: cd server && npm ci")
    sys.exit(R.main(__doc__, "DS Medic with its real server"))
