"""Send Device Diagnostics: the question at the first start, what is in a report, what never is, and reports that wait.

SPDX-License-Identifier: MIT
"""
import json
import os
import re

from cards import card_pico, card_twl
from config import VERSION
from harness import check, scenario, second_start
from pictures import decode_qr
from pretend_server import BUILTIN, SERVER, SETTINGS_ON, check_payload, check_post, uploads
from steps import diag_settings, settings_of


@scenario("twl_diag_first_start", "twl", "dsi", card_twl, settings=None,
          desc="First start: the diagnostics question (OK), \"Upload info?\" after a test with no server set "
               "(the report waits on the card), the button below the menu, View data and the QR code")
def _(s):
    s.consent("A").until("DS Medic").shot("main_menu_button")
    s.simple("firmware", "firmware").upload_prompt("A", "upload_prompt")
    s.until("msg Not sent").shot("report_saved_no_server").press("A")
    s.diag_button().until("ask Send Diagnostics").shot("send_confirm").press("Y")
    s.until("data").shot("view_data").press("DOWN", 40).shot("view_data_2").press("B")
    s.until("ask Send Diagnostics").press("X").until("qr").shot("qr_code").press("B")
    s.until("ask Send Diagnostics").press("B")
    s.menu("i_console").until("i_console").press("Y").until("ask Show IDs?").press("A").until("i_console").press("B")
    s.diag_button().until("ask Send Diagnostics").press("X").until("qr").shot("qr_with_ids").press("B")
    s.until("ask Send Diagnostics").press("B")
    return s.exit()


@check
def _(c):
    c.exit_ok()
    st = settings_of(c)
    c.ok("diagnostics=on" in st, "settings.ini: diagnostics=on")
    c.ok(re.search(r"device_secret=[0-9a-f]{32}", st), "settings.ini: a random device secret")
    c.file("DSMedic/outbox/report_00001.json")
    c.card_text("DSMedic/diag_log.txt", r"report_00001\.json not sent: This copy of DS Medic has no server built in")
    c.shot_text("consent", r"No server to use: kept on the card")
    c.shot_text("consent", r"Nothing is sent until you say so")
    c.shot_text("report_saved_no_server", r"The report is saved on the card: DSMedic/outbox/report_00001\.json")
    c.shot_text("send_confirm", r"the report will be saved on the card")
    body = open(os.path.join(c.r.card, "DSMedic", "outbox", "report_00001.json"), "rb").read() \
        if os.path.exists(os.path.join(c.r.card, "DSMedic", "outbox", "report_00001.json")) else b"{}"
    j = check_payload(c, body, "queued report", serial="TW1234567890", sysver="1.4.5U",
                      trigger="after-test:firmware")
    if isinstance(j, dict):
        ids = [r.get("id") for r in j.get("results", [])]
        c.ok(ids == ["firmware"], f"queued report holds the firmware results only (got {ids})")
    c.ok(not uploads(c.r.dir), "nothing was sent (no server set)")
    for n in ["consent", "main_menu_button", "upload_prompt", "report_saved_no_server", "send_confirm", "view_data",
              "qr_code"]:
        c.screen(n)
    c.shot_text("qr_code", r"No serial number, no Wi-Fi names or addresses")
    c.shot_text("qr_with_ids", r"system version, serial number, device ID")
    # people post the summary, so the serial number is only in it while IDs are shown
    for shot, ids in (("qr_code", False), ("qr_with_ids", True)):
        text = decode_qr(c, shot)
        if text is not None:
            c.ok(text.startswith("DS Medic ") and "1.4.5U" in text, f"{shot} reads back as the summary ({text[:60]!r})")
            c.ok(("TW1234567890" in text) == ids, f"{shot}: the serial number is {'' if ids else 'not '}in it")
            c.ok(not re.search(r"HomeNet|00:09:BF|192\.168", text), f"{shot} holds nothing else that is private")


@scenario("twl_diag_upload", "twl", "dsi", card_twl,
          settings=f"diagnostics=on\r\nask_after_tests=on\r\nserver={SERVER}\r\n",
          desc="Diagnostics on with a server: Quick Check, \"Upload info?\" -> Upload, then Send Device "
               "Diagnostics Info from the menu; checks the requests and the privacy of the data")
def _(s):
    s.boot().quick_check()
    s.press("B").upload_prompt("A")
    s.until("msg Diagnostics sent", 20000).shot("sent").press("A")
    s.diag_button().until("ask Send Diagnostics").shot("send_confirm").press("A")
    s.until("msg Diagnostics sent", 20000).press("A")
    return s.exit()


@check
def _(c):
    c.exit_ok()
    req = uploads(c.r.dir)
    c.ok(len(req) == 2, f"two reports sent (got {len(req)})")
    devids = set()
    for i, (head, body) in enumerate(req[:2]):
        check_post(c, head, body)
        j = check_payload(c, body, f"report {i + 1}", serial="TW1234567890", sysver="1.4.5U",
                          trigger="after-test:quick" if i == 0 else "menu")
        if isinstance(j, dict):
            devids.add((j.get("device") or {}).get("id"))
            ids = {r.get("id") for r in j.get("results", [])}
            c.ok({"nand", "firmware", "storage", "power", "clock", "memory"} <= ids,
                 f"report {i + 1} holds the Quick Check results ({sorted(ids)})")
            c.ok(set(j.get("overall") or {}) == {"fails", "warns", "good"}, f"report {i + 1} counts the results")
    c.ok(len(devids) == 1, "the same device ID in both reports")
    st = settings_of(c)
    c.ok("uploads=2" in st, "settings.ini counts 2 uploads")
    c.ok(not os.listdir(os.path.join(c.r.card, "DSMedic", "outbox")) if os.path.isdir(
        os.path.join(c.r.card, "DSMedic", "outbox")) else True, "no report left waiting")
    c.file("DSMedic/diagnostics_last.json")
    c.card_text("DSMedic/diag_log.txt", r"upload ID SIM-0001")
    c.shot_text("sent", r"Upload ID: SIM-0001")
    c.shot_text("send_confirm", r"go to your own server \(diag\.example\) over your saved Wi-Fi")


@scenario("twl_diag_ids_shown", "twl", "dsi", card_twl,
          settings=f"diagnostics=on\r\nask_after_tests=off\r\nserver={SERVER}\r\n",
          desc="Privacy mode off, a Wi-Fi scan, the network test and every System Info page, then a report is sent: "
               "the screen shows names and addresses, the report holds none")
def _(s):
    s.boot().setting("privacy").until("Settings").press("B")   # off
    s.simple("nand", "nand").simple("storage", "storage").simple("firmware", "firmware")
    s.menu("wifi").until("wifi_scan", 2000).press("A").until("wifi").pages("wifi_report").press("B")
    s.network()
    s.sysinfo()
    s.diag_button().until("ask Send Diagnostics").press("A")
    s.until("msg Diagnostics sent", 20000).press("A")
    return s.exit()


@check
def _(c):
    c.exit_ok()
    c.shot_text("wifi_report", r"HomeNet .* Neighbour5G")
    c.shot_text("network_report", r"Connected to HomeNet .* 192\.168\.1\.50 .* 192\.168\.1\.1")
    req = uploads(c.r.dir)
    c.ok(len(req) == 1, f"one report sent (got {len(req)})")
    for head, body in req[:1]:
        check_post(c, head, body)
        j = check_payload(c, body, "report", serial="TW1234567890", sysver="1.4.5U", trigger="menu")
        text = body.decode("utf-8", "replace")
        for name in ("HomeNet-Guest", "PrinterSetup"):
            c.ok(name not in text, f"report: holds no {name}")
        ids = {r.get("id") for r in j.get("results", [])} if isinstance(j, dict) else set()
        c.ok({"wifi", "net"} <= ids or {"wifi", "network"} <= ids, f"report holds the Wi-Fi results ({sorted(ids)})")


@scenario("twl_diag_server_down", "twl", "dsi", card_twl,
          settings=f"diagnostics=on\r\nask_after_tests=on\r\nserver={SERVER}\r\n", args=["--server-fail"],
          args2=[],
          desc="The server does not answer: the report waits on the card; at the next start it is "
                         "sent together with the new one")
def _(s):
    s.boot().simple("clock", "clock").upload_prompt("A")
    s.until("msg Not sent", 20000).shot("not_sent").press("A")
    return s.exit()


@second_start
def _(s):
    s.boot().simple("firmware", "firmware").upload_prompt("A")
    s.until("msg Diagnostics sent", 20000).shot("sent_both").press("A")
    return s.exit()


@check
def _(c):
    c.exit_ok()
    first = uploads(c.r.first.dir) if c.r.first else []
    c.ok(len(first) == 1, f"first start: one attempt (got {len(first)})")
    c.ok(c.r.first and "not sent: The DS Medic server did not answer" in open(
        os.path.join(c.r.card, "DSMedic", "diag_log.txt")).read(), "the log says the server did not answer")
    req = uploads(c.r.dir)
    c.ok(len(req) == 2, f"second start: the waiting report and the new one sent (got {len(req)})")
    trig = [(json.loads(b).get("upload") or {}).get("trigger") for _, b in req if b.startswith(b"{")]
    c.ok(trig == ["after-test:clock", "after-test:firmware"], f"oldest first (got {trig})")
    c.ok(not os.listdir(os.path.join(c.r.card, "DSMedic", "outbox")), "no report left waiting")
    c.screen("sent_both")
    c.ok(any("not_sent" in n for n in c.r.first.screens) if c.r.first else False, "screenshot not_sent")


@scenario("pico_dslite_diag_optout", "pico", "dslite", card_pico, basic=True,
          settings="server=http://192.168.1.20:8080/dsm/\r\n",
          desc="DS Lite, first start: Opt out. No \"Upload info?\" after tests; the button still sends one "
               "report when asked (send once), nothing is queued")
def _(s):
    s.until("msg Basic Health Check").press("A")
    s.consent("B", "consent_dslite").until("DS Medic")
    s.simple("firmware", "firmware")
    s.diag_button().until("ask3 Send Diagnostics").shot("optout_send").press("A")
    s.until("ask Send Diagnostics").press("A")
    s.until("msg Diagnostics sent", 20000).shot("sent_once").press("A")
    return s.exit()


@check
def _(c):
    c.exit_ok()
    st = settings_of(c)
    c.ok("diagnostics=off" in st, "settings.ini: diagnostics=off")
    req = uploads(c.r.dir)
    c.ok(len(req) == 1, f"one report sent (got {len(req)})")
    if req:
        check_post(c, req[0][0], req[0][1], host="192.168.1.20:8080", path="/dsm/upload")
        j = check_payload(c, req[0][1], "report", serial=None, mode="DS", trigger="menu")
        if isinstance(j, dict):
            c.ok((j.get("device") or {}).get("basic") is True, "device.basic = true")
    c.ok(not os.path.isdir(os.path.join(c.r.card, "DSMedic", "outbox")) or
         not os.listdir(os.path.join(c.r.card, "DSMedic", "outbox")), "nothing queued")
    c.file("DSMedic/diagnostics_report.json")
    for n in ["consent_dslite", "optout_send", "sent_once"]:
        c.screen(n)


@scenario("twl_diag_settings", "twl", "dsi", card_twl,
          settings="diagnostics=on\r\nask_after_tests=on\r\n",
          desc="\"Don't ask again\", then Settings > Diagnostics: where the data goes, and turning diagnostics off "
               "(the waiting report is deleted)")
def _(s):
    s.boot().simple("clock", "clock").upload_prompt("Y", "dont_ask")  # Don't ask again
    s.until("msg Upload info?").press("A")
    s.send_now()                                                    # no server: it waits on the card
    s.until("msg Not sent").press("A")
    diag_settings(s, 2).until("msg Where your data goes").shot("where").press("A")
    s.until("Diagnostics").press("UP").press("UP").press("A")     # Diagnostics: ON -> OFF
    s.until("msg Diagnostics").shot("diag_off").press("A")
    s.until("Diagnostics").shot("settings_diag_off").press("DOWN").press("A")
    s.until("msg Ask after tests").shot("ask_needs_on").press("A")
    s.until("Diagnostics").press("B").until("Settings").press("B")
    return s.exit()


@check
def _(c):
    c.exit_ok()
    st = settings_of(c)
    c.ok("diagnostics=off" in st, "settings.ini: diagnostics=off")
    c.ok("ask_after_tests=off" in st, "settings.ini: ask_after_tests=off")
    c.ok("reports=1" in st, "one report was made")
    out = os.path.join(c.r.card, "DSMedic", "outbox")
    c.ok(not os.path.isdir(out) or not os.listdir(out), "the waiting report was deleted")
    c.ok(not uploads(c.r.dir), "nothing was sent")
    c.shot_text("where", r"Reports stay on this card: This copy of DS Medic has no server built in")
    c.shot_text("where", r"Device ID: [0-9A-F]{4}(-[0-9A-F]{4}){3}")
    c.shot_text("where", r"Reports sent: 0, waiting here: 1")
    c.shot_text("diag_off", r"1 report waiting to be sent was deleted from the card")
    c.shot_text("settings_diag_off", r"Diagnostics OFF")
    c.shot_text("ask_needs_on", r"Turn Diagnostics on first")
    c.screen("dont_ask")


@scenario("twl_diag_once", "twl", "dsi", card_twl, settings=f"diagnostics=on\r\nask_after_tests=on\r\nlast_version={VERSION}\r\n",
          args2=[],
          desc="\"Upload info?\" comes once after each start, whatever the answer was: not after the next test. The next "
               "start asks again, until \"Don't ask again\"")
def _(s):
    s.boot().simple("clock", "clock").upload_prompt("B")
    s.simple("firmware", "firmware").until("Chips & Memory").shot("quiet").simple("clock", "clock")
    return s.exit()


@second_start
def _(s):
    s.boot().simple("firmware", "firmware").upload_prompt("Y").until("msg Upload info?").press("A")
    s.simple("clock", "clock")
    return s.exit()


@check
def _(c):
    c.exit_ok()
    c.shot_text("quiet", r"Upload", present=False, run=c.r.first)
    c.ok("ask_after_tests=off" in settings_of(c), "settings.ini: ask_after_tests=off")


@scenario("twl_diag_again", "twl", "dsi", card_twl,
          settings=f"diagnostics=on\r\nask_after_tests=on\r\nlast_version={VERSION}\r\nserver={SERVER}\r\n",
          args=["--net-trouble", "refused,refused,ok,silent"],
          desc="A report that could not go out is tried again. One that went out but got no answer may have arrived: "
               "it waits on the card and goes with the next, never twice in a row")
def _(s):
    s.boot().simple("clock", "clock").upload_prompt("A").until("msg Diagnostics sent", 20000).press("A")
    s.send_now().until("msg Not sent", 20000).shot("no_answer").press("A")
    s.send_now().until("msg Diagnostics sent", 20000).shot("sent_both").press("A")
    return s.exit()


@check
def _(c):
    c.exit_ok()
    c.wifi(["on", "no connection", "no connection", "off", "on", "upload: ok", "off", "on", "upload: silent", "off",
            "on", "upload", "upload", "off"])
    c.shot_text("no_answer", r"The DS Medic server did not answer\. The report is saved on the card")
    c.shot_text("sent_both", r"2 reports were sent \(1 had been waiting\)")
    sent = [json.loads(b).get("upload") or {} for _, b in uploads(c.r.dir)]
    sent = [(u.get("trigger"), u.get("seq")) for u in sent]
    c.ok(sent == [("after-test:clock", 1), ("menu", 2), ("menu", 2), ("menu", 3)], f"what went out, in order ({sent})")


def outbox_blocked(ctx):
    """Something else is called DSMedic/outbox: no report can be saved there."""
    os.makedirs(os.path.join(ctx["card"], "DSMedic"), exist_ok=True)
    with open(os.path.join(ctx["card"], "DSMedic", "outbox"), "w") as f:
        f.write("not a folder")


@scenario("pico_report_not_kept", "pico", "dslite", card_pico, basic=True, settings=SETTINGS_ON,
          args=BUILTIN + ["--wifi-fail"], prep=outbox_blocked,
          desc="A report that could neither be sent nor saved on the card: the message says so")
def _(s):
    s.boot().diag_button().until("ask3 Send Diagnostics").press("Y").until("ask Send Diagnostics").press("A")
    s.until("msg Not sent", 5000).shot("not_sent").press("A")
    return s.exit()


@check
def _(c):
    c.exit_ok()
    c.shot_text("not_sent", r"This report was not sent, and it could not be saved on the card")
    c.shot_text("not_sent", r"will be sent the next time", present=False)
