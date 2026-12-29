"""The DS Medic server that is built into the app: everything goes to it encrypted, and only its own answers count.

SPDX-License-Identifier: MIT
"""
import json
import os
import re

from cards import card_pico, card_pico_broken, card_r4, card_twl, put
from config import VERSION
from harness import check, scenario, second_start
from images import nand_backup
from pictures import decode_qr
from pretend_server import (BUILTIN, OLD_ID, SELF_DSI, SERVER_KEY, SETTINGS_120, SETTINGS_ON, TOOLS_ARGS,
                            check_payload, check_update, device_id_of, no_private, outbox_of, sealed, server_file, tools_server,
                            update_files, update_server, uploads)
from steps import (FIXES_ONLINE, KB_DONE, SETTINGS_NAND, card_bytes, diag_settings, install_log, kb_tap, kb_type,
                   online_check, repair_from_menu, settings_of)


def report_of(c, req, what, **facts):
    op, body = req
    c.ok(op == "upload", f"{what}: an upload ({op})")
    j = check_payload(c, body, what, **facts)
    return j if isinstance(j, dict) else {}


@scenario("twl_server_first_start", "twl", "dsi", card_twl, settings=None, args=BUILTIN + ["--server-deleted", "2"],
          desc="First start with the built-in server: the question says where reports go; two reports are sent "
               "encrypted; Settings > Diagnostics shows where the data goes, what a report holds, and deletes "
               "this console's data on the server and on the card")
def _(s):
    s.consent("A").until("DS Medic")
    s.simple("firmware", "firmware").upload_prompt("A", "upload_prompt")
    s.until("msg Diagnostics sent", 20000).shot("sent").press("A")
    s.diag_button().until("ask Send Diagnostics").shot("send_confirm").press("A")
    s.until("msg Diagnostics sent", 20000).press("A")
    diag_settings(s, 2).until("msg Where your data goes").shot("where").press("A")
    s.until("Diagnostics").press("DOWN").shot("menu").press("A").until("data").press("RIGHT").shot("view_data").press("B")
    s.until("Diagnostics").press("DOWN").press("A").until("ask Delete my data").shot("delete_ask").press("A")
    s.until("msg Deleted", 20000).shot("deleted").press("A")
    s.until("Diagnostics").press("B").until("Settings").press("B")
    return s.exit()


@check
def _(c):
    c.exit_ok()
    c.shot_text("consent", r"This app will collect basic diagnostic data to help improve our app")
    c.shot_text("consent", r"It is never shared or used against you\.")
    c.shot_text("consent", r"Nothing is sent until you say so\. It goes encrypted to the DS Medic server, which "
                           r"deletes it after 180 days\.")
    c.shot_text("consent", r"Online, it also looks for features unlocked for this console\. See Settings\.")
    c.shot_text("consent", r"Model, system version, serial number")
    c.shot_text("consent", r"Encrypted\. Deleted after 180 days")
    c.shot_text("send_confirm", r"go encrypted to the DS Medic server over your saved Wi-Fi")
    c.shot_text("where", r"Reports you send go encrypted to the DS Medic server and are deleted after 180 days")
    c.shot_text("where", r"Its address: dsmedic\.example")
    c.shot_text("where", r"Reports sent: 2, waiting here: 0")
    c.shot_text("menu", r"Diagnostics ON Ask after tests ON Where your data goes.*View data.*Delete my data")
    c.shot_text("view_data", r"TW1234567890")
    c.shot_text("delete_ask", r"every report this console sent to the server")
    c.shot_text("deleted", r"Deleted: 2 reports on the server, and what was on this card")
    req = sealed(c, want=["upload", "get update.txt", "upload", "forget"])
    del req[1:2]  # once after each start it looks for a newer version, too
    ids = set()
    for i, r in enumerate(req[:2]):
        j = report_of(c, r, f"report {i + 1}", serial="TW1234567890", sysver="1.4.5U",
                      trigger="menu" if i else "after-test:firmware")
        ids.add((j.get("device") or {}).get("id"))
    token = req[2][1].decode() if len(req) > 2 else ""
    c.ok(re.fullmatch(r"[0-9a-f]{64}", token) is not None, "the request to delete holds the token only")
    if re.fullmatch(r"[0-9a-f]{64}", token):
        c.ok(ids == {device_id_of(token)}, f"both reports have the device ID that belongs to it ({ids})")
        c.ok(not any(token in b.decode(errors="replace") for _, b in req[:2]), "no report holds the token")
    st = settings_of(c)
    c.ok("diagnostics=on" in st and "told_server=yes" in st, "settings.ini: diagnostics on, told where reports go")
    c.ok("uploads=0" in st, "settings.ini: no reports sent any more")
    c.ok(token[:16] not in st if token else False, "the token is not on the card")
    c.ok(not outbox_of(c), "no report waits on the card")
    c.file("DSMedic/diagnostics_last.json", present=False)
    c.card_text("DSMedic/diag_log.txt", r"deleted 2 reports on the server and 0 waiting on the card")


def waiting_reports(profile, n):
    """prep: n reports that DS Medic 1.2.0 left waiting on the card, as it had no server."""
    def prep(ctx):
        for i in range(1, n + 1):
            doc = {"schema": "dsmedic-diag/1", "app": {"name": "DS Medic", "version": "1.2.0", "edition": "TWiLight"},
                   "upload": {"trigger": f"after-test:old{i}", "sequence": i},
                   "device": {"id": OLD_ID[profile], "serial": None, "model": "Nintendo DSi", "mode": "DSi"},
                   "results": []}
            put(ctx["card"], f"DSMedic/outbox/report_{i:05d}.json", json.dumps(doc).encode())
    return prep


@scenario("twl_server_after_update", "twl", "dsi", card_twl, settings=SETTINGS_120, args=BUILTIN, args2=BUILTIN,
          prep=waiting_reports("dsi", 2),
          desc="Updated from 1.2.0, which had no server, with two reports waiting: DS Medic says once where they "
               "go now; they are sent with the next one, all under the new device ID; the next start does not ask")
def _(s):
    s.until("ask3 Diagnostics").shot("notice").press("A")
    s.news(shots=False)
    s.simple("firmware", "firmware").upload_prompt("A")
    s.until("msg Diagnostics sent", 20000).shot("sent_all").press("A")
    return s.exit()


@second_start
def _(s):
    s.boot()
    return s.exit()


@check
def _(c):
    c.exit_ok()
    first = c.r.first
    c.shot_text("notice", r"DS Medic has its own server now\. Reports you choose to send go to it encrypted, and are "
                          r"deleted after 180 days", run=first)
    c.shot_text("notice", r"2 reports are waiting on this card\. Send them with your next one\?", run=first)
    c.shot_text("notice", r"Yes, with the next one A No, delete them Y Turn diagnostics off B", run=first)
    c.shot_text("sent_all", r"3 reports were sent \(2 had been waiting\)", run=first)
    req = sealed(c, run=first, want=["upload", "get update.txt", "upload", "upload"])
    docs = [json.loads(b) for op, b in req if op == "upload"]
    c.ok([(d.get("upload") or {}).get("trigger") for d in docs] == ["after-test:old1", "after-test:old2",
                                                                    "after-test:firmware"], "the oldest first")
    ids = {(d.get("device") or {}).get("id") for d in docs}
    c.ok(len(ids) == 1 and OLD_ID["dsi"] not in ids, f"all with the new device ID ({ids}, 1.2.0's was {OLD_ID['dsi']})")
    c.ok(not outbox_of(c), "no report waits on the card")
    c.ok("told_server=yes" in settings_of(c) and "uploads=3" in settings_of(c), "settings.ini: told once, 3 sent")
    c.ok(not uploads(c.r.dir), "the second start sent nothing")


@scenario("pico_server_after_update_delete", "pico", "dslite", card_pico, basic=True, settings=SETTINGS_120,
          args=BUILTIN, args2=BUILTIN, prep=waiting_reports("dslite", 1),
          desc="The same on a DS Lite with one report waiting: \"No, delete it\"; diagnostics stay on")
def _(s):
    s.until("ask3 Diagnostics").shot("notice").press("Y")
    s.news(shots=False).until("DS Medic")
    return s.exit()


@second_start
def _(s):
    s.boot().simple("firmware", "firmware").upload_prompt("B")
    return s.exit()


@check
def _(c):
    c.exit_ok()
    c.shot_text("notice", r"1 report is waiting on this card\. Send it with your next one\?", run=c.r.first)
    c.ok(not outbox_of(c), "the waiting report was deleted")
    st = settings_of(c)
    c.ok("diagnostics=on" in st and "told_server=yes" in st, "settings.ini: diagnostics on, told where reports go")
    c.ok(not uploads(c.r.first.dir) and not uploads(c.r.dir), "nothing was sent")


@scenario("twl_server_after_update_optout", "twl", "dsi", card_twl, settings=SETTINGS_120, args=BUILTIN,
          desc="The same with nothing waiting: Opt out")
def _(s):
    s.until("ask Diagnostics").shot("notice").press("B")
    s.news(shots=False)
    s.simple("firmware", "firmware")  # no "Upload info?"
    return s.exit()


@check
def _(c):
    c.exit_ok()
    c.shot_text("notice", r"DS Medic has its own server now")
    c.shot_text("notice", r"As before, nothing is sent until you say so")
    st = settings_of(c)
    c.ok("diagnostics=off" in st and "told_server=yes" in st, "settings.ini: opted out")
    c.ok(not uploads(c.r.dir), "nothing was sent")


@scenario("twl_server_refuses", "twl", "dsi", card_twl, settings=SETTINGS_ON,
          args=BUILTIN + ["--server-status", "400", "--server-says", "The report is not complete."],
          args2=BUILTIN + ["--server-status", "503", "--server-says",
                           "The server has had enough for today. Try again tomorrow."],
          desc="The server refuses a report for good: it is deleted from the card and the user is told why. "
               "Another day it takes no more reports: that one waits on the card")
def _(s):
    s.boot().simple("firmware", "firmware").upload_prompt("A")
    s.until("msg Not sent", 20000).shot("refused").press("A")
    return s.exit()


@second_start
def _(s):
    s.boot().simple("clock", "clock").upload_prompt("A")
    s.until("msg Not sent", 20000).shot("enough").press("A")
    return s.exit()


@check
def _(c):
    c.exit_ok()
    c.shot_text("refused", r"The server could not use this report: The report is not complete\. It was deleted from "
                           r"the card", run=c.r.first)
    c.shot_text("enough", r"The server has had enough for today\. Try again tomorrow\. The report is saved on the card "
                          r"and will be sent the next time")
    sealed(c, run=c.r.first, want=["upload"])
    sealed(c, want=["upload"])
    c.ok(outbox_of(c) == ["report_00002.json"], f"only the second report waits on the card ({outbox_of(c)})")
    c.card_text("DSMedic/diag_log.txt", r"the server refused report_00001\.json, deleted: The report is not complete")


@scenario("pico_server_blocked", "pico", "dslite", card_pico, basic=True, settings=SETTINGS_ON,
          args=BUILTIN + ["--server-outer", "403"], args2=BUILTIN,
          desc="A school's filter answers in the server's place: DS Medic says that this connection is blocked, and "
               "keeps the report, which goes out with the next one from another Wi-Fi")
def _(s):
    s.boot().simple("firmware", "firmware").upload_prompt("A")
    s.until("msg Not sent", 20000).shot("blocked").press("A")
    s.menu("tools").until("ask Install Tools").press("A").until("msg No tools list", 20000).shot("no_tools").press("A")
    return s.exit()


@second_start
def _(s):
    s.boot().simple("clock", "clock").upload_prompt("A").until("msg Diagnostics sent", 20000).shot("sent").press("A")
    return s.exit()


@check
def _(c):
    c.exit_ok()
    says = r"This Wi-Fi was blocked on the way to the server\. Try another Wi-Fi, or try again later\."
    c.shot_text("blocked", says + r" The report is", run=c.r.first)
    c.shot_text("no_tools", says, run=c.r.first)
    sealed(c, run=c.r.first, want=["upload", "get tools.txt"])
    sealed(c, want=["upload", "get update.txt", "upload"])
    c.ok(not outbox_of(c), "nothing waits on the card any more")


@scenario("twl_server_hotspot", "twl", "dsi", card_twl, settings=SETTINGS_ON, args=BUILTIN + ["--server-outer", "200"],
          desc="A hotspot's login page answers as if all were well: it is not believed, and the report waits")
def _(s):
    s.boot().simple("firmware", "firmware").upload_prompt("A")
    s.until("msg Not sent", 20000).shot("hotspot").press("A")
    return s.exit()


@check
def _(c):
    c.exit_ok()
    c.shot_text("hotspot", r"Another page answered instead of the server: this Wi-Fi may need a login first\. The report is")
    sealed(c, want=["upload"])
    c.ok(len(outbox_of(c)) == 1, f"the report waits on the card ({outbox_of(c)})")


@scenario("dslite_own_server_blocked", "flash", "dslite", card_r4, basic=True,
          settings=SETTINGS_ON + "server=http://dsm.home:8080/\r\n", args=["--server-outer", "403"],
          desc="A server of the user's own, without a key, behind a filter: the filter's page is too big to keep, "
               "but its status says enough")
def _(s):
    s.boot().simple("firmware", "firmware").upload_prompt("A")
    s.until("msg Not sent", 20000).shot("filter").press("A")
    return s.exit()


@check
def _(c):
    c.exit_ok()
    c.shot_text("filter", r"This Wi-Fi was blocked on the way to the server\. Try another Wi-Fi, or try again later\.")
    c.ok(len(outbox_of(c)) == 1, f"the report waits on the card ({outbox_of(c)})")


@scenario("twl_server_not_ours", "twl", "dsi", card_twl, settings=SETTINGS_ON,
          args=BUILTIN + ["--server-forged", "--fixes", FIXES_ONLINE], args2=BUILTIN + ["--server-outer", "302"],
          desc="Somebody else answers in the server's place: the answer is not used, the report stays on the "
               "card and the fixes list stays as it was. Then the login page of a hotspot answers")
def _(s):
    s.boot().simple("firmware", "firmware").upload_prompt("A")
    s.until("msg Not sent", 20000).shot("forged").press("A")
    s.menu("repair").until("Repair Mode")
    online_check(s, "online_detail", "Not updated", "forged_list")
    return s.exit()


@second_start
def _(s):
    s.boot().simple("clock", "clock").upload_prompt("A")
    s.until("msg Not sent", 20000).shot("hotspot").press("A")
    diag_settings(s, 4).until("ask Delete my data").press("A")
    s.until("msg Not deleted", 20000).shot("not_deleted").press("A")
    s.until("Diagnostics").press("B").until("Settings").press("B")
    return s.exit()


@check
def _(c):
    c.exit_ok()
    c.shot_text("forged", r"The answer did not come from the DS Medic server, so it was not used", run=c.r.first)
    c.shot_text("forged_list", r"The answer did not come from the DS Medic server, so it was not used", run=c.r.first)
    c.file("DSMedic/fixes.txt", present=False)
    c.shot_text("hotspot", r"Another page answered instead of the server: this Wi-Fi may need a login first\. The report is")
    c.shot_text("not_deleted", r"this Wi-Fi may need a login first\. Nothing was deleted\. Please try again")
    sealed(c, run=c.r.first, want=["upload", "get fixes.txt"])
    sealed(c, want=["upload", "forget"])
    c.ok(len(outbox_of(c)) == 2, f"both reports wait on the card ({outbox_of(c)})")


OTHER_KEY = "de9edb7d7b7dc1b4d35b61c2ece435373f8343c85b78674dadfc7e146f882b4f"  # RFC 7748's Bob


@scenario("twl_server_new_key", "twl", "dsi", card_twl, settings=SETTINGS_ON,
          args=["--builtin-server", "http://dsmedic.example/", "--builtin-key", OTHER_KEY],
          args2=BUILTIN + ["--server-cut"],
          desc="The server has another key than this DS Medic knows: it says to get a newer one, and Check for "
               "Updates opens the releases page on the phone instead. Then an answer stops halfway")
def _(s):
    s.boot().diag_button().until("ask3 Send Diagnostics").shot("no_tests").press("Y")  # basic info only
    s.until("ask Send Diagnostics").press("A")
    s.until("msg Not sent", 20000).shot("other_key").press("A")
    check_update(s).until("ask No update information", 20000).shot("other_key_update").press("A")
    s.until("qr").shot("other_key_qr").press("B").until("DS Medic")
    return s.exit()


@second_start
def _(s):
    s.boot().diag_button().until("ask3 Send Diagnostics").press("Y").until("ask Send Diagnostics").press("A")
    s.until("msg Not sent", 20000).shot("cut_off").press("A")
    return s.exit()


@check
def _(c):
    c.exit_ok()
    c.shot_text("other_key", r"The server needs a newer DS Medic: get it on the GitHub page", run=c.r.first)
    c.shot_text("other_key_update", r"The server needs a newer DS Medic: get it on the GitHub page\. Nothing was "
                                    r"downloaded\. The releases page on your phone lists every version too", run=c.r.first)
    c.shot_text("other_key_qr", r"releases page", run=c.r.first)
    c.shot_text("cut_off", r"The connection was cut off")
    c.ok(len(outbox_of(c)) == 2, f"both reports wait on the card ({outbox_of(c)})")
    c.ok(not uploads(c.r.first.dir), "the server could not open the first request")


@scenario("twl_server_own_key", "twl", "dsi", card_twl, args=["--builtin-server", "http://dsmedic.example/",
                                                               "--builtin-key", OTHER_KEY],
          settings=SETTINGS_ON + f"server=http://dsm.home:8080/\r\nserver_key={SERVER_KEY}\r\n",
          desc="A server of one's own with its key in settings.ini: requests go to it, encrypted for it")
def _(s):
    s.boot().simple("firmware", "firmware").upload_prompt("A")
    s.until("msg Diagnostics sent", 20000).press("A")
    diag_settings(s, 2).until("msg Where your data goes").shot("where").press("A")
    s.until("Diagnostics").press("B").until("Settings").press("B")
    return s.exit()


@check
def _(c):
    c.exit_ok()
    c.shot_text("where", r"Reports you send go encrypted to your own server \(dsm\.home\), as set in "
                         r"DSMedic/settings\.ini")
    c.shot_text("where", r"Encrypted, to your own server")
    sealed(c, want=["upload"])
    c.ok("\r\nHost: dsm.home:8080\r\n" in uploads(c.r.dir)[0][0] + "\r\n", "it went to dsm.home:8080")
    c.ok(f"server_key={SERVER_KEY}" in settings_of(c), "settings.ini keeps the key")


@scenario("twl_server_bad_key", "twl", "dsi", card_twl, args=BUILTIN,
          settings=SETTINGS_ON + f"server=http://dsm.home:8080/\r\nserver_key={SERVER_KEY[:-1]}\r\n",
          desc="A server_key with a digit missing: DS Medic says so and sends nothing, neither unencrypted nor to "
               "the built-in server")
def _(s):
    s.boot().simple("firmware", "firmware").upload_prompt("A")
    s.until("msg Not sent", 20000).shot("bad_key").press("A")
    s.menu("tools").until("msg Install Tools").shot("tools_bad_key").press("A")
    s.menu("main").until("ask Check for Updates").shot("updates_bad_key").press("B")
    diag_settings(s, 4).until("ask Delete my data").shot("delete_card").press("A")
    s.until("msg Deleted").shot("deleted_card").press("A")
    s.until("Diagnostics").press("B").until("Settings").press("B")
    return s.exit()


@check
def _(c):
    c.exit_ok()
    for n in ("bad_key", "tools_bad_key", "updates_bad_key"):
        c.shot_text(n, r"The server_key in DSMedic/settings\.ini is not valid: it has 64 characters")
    c.shot_text("delete_card", r"only this card can be cleaned")
    c.shot_text("deleted_card", r"The reports on this card are deleted")
    c.ok(not uploads(c.r.dir), "nothing was sent")
    c.ok(not outbox_of(c), "the waiting report was deleted")


LINKS = """
[link]
id = twilight
name = TWiLight Menu++
url = https://github.com/DS-Homebrew/TWiLightMenu/releases/latest
fixes = TWiLight main menu
about = The menu that starts games and homebrew. It comes as an archive that a PC has to unpack onto the card.

[link]
id = unlaunch-guide
name = Unlaunch (the official guide)
url = https://dsi.cfw.guide/installing-unlaunch.html
console = dsi
nand = yes
about = Starts homebrew when the DSi turns on. Follow the guide step by step.

[link]
id = pico-launcher
name = Pico Launcher
url = https://github.com/LNH-team/pico-launcher/releases/latest
card = DSpico
fixes = Pico Launcher
about = The DSpico's menu.
"""


def public_server(ctx):
    """prep: a server with tools, links, an update and a fixes list, like the public one."""
    tools_server(ctx)
    with open(os.path.join(ctx["out"], "server", "tools.txt"), "a") as f:
        f.write(LINKS)
    update_server(SELF_DSI)(ctx)


def public_server_and_backup(ctx):
    public_server(ctx)
    nand_backup(ctx)


@scenario("twl_server_lists", "twl", "dsi", card_twl, prep=public_server_and_backup, settings=SETTINGS_NAND,
          args=BUILTIN + TOOLS_ARGS + ["--fixes", FIXES_ONLINE, "--server-chunked"],
          desc="Everything read from the built-in server, in chunks: the tools list comes encrypted, a tool is "
               "installed, TWiLight Menu++ and the Unlaunch guide (after the NAND warning) open on the phone, "
               "then the fixes list and an update")
def _(s):
    s.boot()
    s.menu("tools").until("ask Install Tools").press("A")
    s.until("Install Tools", 20000)
    s.press("A").until("ask Install?").press("A").until("msg Installed", 20000).press("A")
    s.until("Install Tools")
    s.first_line(12)
    for _ in range(4):  # from the end: "Get the list again" and the three links
        s.press("UP")
    s.shot("link_twilight").press("A").until("qr").shot("qr_twilight").press("B")
    s.until("Install Tools").press("DOWN").shot("link_unlaunch").press("A")
    s.until("warning strong", 200000).shot("nand_warning").press("B")
    s.until("Install Tools").press("A").until("warning strong", 600).press("L+R+A")
    s.until("qr").shot("qr_unlaunch").press("B")
    s.until("Install Tools").press("DOWN").press("A").until("qr").shot("qr_pico").press("B")
    s.until("Install Tools").press("B")
    s.until("ask3 Update available").shot("found").press("B")  # it asks by itself, once. No:
    repair_from_menu(s)
    online_check(s, "online_detail", "Fixes list updated", "online_updated")
    check_update(s).until("ask3 Update available", 20000).shot("update").press("A")
    s.until("msg Updated", 40000).shot("updated").press("A")
    return s.exit()


@check
def _(c):
    c.exit_ok()
    c.ok(card_bytes(c, "GodMode9i.nds") == server_file(c, "godmode9i/GodMode9i.nds"), "GodMode9i.nds is the server's file")
    c.shot_text("link_twilight", r"Opens on your phone with a QR code")
    c.shot_text("qr_twilight", r"It comes as an archive that a PC has to unpack")
    c.shot_text("link_unlaunch", r"EXPERIMENTAL: it changes the NAND\. Opens on your phone with a QR code")
    c.shot_text("nand_warning", r"Unlaunch \(the official guide\) changes the DSi's NAND, its internal storage\. If")
    c.shot_text("nand_warning", r"the DSi may never start again")
    c.shot_text("nand_warning", r"Never run it on a 3DS")
    c.shot_text("nand_warning", r"Its page opens on your phone")
    c.shot_text("qr_pico", r"goes on a flashcart's microSD card \(DSpico\), not on the console's SD card")
    for shot, url in (("qr_twilight", "https://github.com/DS-Homebrew/TWiLightMenu/releases/latest"),
                      ("qr_unlaunch", "https://dsi.cfw.guide/installing-unlaunch.html"),
                      ("qr_pico", "https://github.com/LNH-team/pico-launcher/releases/latest")):
        text = decode_qr(c, shot)
        if text is not None:
            c.ok(text == url, f"{shot} opens {url} (got {text!r})")
    c.shot_text("online_updated", r"Downloaded 1 tip")
    c.shot_text("found", r"DS Medic 9\.9\.0 is out\. You have " + re.escape(VERSION) + r"\. *Update now\?")
    c.shot_text("update", r"DS Medic 9\.9\.0 \(2027-01-15\) is out")
    c.shot_text("updated", r"Exit and start DS Medic again")
    c.ok(card_bytes(c, SELF_DSI) == update_files()["twl"], "the running copy is the new version")
    sealed(c, want=["get tools.txt", "get update.txt", "GET /tools/godmode9i/GodMode9i.nds", "get fixes.txt",
                    "get update.txt", "GET /update/DSMedic_TWL.nds", "updated"])
    c.ok(re.search(r"dsmedic 9\.9\.0 -> download counter: told", install_log(c)), "install_log.txt: the server was told")


@scenario("pico_server_repair_link", "pico", "dslite", card_pico_broken, basic=True, prep=public_server,
          args=BUILTIN + TOOLS_ARGS,
          desc="Repair Mode on a DSpico: what is broken there comes from pages of its own, so DS Medic says where "
               "to find them and changes nothing")
def _(s):
    s.boot()
    repair_from_menu(s).press("A").until("repair detail").shot("files_detail").press("A")
    s.until("ask Get new files").press("A")
    s.until("msg Not repaired", 40000).shot("page").press("A")
    s.until("ask3 Update available").press("Y").until("msg Update available").shot("never").press("A")
    return s.exit()


@check
def _(c):
    c.exit_ok()
    c.shot_text("files_detail", r"Get new copies from the DS Medic server")
    c.shot_text("page", r"Pico Launcher fixes this, but DS Medic cannot put it on the card itself\. More > Install "
                        r"Tools has its page as a QR code")
    c.shot_text("never", r"DS Medic will not ask about updates any more\. *More > Updates still has them")
    c.ok("ask_updates=off" in settings_of(c), "settings.ini: ask_updates=off")
    sealed(c, want=["get tools.txt", "get update.txt"])
    c.ok(card_bytes(c, "_picoboot.nds") == b"\xff" * 0x400, "nothing on the card was changed")


@scenario("pico_server_feedback", "pico", "dsi-dsmode", card_pico, basic=True, args=BUILTIN,
          desc="Send Feedback to the built-in server: encrypted, with nothing that names the console in it")
def _(s):
    s.boot().menu("feedback").until("Send Feedback").press("A")
    s.until("How is DS Medic?").press("A").until("keyboard")
    kb_type(s, "Works well on my DSpico")
    kb_tap(s, KB_DONE)
    s.until("ask3 Send Feedback").shot("review").press("A")
    s.until("msg Thank you", 20000).shot("thanks").press("A").until("DS Medic")
    return s.exit()


@check
def _(c):
    c.exit_ok()
    c.shot_text("review", r"It goes encrypted to the DS Medic server over your saved Wi-Fi\. It is never shared or "
                          r"used against you")
    c.shot_text("thanks", r"Feedback ID: SIM-0001")
    req = sealed(c, want=["feedback", "get update.txt"])
    if req:
        j = json.loads(req[0][1])
        c.ok((j.get("feedback") or {}).get("text") == "Works well on my DSpico", "the text as typed")
        c.ok(set(j.get("device") or {}) == {"model", "system_version", "mode", "flashcart"}, "no device ID or serial")
        no_private(c, json.dumps(j), "feedback")
