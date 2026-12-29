#!/usr/bin/env python3
"""The real ROMs online: melonDS's Wi-Fi, DSWiFi and the DS Medic server.

    cd server && npm ci && cd ..
    python3 tests/emu/run_online.py HARNESS ROMDIR OUTDIR [--only a,b] [--jobs N] [--live]

Everything else tests the network code with a stand-in. Here the ROMs join
melonDS's access point and use their own TCP/IP. server/ answers, in
Cloudflare's runtime on this PC (server/test/serve.mjs), and Internet below
plays the few web sites that the Network Test asks. Nothing leaves this PC.

With --live the ROMs talk to the server that is built into them, the one that
is online, about everything but feedback. They delete what they sent. Behind a
proxy (HTTPS_PROXY) that needs one that lets port 80 through.

SPDX-License-Identifier: MIT
"""
import hashlib
import json
import os
import re
import socket
import struct
import sys
import threading
import urllib.parse

from emulator import ROOT, SERVER, another_server, card_dsi, check, main, scenario  # first: it knows where the others are
from cards import card_pico, card_r4, card_twl
from pretend_server import SERIAL, SETTINGS_ON, check_update, update_files
from real_server import CONTENT, WORDS, release, serve, test_tools, test_updates
from steps import KB_DONE, diag_settings, kb_tap, kb_type, online_check, repair_from_menu

LIVE = "--live" in sys.argv
if LIVE:
    sys.argv.remove("--live")
TWL = ("DSMedic_TWL.nds", card_twl)
PICO = ("DSMedic_DSpico.nds", card_pico)
FLASH = ("DSMedic_Flashcart.nds", card_r4)


def to_live(host):
    """A connection to port 80 of a host on the internet, through the proxy if there is one."""
    proxy = urllib.parse.urlsplit(os.environ.get("HTTPS_PROXY") or os.environ.get("https_proxy") or "")
    if not proxy.hostname:
        return socket.create_connection((host, 80), 20)
    s = socket.create_connection((proxy.hostname, proxy.port or 80), 20)
    s.sendall(f"CONNECT {host}:80 HTTP/1.1\r\nHost: {host}:80\r\n\r\n".encode())
    head = b""
    while b"\r\n\r\n" not in head:
        more = s.recv(1)
        if not more:
            break
        head += more
    if b" 200 " not in head.split(b"\r\n")[0]:
        raise OSError(f"the proxy refused {host}:80 ({head[:60]!r})")
    return s


class Internet:
    """What the DS finds online. Requests for the DS Medic server go to server(), a connection to it. The others
    get what those web sites say. seen: every (request, answer). trouble: what happens instead to the first
    requests for the server, one after the other: trouble(net, conn, request), or None where nothing goes wrong."""

    def __init__(self, host, server, trouble=()):
        self.host, self.server = host, server
        self.trouble = list(trouble)
        self.seen = []
        self.listen = socket.create_server(("127.0.0.1", 0))
        self.port = self.listen.getsockname()[1]
        threading.Thread(target=self.run, daemon=True).start()

    def run(self):
        while True:
            try:
                conn, _ = self.listen.accept()
            except OSError:
                return  # stopped
            threading.Thread(target=self.one, args=(conn,), daemon=True).start()

    def one(self, conn):
        with conn:
            conn.settimeout(20)
            try:
                self.talk(conn)
            except OSError:
                pass  # the DS closed the connection

    def talk(self, conn):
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
        host = re.search(rb"\r\nHost: ([^\r\n]*)", data).group(1).decode()
        entry = [data, b""]
        self.seen.append(entry)
        if host != self.host:
            entry[1] = self.site(host)
            conn.sendall(entry[1])
            return
        how = self.trouble.pop(0) if self.trouble else None
        if how:
            how(self, conn, data)
            return
        for more in self.ask(data):
            entry[1] += more
            conn.sendall(more)

    def ask(self, request):
        """The server's answer, piece by piece."""
        with self.server() as up:
            up.settimeout(20)
            up.sendall(request)
            while True:
                more = up.recv(65536)
                if not more:
                    return
                yield more

    def site(self, host):
        body = {"example.com": b"<title>Example Domain</title>", "detectportal.firefox.com": b"success\n"}.get(
            host, b"\0" * 5000000)
        return (b"HTTP/1.1 200 OK\r\nDate: Sun, 20 Dec 2026 12:00:30 GMT\r\nContent-Length: %d\r\n"
                b"Connection: close\r\n\r\n" % len(body)) + body

    def stop(self):
        if self.listen.fileno() >= 0:
            self.listen.shutdown(socket.SHUT_RDWR)  # close() alone lets a waiting accept() take one more
            self.listen.close()


def cut_off(net, conn, request):
    """The connection breaks right after the request."""
    conn.setsockopt(socket.SOL_SOCKET, socket.SO_LINGER, struct.pack("ii", 1, 0))


def silence(net, conn, request):
    """Nobody answers, until the DS gives up."""
    conn.settimeout(60)
    conn.recv(1)


def blocked(net, conn, request):
    """A filter answers in the server's place, with a page of its own in chunks."""
    page = b"<!DOCTYPE html><title>Just a moment...</title>" + b"." * 6000
    conn.sendall(b"HTTP/1.1 403 Forbidden\r\nTransfer-Encoding: chunked\r\nConnection: close\r\n\r\n"
                 b"%x\r\n%s\r\n0\r\n\r\n" % (len(page), page))


def half(net, conn, request):
    """The server gets the request, but half of its answer is lost."""
    answer = b"".join(net.ask(request))
    conn.sendall(answer[:-20])


def online(trouble=(), home=False, **server):
    """prep: the internet with the DS Medic server in it (server: what serve takes). On this PC the server has
    keys of its own, so the ROM gets them in place of the real ones. home: behind a router like many at home, with IPv6,
    and slower to give the DS an address than the DS is to ask for something."""
    def prep(ctx):
        if LIVE:
            host = urllib.parse.urlsplit(SERVER.split()[0]).hostname
            net = Internet(host, lambda: to_live(host))
            ctx["stop"] = net.stop
        else:
            srv = ctx["server"] = serve(ctx["out"], **server)
            net = Internet("dsmedic.test", lambda: socket.create_connection(("127.0.0.1", srv.port), 20), trouble)

            def stop():
                net.stop()
                srv.stop()
            ctx["stop"] = stop
            another_server(ctx, "http://dsmedic.test/", srv.key, srv.sign_key)
        ctx["net"] = net
        ctx["args"] = ["--net6" if home else "--net", str(net.port)]
    return prep


def check_online(c, want, bad=(), end="powered off"):
    """It ended well, and asked the server for this in this order ("box" or a path). Whatever goes to it in a box
    cannot be read on the way. bad: the numbers of the requests that got no real answer (the first is 0)."""
    c.exit_ok(end)
    c.no_emulator_errors()
    c.ok("IPv6 from the DS" not in c.r.log, "IPv6 stays off")
    net = c.r.ctx["net"]
    seen = [(q, a) for q, a in net.seen if b"\r\nHost: " + net.host.encode() + b"\r\n" in q]
    lines = [q.split(b"\r\n", 1)[0].decode() for q, _ in seen]
    asked = ["POST /box HTTP/1.1" if w == "box" else f"GET {w} HTTP/1.1" for w in want]
    c.ok(lines == asked, f"requests {lines} == {asked}")
    for i, (q, a) in enumerate(seen):
        if i in bad:
            continue
        c.ok(a.startswith(b"HTTP/1.1 200 "), f"the server took it ({a[:40]!r})")
        if q.startswith(b"POST /box "):
            body, back = q.split(b"\r\n\r\n", 1)[1], a.split(b"\r\n\r\n", 1)[-1]
            words = [b"schema", b"dsmedic", b"upload", b"feedback", b"forget", b"get ", b"Nintendo", b"\"ok\"", b"[fix"]
            c.ok(body[:4] == b"DSM1" and not [w for w in words if w in body or w in back], "nobody else can read it")


# ---------------------------------------------------------------------------

if not LIVE:
    @scenario("online_network", *PICO, prep=online(),
              desc="Network Test: joins the access point, gets an address, and finds the whole internet there")
    def _(s):
        s.boot().network()
        s.full_report()
        s.exit()

    @check
    def _(c):
        check_online(c, [])
        c.reached("ask Network Test", "network", "msg Report saved", "ask Exit")
        c.report_saved()
        c.section("Network", "PASS")
        c.number(r"Connected to access point in (\d+) ms", 1, 30000)
        for line in (r"DNS lookup \.+ example\.com in \d+ ms", r"HTTP test \.+ example\.com: 200 in \d+ ms",
                     r"Internet: FULL", r"Login page \.+ none"):
            c.text(line)
        c.number(r"Download \.+ (\d+) KB/s", 20, 2000)
        c.privacy()


# ---------------------------------------------------------------------------

def reports(name, build):
    @scenario(name, *build, settings=None, prep=online(),
              desc="First start, a test and a full report, both sent, then Delete my data")
    def _(s):
        s.until("msg Basic Health Check").press("A").consent("A").until("DS Medic")
        s.simple("firmware", "firmware").upload_prompt("A").until("msg Diagnostics sent", 20000).shot("sent_test")
        s.press("A").menu("report").until("ask Generate Full Report").press("B").until("msg Report saved", 400000)
        s.press("A").until("results").press("B").send_now()  # DS Medic asks by itself only once per start
        s.until("msg Diagnostics sent", 20000).shot("sent_full").press("A")
        diag_settings(s, 4).until("ask Delete my data").press("A").until("msg Deleted", 20000).shot("deleted")
        s.press("A").until("Diagnostics").press("B").until("Settings").press("B")
        s.exit()

    @check
    def _(c):
        # each report, then: is anything unlocked? After the first one also: is there a newer version?
        check_online(c, ["box"] * 3 + ["box"] * 2 + ["box"])
        full = max((len(q) for q, _ in c.r.ctx["net"].seen), default=0)
        c.ok(full > 3000, f"the full report went out whole ({full} bytes)")
        if not LIVE:
            c.ok(c.r.ctx["server"].reports() == [], "the server deleted both reports")


reports("online_reports_twl", TWL)
reports("online_reports_pico", PICO)
reports("online_reports_flash", FLASH)


# ---------------------------------------------------------------------------

TOOLS = test_tools()
UPDATES = test_updates()

if not LIVE:
    def tester(ctx):
        """prep: whoever runs the server has this DSi on the list of testers, by its serial number."""
        online(files=release(TOOLS), tools=TOOLS, updates=UPDATES)(ctx)
        ctx["said"] = ctx["server"].admin("tester-add", who=SERIAL, name="Sam")

    @scenario("online_dsi", "DSMedic_TWL.nds", card_dsi, dsi="dsinand.img", settings=None, prep=tester,
              desc="A DSi in DSi mode with the DSi's own Wi-Fi chip: first start, a report. The server knows its serial "
                   "number, so features are unlocked. Then the Network Test and the update")
    def _(s):
        s.consent("A").until("DS Medic").simple("firmware", "firmware").upload_prompt("A")
        s.until("msg Diagnostics sent", 20000).shot("sent").press("A")
        s.until("msg Features unlocked", 20000).shot("unlocked").press("A")
        s.until("ask3 Update available", 20000).shot("update_along").press("B").network()
        check_update(s).until("ask3 Update available", 20000).press("A")
        s.until("msg Updated", 60000).shot("updated").press("A")
        s.exit()

    @check
    def _(c):
        # the report, "is anything unlocked?", "is there a newer version?", then both questions again for Updates
        check_online(c, ["box"] * 5 + ["/update/9.9.0/DSMedic_TWL.nds"], end="console restarted")
        c.nand_unchanged()
        got = c.r.ctx["server"].reports()
        c.ok(len(got) == 1 and got[0][1]["device"]["serial"] == SERIAL, "the report arrived, with the serial number")
        kept = [on_card(c, "DSMedic/" + x).decode() for x in os.listdir(os.path.join(c.r.sd, "DSMedic")) if x.startswith("unlocked")]
        c.ok(len(kept) == 1 and "feature = files\n" in kept[0] and "\nsign = " in kept[0], f"what is unlocked is on the card, signed ({kept})")
        c.ok(SERIAL not in (c.r.settings or "") + "".join(kept), "the serial number is not written to the card")
        c.ok(on_card(c, TWL[0]) == update_files()["twl"], "DS Medic 9.9.0 took this copy's place")
        rows = c.r.ctx["server"].sql("SELECT * FROM downloads WHERE place = 'console'")
        c.ok(rows == [], f"the download counter has no update on a DS from an emulator ({rows})")


def on_card(c, rel):
    p = os.path.join(c.r.sd, rel)
    return open(p, "rb").read() if os.path.exists(p) else b""


def is_itself(c, rel, name):
    """This file on the card is the ROM that runs. The emulator puts it there with its card driver (DLDI) in it, as
    a loader does, and filled up with zeros."""
    rom, blob = open(os.path.join(c.r.ctx["roms"], name), "rb").read(), on_card(c, rel)
    at = rom.index(b"\xed\xa5\x8d\xbf Chishm\0")
    end = at + (1 << rom[at + 0x0F])
    return blob[:at] == rom[:at] and blob[end:len(rom)] == rom[end:] and not any(blob[len(rom):])


@scenario("online_downloads", *TWL, prep=online(files=release(TOOLS), tools=TOOLS, updates=UPDATES),
          desc="Two tools, the fixes list and the update, one after the other" if not LIVE else
               "Two tools, the fixes list, and that there is no newer version")
def _(s):
    s.boot().menu("tools").until("ask Install Tools").press("A").until("Install Tools", 20000).shot("list")
    s.press("A").until("ask Install?").press("A").until("msg Installed", 60000).shot("bootstrap").press("A")
    s.until("Install Tools").press("DOWN")
    if LIVE:  # here only these two have a file, and a tool without one is not on the list
        s.press("DOWN")
    s.press("A").until("ask Install?").press("A")
    s.until("msg Installed", 60000).shot("gm9i").press("A").until("Install Tools").press("B")
    if not LIVE:
        s.until("ask3 Update available").shot("update_along").press("B")
    repair_from_menu(s)
    online_check(s, "fixes", "Fixes list updated", "fixes_updated")
    check_update(s)
    if LIVE:
        s.until("msg Up to date", 20000).shot("up_to_date").press("A")
    else:
        s.until("ask3 Update available", 20000).shot("update").press("A")
        s.until("msg Updated", 60000).shot("updated").press("A")
    s.exit()


@check
def _(c):
    # the list of tools, "is there a newer version?", the tools, the fixes and Updates
    check_online(c, ["box"] * 2 + ["/tools/nds-bootstrap-release-2.17.0.nds", "/tools/GodMode9i-3.10.0.nds"] +
                 ["box"] * 2 +
                 ([] if LIVE else ["/update/9.9.0/DSMedic_TWL.nds"]))  # and no "box" after it: an emulator is no DS
    listed = json.load(open(os.path.join(CONTENT, "tools.json"))) if LIVE else TOOLS
    by = {t["id"]: t for t in listed["tools"]}
    for tool in ("nds-bootstrap-release", "godmode9i"):
        t = by[tool]
        blob = on_card(c, t["install"].lstrip("/"))
        c.ok(len(blob) == t["size"] and hashlib.sha1(blob).hexdigest() == t["sha1"],
             f"{t['name']} is on the card, whole ({len(blob)} bytes)")
    c.ok(on_card(c, "DSMedic/fixes.txt") == open(os.path.join(ROOT, "tools", "fixes.txt"), "rb").read(),
         "the fixes list is tools/fixes.txt")
    if LIVE:
        c.ok(is_itself(c, TWL[0], TWL[0]), "this copy of DS Medic stays as it is")
    else:
        c.ok(on_card(c, TWL[0]) == update_files()["twl"], "DS Medic 9.9.0 took this copy's place")
        c.ok(is_itself(c, TWL[0] + ".bak", TWL[0]), "the old copy is kept")
        rows = c.r.ctx["server"].sql("SELECT * FROM downloads WHERE place = 'console'")
        c.ok(rows == [], f"the download counter has no update on a DS from an emulator ({rows})")


# ---------------------------------------------------------------------------

if not LIVE:
    @scenario("online_feedback", *FLASH, prep=online(files=release(TOOLS), updates=UPDATES),
              desc="Feedback typed on the touch screen arrives as it was typed; then the Flashcart build's update")
    def _(s):
        s.boot().simple("firmware", "firmware")
        s.menu("feedback").until("Send Feedback").press("A").until("How is DS Medic?").press("DOWN").press("A")
        s.until("keyboard")
        kb_type(s, WORDS)
        kb_tap(s, KB_DONE)
        s.until("ask Add test results?").press("A").until("ask3 Send Feedback").shot("review").press("A")
        s.until("msg Thank you", 20000).shot("thanks").press("A")
        s.until("ask3 Update available", 20000).press("B")
        check_update(s).until("ask3 Update available", 20000).press("A")
        s.until("msg Updated", 60000).shot("updated").press("A")
        s.exit()

    @check
    def _(c):
        check_online(c, ["box"] * 3 + ["/update/9.9.0/DSMedic_Flashcart.nds"])
        rows = c.r.ctx["server"].sql("SELECT kind, rating, text, body FROM feedback")
        c.ok(len(rows) == 1 and rows[0]["text"] == WORDS, f"the words as typed ({[r['text'] for r in rows]})")
        if rows:
            c.ok((rows[0]["kind"], rows[0]["rating"]) == ("problem", 4), "kind and rating")
            c.ok([r["id"] for r in json.loads(rows[0]["body"])["results"]] == ["firmware"], "with the test's result")
        c.ok(on_card(c, FLASH[0]) == update_files()["flashcart"], "DS Medic 9.9.0 took this copy's place")
        c.ok(is_itself(c, FLASH[0] + ".bak", FLASH[0]), "the old copy is kept")

    # -----------------------------------------------------------------------

    TROUBLE = [cut_off, silence, blocked, half]

    @scenario("online_trouble", *FLASH, settings=SETTINGS_ON, prep=online(TROUBLE),
              desc="The connection breaks, nobody answers, a filter blocks it, half an answer is lost: each time "
                   "the report waits on the card. Then all of them arrive, each once")
    def _(s):
        s.boot().simple("firmware", "firmware").upload_prompt("A")
        for how in TROUBLE:
            s.until("msg Not sent", 40000).shot(how.__name__).press("A")
            s.simple("firmware", "firmware").send_now()
        s.until("msg Diagnostics sent", 40000).shot("sent").press("A").exit()

    @check
    def _(c):
        n = len(TROUBLE)
        # the last two: is anything unlocked, and is there a newer version?
        check_online(c, ["box"] * (n + n + 3), bad=range(n))
        why = re.findall(r"not sent: (.*)", on_card(c, "DSMedic/diag_log.txt").decode().replace("\r", ""))
        c.ok(why == ["The DS Medic server did not answer"] * 2 +
             ["This Wi-Fi was blocked on the way to the server. Try another Wi-Fi, or try again later",
              "The connection was cut off"], f"it says why each time ({why})")
        got = [d["upload"]["seq"] for _, d in c.r.ctx["server"].reports()]
        c.ok(got == list(range(1, n + 2)), f"every report arrived once, in order ({got})")
        left = os.path.join(c.r.sd, "DSMedic", "outbox")
        c.ok(not os.path.isdir(left) or not os.listdir(left), "nothing waits on the card any more")

    # -----------------------------------------------------------------------

    def server_down(ctx):
        """prep: the server's address leads to a computer where nothing listens."""
        online()(ctx)
        ctx["net"].stop()

    @scenario("online_down", *TWL, settings=SETTINGS_ON, prep=server_down,
              desc="The server's computer is there, but not the server: DS Medic says so and the report waits")
    def _(s):
        s.boot().simple("firmware", "firmware").upload_prompt("A").until("msg Not sent", 40000).shot("down").press("A")
        s.exit()

    @check
    def _(c):
        check_online(c, [])
        c.ok(os.listdir(os.path.join(c.r.sd, "DSMedic", "outbox")) != [], "the report waits on the card")
        c.ok("not sent: The DS Medic server could not be reached" in on_card(c, "DSMedic/diag_log.txt").decode(),
             "it says why")

    # -----------------------------------------------------------------------

    @scenario("online_again", *TWL, prep=online([cut_off, silence, None, half], files=release(TOOLS),
                                                tools=TOOLS, updates=UPDATES),
              desc="Check for Updates: the connection breaks, then nobody answers, then half of the download is lost. "
                   "Each time it is tried again, and the update is installed")
    def _(s):
        s.boot()
        check_update(s).until("ask3 Update available", 40000).press("A")
        s.until("msg Updated", 60000).shot("updated").press("A")
        s.exit()

    @check
    def _(c):
        update = "/update/9.9.0/DSMedic_TWL.nds"
        check_online(c, ["box"] * 3 + [update] * 2, bad=(0, 1, 3))
        c.ok(on_card(c, TWL[0]) == update_files()["twl"], "DS Medic 9.9.0 took this copy's place")
        c.ok(is_itself(c, TWL[0] + ".bak", TWL[0]), "the old copy is kept")

    # -----------------------------------------------------------------------
    # DSWiFi keeps its IPv6 address from one connection to the next, and calls itself connected as soon as it has
    # one. In 1.3.0 and 1.3.1 everything but the first online action of a run failed there.

    @scenario("online_home_twl", *TWL, prep=online(home=True, files=release(TOOLS), tools=TOOLS, updates=UPDATES),
              desc="At home, with IPv6 and a slow router: Check for Updates, Update, checked once more, and a tool")
    def _(s):
        s.boot()
        check_update(s).until("ask3 Update available", 20000).press("A")
        s.until("msg Updated", 60000).shot("updated").press("A")
        check_update(s).until("ask3 Update available", 20000).press("B")
        s.menu("tools").until("ask Install Tools").press("A").until("Install Tools", 20000).shot("list")
        s.press("DOWN").press("A").until("ask Install?").press("A").until("msg Installed", 60000).press("A")
        s.until("Install Tools").press("B")
        s.exit()

    @check
    def _(c):
        check_online(c, ["box", "/update/9.9.0/DSMedic_TWL.nds", "box", "box", "/tools/GodMode9i-3.10.0.nds"])
        c.ok(on_card(c, TWL[0]) == update_files()["twl"], "DS Medic 9.9.0 took this copy's place")

    @scenario("online_home_pico", *PICO, settings=SETTINGS_ON,
              prep=online(home=True, files=release(TOOLS), updates=UPDATES),
              desc="At home, with IPv6 and a slow router: a report, the Network Test, another report, and the update")
    def _(s):
        s.boot().simple("firmware", "firmware").upload_prompt("A").until("msg Diagnostics sent", 20000).press("A")
        s.until("ask3 Update available", 20000).press("B")
        s.network().send_now().until("msg Diagnostics sent", 20000).press("A")
        check_update(s).until("ask3 Update available", 20000).press("A")
        s.until("msg Updated", 60000).shot("updated").press("A")
        s.exit()

    @check
    def _(c):
        check_online(c, ["box"] * 3 + ["box"] * 2 + ["box"] * 2 + ["/update/9.9.0/DSMedic_DSpico.nds"])
        net = [r for _, d in c.r.ctx["server"].reports() for r in d["results"] if r["id"] in ("net", "network")]
        text = json.dumps(net)
        c.ok("Internet: FULL" in text and "No IP address" not in text, "the Network Test found the whole internet")
        c.ok(on_card(c, PICO[0]) == update_files()["dspico"], "DS Medic 9.9.0 took this copy's place")


if __name__ == "__main__":
    sys.exit(main(__doc__))
