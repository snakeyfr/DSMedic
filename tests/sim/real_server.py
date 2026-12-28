"""Simulator and emulator tests: the server's real code (server/) in Cloudflare's runtime on this PC, the wire to it, and
what the internet has for it to fetch.

SPDX-License-Identifier: MIT
"""
import hashlib
import json
import os
import re
import socket
import subprocess
import threading
import zlib

from cards import nds_image, put
from config import ROOT
from pretend_server import update_files

CONTENT = os.path.join(ROOT, "server", "content")
REAL = ["--net-real", "--builtin-server", "http://127.0.0.1:{port}/", "--builtin-key", "{key}", "--builtin-sign-key",
        "{sign_key}"]


class Server:
    """server/ in Cloudflare's runtime on this PC. setup: what server/test/serve.mjs reads."""

    def __init__(self, out, setup):
        path, log = os.path.join(out, "setup.json"), os.path.join(out, "server.log")
        with open(path, "w") as f:
            json.dump(setup, f)
        with open(log, "wb") as err:
            self.p = subprocess.Popen(["node", os.path.join(ROOT, "server", "test", "serve.mjs"), path],
                                      stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=err)
        first = self.p.stdout.readline()
        if not first:
            raise RuntimeError("the server did not start: " + open(log, errors="replace").read()[-600:])
        said = json.loads(first)
        self.key, self.sign_key = said["key"], said["sign_key"]
        self.port = int(re.search(r":(\d+)/", said["base"]).group(1))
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
        rest = "at, serial, model, board, sysver, mode, flashcart, version, edition, fails, warns, problems, size, body"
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
        ctx["key"], ctx["sign_key"], ctx["port"] = ctx["server"].key, ctx["server"].sign_key, ctx["wire"].port

        def stop():
            ctx["wire"].stop()
            ctx["server"].stop()
        ctx["stop"] = stop
        if more:
            more(ctx)
    return prep


# what is on the internet in these tests


def packed(name, blob):
    """A file inside an archive on GitHub: the archive, and where the file is in it."""
    z = zlib.compressobj(9, zlib.DEFLATED, -15)
    body = z.compress(blob) + z.flush()
    return b"PK" + b"\x03\x04" + b"." * 96 + body + b"." * 50, dict(entry=name, at=100, packed=len(body))


GM9I = nds_image("GODMODE9I", "GM9I", 0x00, 0x18000)
BOOTSTRAP = nds_image("NDSBOOTSTRAP", "NDSB", 0x02, 0x24000)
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
        s = sums(update_files()[ed])
        text += f"[file]\nedition = {ed}\nfile = {version}/{name}\nsize = {s['size']}\nsha1 = {s['sha1']}\n"
    return text


def release(tools, version="9.9.0"):
    """What GitHub has: the pinned tools' downloads and DS Medic 9.9.0."""
    by = {t["id"]: t for t in tools["tools"]}
    out = {f"{GITHUB}{t['repo']}/releases/download/{t['tag']}/{t['asset']}": blob
           for t, blob in ((by["godmode9i"], GM9I), (by["nds-bootstrap-release"], ZIP))}
    tag = "v" + ".".join(version.split(".")[:3])  # without the build
    for ed, name in FILES.items():
        out[f"{GITHUB}snakeyfr/DSMedic/releases/download/{tag}/{name}"] = update_files()[ed]
    return out


# typed as feedback: every kind of character that a report could get wrong
WORDS = "It says \"42%\" & <b>stops</b>\\ at C:/ Can't fix? {[~^|]} $5 #1"
