"""Unlocked features: what the DS Medic server lets single consoles use before everybody else. DS Medic asks when it is
online anyway, and a feature is gone after the first answer that does not name it any more.

SPDX-License-Identifier: MIT
"""
import hashlib
import os
import re
import zlib

from cards import card_pico, card_twl, nds_image, put
from config import VERSION
from harness import between, check, scenario, second_start
from pictures import decode_qr
from pretend_server import (BUILTIN, SELF_DSI, SERVER_KEY, SETTINGS_ASKS, check_update, device_id_of, hellos, sealed,
                            update_server)
from signing import ALL_UNLOCKED, SERIAL, device_id, public_key, serial_code, unlocked_txt
from steps import KB_DONE, check_now, diag_settings, info_end, kb_tap, kb_type, online_check, settings_of, to_unlock

MAC = "00:09:BF:12:34:56"
ID = {"dsi": device_id(MAC, 0x57), "dslite": device_id(MAC, 0x20)}
KEPT = "DSMedic/unlocked_{}.txt"
ASKS_AFTER_TESTS = SETTINGS_ASKS.replace("ask_after_tests=off", "ask_after_tests=on")


def kept(c, features, console="dsi", run=None):
    """What the server unlocked is on the card, as it signed it. features None: there is no such file."""
    path = os.path.join(c.r.card, KEPT.format(ID[console]))
    there = open(path, "rb").read() if os.path.exists(path) else None
    want = None if features is None else unlocked_txt(features, ID[console], SERIAL if console == "dsi" else None).strip()
    return c.ok(there == want, f"on the card: {features or 'nothing'} unlocked" + ("" if there == want else f" (got {there})"))


@scenario("twl_unlock_check_now", "twl", "dsi", card_twl, settings=SETTINGS_ASKS,
          args=BUILTIN + ["--unlock", ALL_UNLOCKED, "--says", "12|Thank you for testing|Shown once.\\nReally."],
          desc="Settings > Unlocked features > Check now: the server has unlocked all of them for this console; "
               "DS Medic says which and where they are, shows the message once, and has them from then on, also "
               "after the next start without a connection")
def _(s):
    info_end(s.boot()).shot("reports_before")
    s.simple("setup", "setup").menu("card tests").until("Memory Card").shot("card_before").press("B")
    check_now(s).until("msg Features unlocked", 20000).shot("come").press("A")
    s.until("msg Thank you for testing").shot("message").press("A").until("Unlocked features").shot("list")
    s.press("A").until("msg Checked", 20000).shot("same").press("A").until("Unlocked features").press("B")
    s.until("Settings").press("B")
    info_end(s).shot("reports_after")
    s.menu("card tests").until("Memory Card").shot("card_after").press("B")
    return s.exit()


@second_start
def _(s):
    s.boot().menu("card tests").until("Memory Card").shot("card_later").press("B")
    return s.exit()


@check
def _(c):
    c.exit_ok()
    first = c.r.first
    c.shot_text("reports_before", r"Health History", present=False, run=first)
    c.shot_text("card_before", r"File Check \(beta\)", present=False, run=first)
    for what in (r"Tester branch in More > Updates", r"Health History in System Info", r"File Check in All Tests > Card",
                 r"Tester colours in Settings > Colours", r"Signal Meter in All Tests > Wi-Fi",
                 r"Tester branch, Health History, File Check, .*Card Space\. +Not everybody has them yet",
                 r"You can turn them off in Settings"):
        c.shot_text("come", what, run=first)
    c.shot_text("message", r"A message from the makers of DS Medic .*Shown once\. Really\.", run=first)
    c.shot_text("same", r"Nothing has changed since the last time", run=first)
    c.shot_text("reports_after", r"Health History \(beta\)", run=first)
    c.shot_text("card_after", r"File Check \(beta\)", run=first)
    q = hellos(c, 2, run=first)
    for h in q:
        c.ok(h.get("version") == VERSION and h.get("edition") == "twl" and h.get("branch") == "main",
             "it says the version, the build and the branch")
        c.ok(re.fullmatch(r"[0-9a-f]{64}", h.get("token", "")) is not None, "its token")
        c.ok(h.get("serial") == serial_code(SERIAL), "and the code of its serial number, as the server makes it")
        c.ok(sorted(h) == ["branch", "edition", "serial", "token", "version"], f"and nothing else ({sorted(h)})")
    c.wifi(["on", "hello", "get update.txt", "off", "on", "hello", "off"], run=first)
    sealed(c, run=first, want=["get update.txt"])  # once after each start it looks for a newer version, too
    c.shot_text("card_later", r"File Check \(beta\)")
    hellos(c, 0)      # nothing was online in the second start
    c.wifi([])
    kept(c, ALL_UNLOCKED)
    c.ok("last_message=12" in settings_of(c), "settings.ini: the message that was shown")


@scenario("twl_unlock_along", "twl", "dsi", card_twl, settings=None, args=BUILTIN + ["--unlock", "history"],
          unlocked="history",
          desc="First start, OK, one test, Upload: the question goes along in the same connection, right after the "
               "report, and what came is said after the report's result")
def _(s):
    s.consent("A").until("DS Medic").simple("firmware", "firmware").upload_prompt("A")
    s.until("msg Diagnostics sent", 20000).press("A").until("msg Features unlocked").shot("come").press("A")
    s.menu("history").until("msg Health History").shot("empty").press("A")
    return s.exit()


@check
def _(c):
    c.exit_ok()
    c.shot_text("come", r"Health History, in System Info")
    c.shot_text("come", r"File Check|Tester colours|Tester branch", present=False)
    sealed(c, want=["upload", "get update.txt"])
    q = hellos(c, 1)
    c.ok(q and q[0].get("serial") == serial_code(SERIAL), "the code of its serial number")
    c.wifi(["on", "upload", "hello", "get update.txt", "off"])
    c.ok("unlocked_features=on" in settings_of(c), "settings.ini: on")


@scenario("twl_unlock_revoked", "twl", "dsi", card_twl, settings=SETTINGS_ASKS + "theme=sunset\r\n", tester=ALL_UNLOCKED,
          args=BUILTIN + ["--unlock", "none", "--tools", "{out}/server"], prep=update_server(SELF_DSI, version=VERSION),
          desc="Taken back on the server: at the next check (here in Updates) they are gone from the menus "
               "and the colours are the console's again; the next start does not have them either")
def _(s):
    s.boot().menu("card tests").until("Memory Card").shot("card_before").press("B")
    check_update(s).until("msg Up to date", 20000).press("A")
    s.until("msg Unlocked features").shot("gone").press("A")
    s.until("DS Medic").shot("home_after").menu("card tests").until("Memory Card").shot("card_after").press("B")
    info_end(s).shot("reports_after")
    return s.exit()


@second_start
def _(s):
    s.boot().menu("card tests").until("Memory Card").shot("card_later").press("B")
    return s.exit()


@check
def _(c):
    c.exit_ok()
    first = c.r.first
    c.accent("main_menu", 28, run=first)                       # sunset, a colour for testers
    c.shot_text("card_before", r"File Check \(beta\)", run=first)
    for what in (r"Not unlocked for this console any more", r"Tester branch", r"Health History", r"File Check",
                 r"Tester colours", r"Files that they made stay on the card"):
        c.shot_text("gone", what, run=first)
    c.shot_text("card_after", r"File Check \(beta\)", present=False, run=first)
    c.shot_text("reports_after", r"Health History", present=False, run=first)
    c.accent("home_after", 214, run=first)
    c.wifi(["on", "get update.txt", "hello", "off"], run=first)
    hellos(c, 1, run=first)
    c.shot_text("card_later", r"File Check \(beta\)", present=False)
    c.accent("main_menu", 214)
    kept(c, None)


@scenario("twl_blocked", "twl", "dsi", card_twl, settings=SETTINGS_ASKS, tester=ALL_UNLOCKED,
          args=BUILTIN + ["--unlock", "blocked", "--tools", "{out}/server"],
          prep=update_server(SELF_DSI, version=VERSION),
          desc="The server has blocked this console: DS Medic says so once, takes away what was unlocked, and asks for "
               "nothing more, until the server lets it in again")
def _(s):
    check_update(s.boot()).until("msg Up to date", 20000).press("A")
    s.until("msg Blocked").shot("blocked").press("A").until("DS Medic")
    s.menu("card tests").until("Memory Card").shot("card").press("B")
    check_update(s).until("ask No update information", 20000).shot("refused").press("B").until("DS Medic")
    check_now(s).until("msg Blocked", 20000).press("A").until("Unlocked features").shot("list")
    s.add("unlock none")
    s.press("A").until("msg Checked", 20000).shot("free").press("A").until("Unlocked features").press("B")
    s.until("Settings").press("B")
    check_update(s).until("msg Up to date", 20000).press("A").until("DS Medic")
    return s.exit()


@check
def _(c):
    c.exit_ok()
    for what in (r"This console is blocked from the DS Medic server", r"The checks and repairs still do", r"open an issue"):
        c.shot_text("blocked", what)
    c.shot_text("card", r"File Check", present=False)
    c.shot_text("refused", r"This console is blocked from the DS Medic server")
    c.shot_text("list", r"Blocked from the DS Medic server")
    c.shot_text("free", r"Nothing is unlocked for this console at the moment")
    sealed(c, want=["get update.txt", "get update.txt"])
    c.wifi(["on", "get update.txt", "hello", "off", "on", "hello", "off", "on", "hello", "off", "on", "hello", "off",
            "on", "get update.txt", "hello", "off"])
    c.ok("blocked" not in settings_of(c), "settings.ini: not blocked any more")
    kept(c, None)


@scenario("twl_blocked_before", "twl", "dsi", card_twl, settings=ASKS_AFTER_TESTS + "blocked=yes\r\n",
          args=BUILTIN + ["--unlock", "blocked"],
          desc="Blocked since before this start: no report, tips, tools or feedback, and Delete my data still works")
def _(s):
    s.boot().simple("firmware", "firmware").upload_prompt("A")
    s.until("msg Not sent", 20000).shot("not_sent").press("A")
    s.menu("repair").until("Repair Mode")
    online_check(s, "online_detail", "Not updated", "no_tips")
    s.menu("tools").until("ask Install Tools").press("A").until("msg No tools list", 20000).shot("no_tools").press("A")
    s.until("More").menu("feedback").until("Send Feedback").press("A").until("How is DS Medic?").press("A")
    s.until("keyboard")
    kb_type(s, "ok")
    kb_tap(s, KB_DONE)
    s.until("ask Add test results?").press("B").until("ask3 Send Feedback").press("A")
    s.until("msg Not sent", 20000).shot("no_feedback").press("A").until("ask3 Send Feedback").press("B").until("keyboard")
    s.press("SELECT").until("How is DS Medic?").press("B").until("Send Feedback").press("B").until("DS Medic")
    diag_settings(s, 4).until("ask Delete my data").press("A").until("msg Deleted", 20000).shot("deleted").press("A")
    s.until("Diagnostics").press("B").until("Settings").press("B")
    return s.exit()


@check
def _(c):
    c.exit_ok()
    for shot in ("not_sent", "no_tips", "no_tools", "no_feedback"):
        c.shot_text(shot, r"This console is blocked from the DS Medic server")
    sealed(c, want=["forget"])
    hellos(c, 3)  # not before the feedback, which has no name on it
    c.wifi(["on", "hello", "off", "on", "hello", "off", "on", "hello", "off", "on", "off", "on", "forget", "off"])
    c.ok("blocked=yes" in settings_of(c), "settings.ini: still blocked")


@scenario("twl_unlock_off", "twl", "dsi", card_twl, settings=ASKS_AFTER_TESTS, tester=ALL_UNLOCKED,
          args=BUILTIN + ["--unlock", ALL_UNLOCKED],
          desc="The setting: off, and the features are gone at once, nothing is asked while something else is sent, "
               "and Check now is dimmed; on again, and they are back")
def _(s):
    to_unlock(s.boot()).shot("on").press("A").until("Unlocked features").shot("off")
    s.press("DOWN").press("A").until("msg Check now").shot("dimmed").press("A").until("Unlocked features").press("B")
    s.until("Settings").press("B")
    s.menu("card tests").until("Memory Card").shot("card_off").press("B")
    s.simple("firmware", "firmware").upload_prompt("A")
    s.until("msg Diagnostics sent", 20000).press("A")
    to_unlock(s).press("UP").press("A").until("Unlocked features").shot("on_again").press("B")
    s.until("Settings").press("B")
    s.menu("card tests").until("Memory Card").shot("card_on").press("B")
    return s.exit()


@check
def _(c):
    c.exit_ok()
    c.shot_text("on", r"Tester branch .*Unlocked features ON")
    c.shot_text("off", r"Off: nothing is asked or shown.*Unlocked features OFF")
    c.shot_text("dimmed", r"Turn Unlocked features on first")
    c.shot_text("card_off", r"File Check \(beta\)", present=False)
    c.shot_text("on_again", r"Tester branch .*Unlocked features ON")
    c.shot_text("card_on", r"File Check \(beta\)")
    sealed(c, want=["upload", "get update.txt"])
    hellos(c, 0)
    c.wifi(["on", "upload", "get update.txt", "off"])
    c.ok("unlocked_features=on" in settings_of(c), "settings.ini: on again")


@scenario("twl_unlock_opted_out", "twl", "dsi", card_twl, settings=None, args=BUILTIN + ["--unlock", ALL_UNLOCKED],
          desc="Whoever opts out of diagnostics at the first start is not asked about on the server either; it can "
               "be turned on on its own")
def _(s):
    s.consent("B")
    to_unlock(s.until("DS Medic")).shot("off").press("A").until("Unlocked features").shot("on").press("DOWN")
    s.press("A").until("msg Features unlocked", 20000).press("A").until("Unlocked features").press("B")
    s.until("Settings").press("B")
    return s.exit()


@check
def _(c):
    c.exit_ok()
    c.shot_text("off", r"Unlocked features OFF")
    c.shot_text("on", r"Unlocked features ON")
    hellos(c, 1)
    sealed(c, want=["get update.txt"])
    st = settings_of(c)
    c.ok("diagnostics=off" in st and "unlocked_features=on" in st, "settings.ini: diagnostics off, the other on")


@scenario("twl_unlock_old_server", "twl", "dsi", card_twl, settings=SETTINGS_ASKS, tester=ALL_UNLOCKED,
          args=BUILTIN + ["--unlock", ""],
          desc="A server that does not know the question: Check now says so, and everything stays as it was")
def _(s):
    check_now(s.boot()).until("msg Not checked", 20000).shot("not_checked").press("A").until("Unlocked features")
    s.press("B").until("Settings").press("B")
    s.menu("card tests").until("Memory Card").shot("card").press("B")
    return s.exit()


@check
def _(c):
    c.exit_ok()
    c.shot_text("not_checked", r"This server does not unlock features\. What is unlocked stays as it was")
    c.shot_text("card", r"File Check \(beta\)")
    c.card_text(KEPT.format(ID["dsi"]), r"^feature = ", count=8)


@scenario("twl_unlock_no_answer", "twl", "dsi", card_twl, settings=ASKS_AFTER_TESTS, tester=ALL_UNLOCKED,
          args=BUILTIN + ["--unlock", "none", "--hello-trouble", "silent"],
          desc="The report arrives, and then the server is silent: the report counts as sent, nobody hears of the "
               "question, and what is unlocked stays")
def _(s):
    s.boot().simple("firmware", "firmware").upload_prompt("A")
    s.until("msg Diagnostics sent", 40000).shot("sent").press("A")
    s.menu("card tests").until("Memory Card").shot("card").press("B")
    return s.exit()


@check
def _(c):
    c.exit_ok()
    sealed(c, want=["upload", "get update.txt"])
    hellos(c, 1)
    c.shot_text("sent", r"unlocked|did not answer", present=False)
    c.shot_text("card", r"File Check \(beta\)")


# ---- nobody can make themselves a tester ---------------------------------------------------------

def nothing_unlocked(s, more=""):
    """Looks at a menu and at the settings, where the features would be."""
    s.boot().menu("card tests").until("Memory Card").shot("card" + more).press("B")
    to_unlock(s).shot("list" + more).press("B").until("Settings").press("B")
    return s


def check_nothing(c, more="", run=None):
    c.shot_text("card" + more, r"\(beta\)", present=False, run=run)
    c.shot_text("list" + more, r"Unlocked on this console Nothing at the moment", run=run)


def _by_hand(ctx):
    real = unlocked_txt("history", ID["dsi"], SERIAL)
    put(ctx["card"], KEPT.format(ID["dsi"]), real.replace(b"feature = ", b"feature = files\nfeature = "))


@scenario("twl_tester_by_hand", "twl", "dsi", card_twl, prep=_by_hand,
          settings=SETTINGS_ASKS + f"tester=yes\r\nunlocked={ALL_UNLOCKED}\r\n", args=BUILTIN + ["--unlock", "none"],
          desc="The lines that made a tester up to DS Medic 1.4, and one feature more written into the signed file: "
               "nothing is unlocked, and the file is gone after the server was asked")
def _(s):
    nothing_unlocked(s)
    check_now(s).until("msg Checked", 20000).shot("asked").press("A").until("Unlocked features").press("B")
    s.until("Settings").press("B")
    return s.exit()


@check
def _(c):
    c.exit_ok()
    check_nothing(c)
    c.shot_text("asked", r"Nothing is unlocked for this console at the moment")
    kept(c, None)


OTHER_ID, OTHER_SERIAL = device_id("00:09:BF:65:43:21", 0x57), "TW9876543210"


def _another_dsi(ctx):
    theirs = unlocked_txt(ALL_UNLOCKED, OTHER_ID, OTHER_SERIAL)
    put(ctx["card"], KEPT.format(OTHER_ID), theirs)
    put(ctx["card"], KEPT.format(ID["dsi"]), theirs)


@scenario("twl_tester_other_dsi", "twl", "dsi", card_twl, settings=SETTINGS_ASKS, prep=_another_dsi,
          args2=BUILTIN + ["--unlock", "files"],
          desc="The card of a tester's DSi in another DSi: nothing is unlocked, also when the file gets this console's "
               "name, and also when only the serial number is another one. Once the server has unlocked something for "
               "this DSi, too, each has a file of its own")
def _(s):
    return nothing_unlocked(s).exit()


@between
def _(ctx):
    put(ctx["card"], KEPT.format(ID["dsi"]), unlocked_txt(ALL_UNLOCKED, ID["dsi"], OTHER_SERIAL))


@second_start
def _(s):
    nothing_unlocked(s, "_2")
    check_now(s).until("msg Features unlocked", 20000).press("A").until("Unlocked features").shot("list_3")
    s.press("DOWN").press("A").until("ask Serial number and ID").shot("who").press("B").until("Unlocked features").press("B")
    s.until("Settings").press("B")
    return s.exit()


@check
def _(c):
    c.exit_ok()
    check_nothing(c, run=c.r.first)
    check_nothing(c, "_2")
    c.shot_text("who", rf"Serial number: {SERIAL} DS Medic ID: {ID['dsi']} .*only on this console and card")
    c.shot_text("list_3", r"File Check")
    kept(c, "files")
    c.card_text(KEPT.format(OTHER_ID), r"^feature = ", count=8)


@scenario("twl_unlock_not_signed", "twl", "dsi", card_twl, settings=SETTINGS_ASKS,
          args=BUILTIN + ["--builtin-sign-key", public_key(bytes([8] * 32)), "--unlock", "files"],
          desc="An answer that somebody else than the DS Medic server has signed: it does not count")
def _(s):
    check_now(s.boot()).until("msg Not checked", 20000).shot("not_checked").press("A").until("Unlocked features")
    s.shot("list").press("B").until("Settings").press("B")
    return s.exit()


@check
def _(c):
    c.exit_ok()
    c.shot_text("not_checked", r"The server's answer could not be read\. What is unlocked stays as it was")
    c.shot_text("list", r"Unlocked on this console Nothing at the moment")
    kept(c, None)


@scenario("twl_unlock_partly_signed", "twl", "dsi", card_twl, settings=SETTINGS_ASKS,
          args=BUILTIN + ["--unlock", "files", "--unlock-unsigned", "history"],
          desc="An answer with one more feature behind the signature: only what is signed counts")
def _(s):
    check_now(s.boot()).until("msg Features unlocked", 20000).shot("unlocked").press("A").until("Unlocked features")
    s.press("B").until("Settings").press("B")
    return s.exit()


@check
def _(c):
    c.exit_ok()
    c.shot_text("unlocked", r"New for this console: . File Check, in All Tests > Card")
    c.shot_text("unlocked", r"Health History", present=False)
    kept(c, "files")


@scenario("twl_unlock_own_server", "twl", "dsi", card_twl, tester=ALL_UNLOCKED, args=["--unlock", ALL_UNLOCKED],
          settings=SETTINGS_ASKS + f"server=http://diag.example/\r\nserver_key={SERVER_KEY}\r\n",
          desc="A server of the user's own unlocks nothing, and is not told which console this is")
def _(s):
    nothing_unlocked(s)
    check_now(s).until("msg Unlocked features").shot("no_server").press("A").until("Unlocked features").press("B")
    s.until("Settings").press("B")
    return s.exit()


@check
def _(c):
    c.exit_ok()
    check_nothing(c)
    c.shot_text("no_server", r"Features are only unlocked by the DS Medic server, and DSMedic/settings\.ini names "
                             r"another one\..*nobody to ask")
    hellos(c, 0)
    c.wifi([])


@scenario("pico_dslite_unlock", "pico", "dslite", card_pico, basic=True, settings=SETTINGS_ASKS,
          args=BUILTIN + ["--unlock", "files"],
          desc="A DS Lite: no program can read its serial number, so it goes by its DS Medic ID, and DS Medic says so")
def _(s):
    to_unlock(s.boot()).press("DOWN").press("DOWN").press("A").until("ask Serial number and ID").shot("who")
    s.press("A").wait(5).shot("qr").press("B").until("Unlocked features").press("UP").press("A")
    s.until("msg Features unlocked", 20000).shot("come").press("A").until("Unlocked features").press("B")
    s.until("Settings").press("B")
    s.menu("card tests").until("Memory Card").shot("card").press("B")
    return s.exit()


@check
def _(c):
    c.exit_ok()
    c.shot_text("who", r"DS Medic ID: [0-9A-F]{4}(-[0-9A-F]{4}){3} .*on the label only")
    c.shot_text("who", r"Serial number: ", present=False)
    c.shot_text("come", r"File Check, in All Tests")
    c.shot_text("card", r"File Check \(beta\)")
    kept(c, "files", "dslite")
    q = hellos(c, 1)
    c.ok(q and sorted(q[0]) == ["branch", "edition", "token", "version"] and q[0]["edition"] == "dspico",
         "no serial number, and the DSpico build")


@scenario("twl_unlock_message", "twl", "dsi", card_twl, settings=ASKS_AFTER_TESTS,
          args=BUILTIN + ["--unlock", "none", "--says", "12|Hello|One."],
          args2=BUILTIN + ["--unlock", "none", "--says", "12|Hello|One."],
          desc="A message from the admin page is shown once, also after the next start; the next one has a higher "
               "number, and is shown")
def _(s):
    s.boot().simple("firmware", "firmware").upload_prompt("A")
    s.until("msg Diagnostics sent", 20000).press("A").until("msg Hello").shot("first").press("A")
    s.send_now().until("msg Diagnostics sent", 20000).press("A").until("DS Medic").shot("quiet")
    return s.exit()


@second_start
def _(s):
    s.boot().simple("firmware", "firmware").upload_prompt("A")
    s.until("msg Diagnostics sent", 20000).press("A").until("Chips & Memory").shot("quiet")
    s.add("says 13|News|Two.")
    s.send_now().until("msg Diagnostics sent", 20000).press("A").until("msg News").shot("second").press("A")
    return s.exit()


@check
def _(c):
    c.exit_ok()
    first = c.r.first
    c.shot_text("first", r"One\.", run=first)
    c.shot_text("quiet", r"Hello", present=False, run=first)
    c.shot_text("quiet", r"Hello", present=False)
    c.shot_text("second", r"News Two\.")
    hellos(c, 2, run=first)
    hellos(c, 2)
    c.ok("last_message=13" in settings_of(c), "settings.ini: the newest message that was shown")


# ---- asking to be a tester -----------------------------------------------------------------------

def tester_request(s, name="", words=""):
    """Settings > Ask to be a tester, up to the question whether to send it."""
    s.setting("tester").until("ask Ask to be a tester").shot("intro").press("A").until("keyboard")
    kb_tap(kb_type(s, name), KB_DONE)
    s.until("keyboard")
    kb_tap(kb_type(s, words), KB_DONE)
    return s.until("ask Ask to be a tester")


def request_of(c, body):
    """The lines of a request to be a tester: {name: value}."""
    return dict(line.split(" = ", 1) for line in body.decode().splitlines() if " = " in line)


@scenario("twl_tester_ask", "twl", "dsi", card_twl, settings=None, args=BUILTIN + ["--unlock", "none"],
          desc="Ask to be a tester, on a console that opted out at the first start: a name and a few words are typed, "
               "all that goes out is shown, and unlocked features are turned on, because the answer comes with them")
def _(s):
    s.consent("B")
    tester_request(s, "Sam", "DSi XL and a DSpico").shot("review").press("A")
    s.until("msg Thank you!", 20000).shot("thanks").press("A").until("Settings").shot("sent").press("B")
    return s.exit()


@check
def _(c):
    c.exit_ok()
    c.shot_text("intro", r"Testers get new tools and versions before everybody else")
    c.shot_text("intro", r"This also turns on Unlocked features")
    c.shot_text("review", r"Only the people who run it can read it")
    c.shot_text("thanks", r"The answer comes as a message in DS Medic")
    c.shot_text("sent", r"Ask to be a tester sent")
    req = sealed(c, want=["apply", "get update.txt"])
    q = request_of(c, req[0][1]) if req else {}
    c.ok(sorted(q) == ["branch", "edition", "model", "name", "number", "serial", "text", "token", "version"],
         f"the request says who the console is, and what was typed ({sorted(q)})")
    c.ok((q.get("name"), q.get("text"), q.get("number")) == ("Sam", "DSi XL and a DSpico", SERIAL), f"as typed ({q})")
    c.shot_text("review", r"Sam *DSi XL and a DSpico .*DS Medic ID: " + device_id_of(q.get("token", "")) +
                          r" *Serial number: " + SERIAL)
    c.wifi(["on", "apply", "hello", "get update.txt", "off"])
    st = settings_of(c)
    c.ok("diagnostics=off" in st and "unlocked_features=on" in st, "settings.ini: diagnostics off, unlocked features on")


@scenario("pico_tester_ask_refused", "pico", "dslite", card_pico, basic=True, settings=SETTINGS_ASKS,
          args=BUILTIN + ["--server-status", "409", "--server-says", "This console is on the testers' list already."],
          desc="The same on a DS Lite, which has no serial number to send. Without a name nothing happens; the server says "
               "no; what was typed is still there the next time")
def _(s):
    s.boot().setting("tester").until("ask Ask to be a tester").shot("intro").press("A").until("keyboard")
    kb_tap(s, KB_DONE)
    s.until("msg Ask to be a tester").shot("no_name").press("A").until("keyboard")
    kb_tap(kb_type(s, "Kim"), KB_DONE)
    s.until("keyboard")
    kb_tap(kb_type(s, "R4 and DSpico"), KB_DONE)
    s.until("ask Ask to be a tester").shot("review").press("A")
    s.until("msg Not sent", 20000).shot("refused").press("A").until("Settings").press("B")
    tester_request(s).shot("again").press("B").until("keyboard").press("SELECT").until("keyboard").press("SELECT")
    s.until("Settings").press("B")
    return s.exit()


@check
def _(c):
    c.exit_ok()
    c.shot_text("intro", r"turns on Unlocked features", present=False)  # they are on already
    c.shot_text("no_name", r"Please type a name first")
    for shot in ("review", "again"):
        c.shot_text(shot, rf"Kim *R4 and DSpico .*DS Medic ID: {ID['dslite']}")
        c.shot_text(shot, r"Serial number", present=False)
    c.shot_text("refused", r"This console is on the testers' list already\. *Nothing was sent")
    req = sealed(c)
    c.ok(req and req[0][0] == "apply" and "number" not in request_of(c, req[0][1]), "no serial number in the request")


QUESTION = r"Hi Sam! Which flashcart do you have?\n\nTo answer: Settings > Ask to be a tester."


@scenario("twl_tester_answer", "twl", "dsi", card_twl, settings=SETTINGS_ASKS,
          args=BUILTIN + ["--unlock", "none", "--says", "12?|About your request|" + QUESTION],
          desc="The server asks something about the request to be a tester, and the message has a button to answer it")
def _(s):
    check_now(s.boot()).until("ask About your request", 20000).shot("question").press("A")
    s.until("keyboard").shot("name")
    kb_tap(kb_type(s, "Sam"), KB_DONE)
    s.until("keyboard").shot("answer")
    kb_tap(kb_type(s, "R4 and DSpico"), KB_DONE)
    s.until("ask Ask to be a tester").press("A").until("msg Thank you!", 20000).press("A").until("Unlocked features")
    return s.press("B").until("Settings").press("B").exit()


@check
def _(c):
    c.exit_ok()
    c.shot_text("question", r"About your request *Hi Sam! Which flashcart do you have\? *To answer: Settings > Ask to be a tester")
    c.shot_text("question", r"Later.*Answer")
    c.shot_text("answer", r"Your answer")
    req = sealed(c)
    c.ok([x[0] for x in req if x[0] == "apply"] == ["apply"], "the answer is sent as a request")
    q = request_of(c, next((x[1] for x in req if x[0] == "apply"), b""))
    c.ok((q.get("name"), q.get("text")) == ("Sam", "R4 and DSpico"), f"as typed ({q.get('text')})")


@scenario("twl_tester_is_one", "twl", "dsi", card_twl, settings=SETTINGS_ASKS, tester=ALL_UNLOCKED, args=BUILTIN,
          args2=[],
          desc="A tester cannot ask again, and DS Medic says where the test versions are. Without the DS Medic server "
               "there is nobody to ask")
def _(s):
    s.boot().setting("tester").until("msg Ask to be a tester").shot("already").press("A").until("Settings").shot("settings")
    return s.press("B").exit()


@between
def _(ctx):
    os.remove(os.path.join(ctx["card"], KEPT.format(ID["dsi"])))


@second_start
def _(s):
    s.boot().setting("tester").until("msg Ask to be a tester").shot("nobody").press("A").until("Settings").press("B")
    return s.exit()


@check
def _(c):
    c.exit_ok()
    c.shot_text("already", r"This console is on the list of testers already", run=c.r.first)
    c.shot_text("settings", r"Ask to be a tester you are one", run=c.r.first)
    c.shot_text("nobody", r"On the website you can ask as well")


@scenario("twl_history", "twl", "dsi", card_twl, settings=SETTINGS_ASKS, tester=ALL_UNLOCKED, args=["--battery", "0x05"],
          prep=lambda ctx: put(ctx["card"], "DSMedic/history.csv",
                               b"date,check,parts\r\n"
                               b"2026-11-02 09:30,Quick,nand=PASS power=PASS setup=FAIL badblocks=1\r\n"
                               b"edited by hand, broken\r\n"
                               b"2026-12-01 18:15,Full,nand=FAIL power=PASS setup=WARN battery=\r\n"),
          desc="Health History: a stopped check adds nothing, a complete one is added; what changed since the "
               "check before, and deleting it all")
def _(s):
    s.boot().menu("history").until("Health History").shot("before").press("B")
    s.menu("quick").until("work").press("B").until("results", 200000).shot("stopped").press("B")
    s.menu("history").until("Health History").shot("not_stopped").press("B")
    s.quick_check().press("B")
    s.menu("history").until("Health History").shot("after").press("A").until("history").shot("entry").press("B")
    s.until("Health History").press("DOWN").shot("older").press("Y").until("ask Delete the history").press("B")
    s.until("Health History").press("Y").until("ask Delete the history").shot("sure").press("A")
    s.until("msg Health History").shot("empty").press("A")
    return s.exit()


@check
def _(c):
    c.exit_ok()
    two = r"2026-12-01 18:15 Full 2026-11-02 09:30 Quick "
    c.shot_text("before", r"Homebrew setup: Check this \(it was: Problem\) " + two)
    c.shot_text("not_stopped", two)
    c.shot_text("not_stopped", r"2026-12-20", present=False)
    c.shot_text("after", r"Quick Health Check 2026-12-20 10:0\d .*Internal memory: Good \(it was: Problem\).*" + two)
    c.shot_text("after", r"Bad blocks: 0 \(it was: 1\)")
    c.shot_text("entry", r"Internal memory: Good \(it was: Problem\) System settings: Good")
    c.shot_text("empty", r"There is nothing here yet")
    c.shot_text("empty", r"2026-12-01", present=False)
    c.file("DSMedic/history.csv", present=False)


def _files_to_check(ctx):
    whole = nds_image("DSMEDICNEW", "DSMN", 0x02, 0x20000)
    put(ctx["card"], "whole.nds", whole)
    put(ctx["card"], "copy/whole.nds", whole)
    put(ctx["card"], "copy/cut.nds", whole[:0x15000])
    put(ctx["card"], "notes.txt", b"hello\n")


@scenario("twl_file_check", "twl", "dsi", card_twl, settings=SETTINGS_ASKS, tester=ALL_UNLOCKED, prep=_files_to_check,
          desc="File Check: the checksums of a file, the same as on a PC; the same file in another folder is "
               "recognised, one that was cut off too; B goes one folder up, to where the cursor was")
def _(s):
    s.boot().menu("files").until("File Check").shot("root").press("DOWN")
    s.press("A").until("File Check").shot("folder").press("A").until("file").shot("cut").press("B")
    s.until("File Check").press("DOWN").press("A").until("file").shot("copy")
    s.press("RIGHT").shot("copy_end").press("B")
    s.until("File Check").press("B").until("File Check").shot("up")
    for _ in range(5):  # past the other folders, BOOT.NDS and nand.bin
        s.press("DOWN")
    s.shot("notes_chosen").press("A").until("file").shot("notes").press("RIGHT").shot("notes_end").press("Y").wait(5).shot("qr").press("B")
    s.until("file").press("B").until("File Check").press("DOWN").press("A").until("file").shot("whole").press("B")
    s.until("File Check").press("B")
    return s.exit()


@check
def _(c):
    c.exit_ok()
    whole = nds_image("DSMEDICNEW", "DSMN", 0x02, 0x20000)
    c.shot_text("cut", r"Name\S* cut\.nds")
    c.shot_text("cut", r"Check this .* Cut off: 45,056 bytes are missing ")
    c.shot_text("cut", r"Nothing is missing", present=False)
    c.shot_text("copy_end", r"Nothing is missing at the end")
    c.shot_text("whole", r"The same, byte for byte, as /copy/whole\.nds, which you checked before")
    c.shot_text("notes", r"Size\S* 6 bytes")
    sha1 = hashlib.sha1(b"hello\n").hexdigest()
    c.shot_text("notes_end", sha1[:20] + " " + sha1[20:])
    c.shot_text("notes", "%08x" % (zlib.crc32(b"hello\n") & 0xFFFFFFFF))
    qr = decode_qr(c, "qr")
    if qr is not None:
        c.ok(hashlib.sha256(b"hello\n").hexdigest() in qr, "the QR code holds the SHA-256")
    c.shot_text("up", r"copy A: open this folder ")
    c.ok(len(whole) == 0x20000, "the test file is whole")


@scenario("twl_tester_colours", "twl", "dsi", card_twl, settings=SETTINGS_ASKS, tester=ALL_UNLOCKED,
          desc="The two tester colours are at the end of the list of colours; the next start has the one chosen from "
               "the first frame")
def _(s):
    s.boot().setting("theme").until("Colours").press("UP").until("Colours").shot("last").press("UP")
    s.until("Colours").shot("aurora")
    s.press("A").until("Settings").shot("chosen").press("B")
    return s.exit()


@second_start
def _(s):
    s.until("splash").shot("splash")
    s.boot()
    return s.exit()


@check
def _(c):
    c.exit_ok()
    c.shot_text("last", r"Aurora Sunset|Sunset", run=c.r.first)
    c.accent("last", 28, run=c.r.first)
    c.accent("aurora", 318, run=c.r.first)
    c.shot_text("chosen", r"Colours Aurora", run=c.r.first)
    c.accent("splash", 165, tol=30)     # the logo is green with every palette
    c.accent("main_menu", 318)
    c.ok("theme=aurora" in settings_of(c), "settings.ini: theme=aurora")
