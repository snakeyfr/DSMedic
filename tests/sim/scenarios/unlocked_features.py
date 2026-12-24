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
from harness import check, scenario, second_start
from pictures import decode_qr
from pretend_server import (ALL_UNLOCKED, BUILTIN, NEW_VERSION, OLD_SELF, SELF_DSI, SERIAL, SETTINGS_ASKS,
                            SETTINGS_TESTER, check_update, hellos, sealed, serial_code, update_files,
                            update_server)
from steps import card_bytes, check_now, install_log, settings_of, to_unlock


@scenario("twl_unlock_check_now", "twl", "dsi", card_twl, settings=SETTINGS_ASKS,
          args=BUILTIN + ["--unlock", ALL_UNLOCKED, "--says", "12|Thank you for testing|Shown once.\\nReally."],
          desc="Settings > Unlocked features > Check now: the server has unlocked all of them for this console; "
               "DS Medic says which and where they are, shows the message once, and has them from then on, also "
               "after the next start without a connection")
def _(s):
    s.boot().menu("reports").until("Reports").shot("reports_before").press("B")
    s.simple("setup", "setup").menu("card").until("Memory Card").shot("card_before").press("B")
    check_now(s).until("msg Features unlocked", 20000).shot("come").press("A")
    s.until("msg Thank you for testing").shot("message").press("A").until("Unlocked features").shot("list")
    s.press("A").until("msg Checked", 20000).shot("same").press("A").until("Unlocked features").press("B")
    s.until("Settings").press("B")
    s.menu("reports").until("Reports").shot("reports_after").press("B")
    s.menu("card").until("Memory Card").shot("card_after").press("B")
    return s.exit()


@second_start
def _(s):
    s.boot().menu("card").until("Memory Card").shot("card_later").press("B")
    return s.exit()


@check
def _(c):
    c.exit_ok()
    first = c.r.first
    c.shot_text("reports_before", r"Health History", present=False, run=first)
    c.shot_text("card_before", r"File Check \(beta\)", present=False, run=first)
    for what in (r"Test versions, in Check for Updates", r"Health History, in Reports", r"File Check, in All Tests",
                 r"Tester colours, in Settings > Colours", r"You can turn them off in Settings"):
        c.shot_text("come", what, run=first)
    c.shot_text("message", r"A message from the makers of DS Medic .*Shown once\. Really\.", run=first)
    c.shot_text("same", r"Nothing has changed since the last time", run=first)
    c.shot_text("reports_after", r"Health History \(beta\)", run=first)
    c.shot_text("card_after", r"File Check \(beta\)", run=first)
    q = hellos(c, 2, run=first)
    for h in q:
        c.ok(h.get("version") == VERSION and h.get("edition") == "twl", "it says the version and the build")
        c.ok(re.fullmatch(r"[0-9a-f]{64}", h.get("token", "")) is not None, "its token")
        c.ok(h.get("serial") == serial_code(SERIAL), "and the code of its serial number, as the server makes it")
        c.ok(sorted(h) == ["edition", "serial", "token", "version"], f"and nothing else ({sorted(h)})")
    c.wifi(["on", "hello", "off", "on", "hello", "off"], run=first)
    sealed(c, run=first, want=[])
    c.shot_text("card_later", r"File Check \(beta\)")
    hellos(c, 0)      # nothing was online in the second start
    c.wifi([])
    st = settings_of(c)
    c.ok("tester=yes" in st and "unlocked=updates history files theme gamecard" in st and "last_message=12" in st,
         "settings.ini: tester, the features and the message that was shown")


@scenario("twl_unlock_along", "twl", "dsi", card_twl, settings=None, args=BUILTIN + ["--unlock", "history"],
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
    c.shot_text("come", r"Health History, in Reports")
    c.shot_text("come", r"File Check|Tester colours|Test versions", present=False)
    sealed(c, want=["upload"])
    q = hellos(c, 1)
    c.ok(q and q[0].get("serial") == serial_code(SERIAL), "the code of its serial number")
    c.wifi(["on", "upload", "hello", "off"])
    st = settings_of(c)
    c.ok("unlocked_features=on" in st and "unlocked=history\r" in st.replace("\n", "\r"), "settings.ini: on, history")


@scenario("twl_unlock_revoked", "twl", "dsi", card_twl, settings=SETTINGS_TESTER + "theme=sunset\r\n",
          args=BUILTIN + ["--unlock", "none", "--tools", "{out}/server"], prep=update_server(SELF_DSI, version=VERSION),
          unlocked="files",
          desc="Taken back on the server: at the next check (here Check for Updates) they are gone from the menus "
               "and the colours are the console's again; the next start does not have them either")
def _(s):
    s.boot().menu("card").until("Memory Card").shot("card_before").press("B")
    check_update(s).until("msg Up to date", 20000).press("A")
    s.until("msg Unlocked features").shot("gone").press("A")
    s.until("DS Medic").shot("home_after").menu("card").until("Memory Card").shot("card_after").press("B")
    s.menu("reports").until("Reports").shot("reports_after").press("B")
    return s.exit()


@second_start
def _(s):
    s.boot().menu("card").until("Memory Card").shot("card_later").press("B")
    return s.exit()


@check
def _(c):
    c.exit_ok()
    first = c.r.first
    c.accent("main_menu", 28, run=first)                       # sunset, a colour for testers
    c.shot_text("card_before", r"File Check \(beta\)", run=first)
    for what in (r"Not unlocked for this console any more", r"Test versions", r"Health History", r"File Check",
                 r"Tester colours", r"Files that they made stay on the card"):
        c.shot_text("gone", what, run=first)
    c.shot_text("card_after", r"File Check \(beta\)", present=False, run=first)
    c.shot_text("reports_after", r"Health History", present=False, run=first)
    c.accent("home_after", 218, run=first)
    c.wifi(["on", "get update.txt", "hello", "off"], run=first)
    hellos(c, 1, run=first)
    c.shot_text("card_later", r"File Check \(beta\)", present=False)
    c.accent("main_menu", 218)
    st = settings_of(c)
    c.ok("tester=no" in st and re.search(r"^unlocked=\s*$", st, re.M), "settings.ini: no tester, nothing unlocked")


@scenario("twl_unlock_off", "twl", "dsi", card_twl, settings=SETTINGS_TESTER.replace("ask_after_tests=off",
                                                                                     "ask_after_tests=on"),
          args=BUILTIN + ["--unlock", ALL_UNLOCKED],
          unlocked="files",
          desc="The setting: off, and the features are gone at once, nothing is asked while something else is sent, "
               "and Check now is dimmed; on again, and they are back")
def _(s):
    to_unlock(s.boot()).shot("on").press("A").until("Unlocked features").shot("off")
    s.press("DOWN").press("A").until("msg Check now").shot("dimmed").press("A").until("Unlocked features").press("B")
    s.until("Settings").press("B")
    s.menu("card").until("Memory Card").shot("card_off").press("B")
    s.simple("firmware", "firmware").upload_prompt("A")
    s.until("msg Diagnostics sent", 20000).press("A")
    to_unlock(s).press("UP").press("A").until("Unlocked features").shot("on_again").press("B")
    s.until("Settings").press("B")
    s.menu("card").until("Memory Card").shot("card_on").press("B")
    return s.exit()


@check
def _(c):
    c.exit_ok()
    c.shot_text("on", r"Test versions .*Unlocked features: ON")
    c.shot_text("off", r"Off: nothing is asked or shown.*Unlocked features: OFF")
    c.shot_text("dimmed", r"Turn Unlocked features on first")
    c.shot_text("card_off", r"File Check \(beta\)", present=False)
    c.shot_text("on_again", r"Test versions .*Unlocked features: ON")
    c.shot_text("card_on", r"File Check \(beta\)")
    sealed(c, want=["upload"])
    hellos(c, 0)
    c.wifi(["on", "upload", "off"])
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
    c.shot_text("off", r"Unlocked features: OFF")
    c.shot_text("on", r"Unlocked features: ON")
    hellos(c, 1)
    sealed(c, want=[])
    st = settings_of(c)
    c.ok("diagnostics=off" in st and "unlocked_features=on" in st, "settings.ini: diagnostics off, the other on")


@scenario("twl_unlock_old_server", "twl", "dsi", card_twl, settings=SETTINGS_TESTER, args=BUILTIN + ["--unlock", ""],
          unlocked="files",
          desc="A server that does not know the question: Check now says so, and everything stays as it was")
def _(s):
    check_now(s.boot()).until("msg Not checked", 20000).shot("not_checked").press("A").until("Unlocked features")
    s.press("B").until("Settings").press("B")
    s.menu("card").until("Memory Card").shot("card").press("B")
    return s.exit()


@check
def _(c):
    c.exit_ok()
    c.shot_text("not_checked", r"This server does not unlock features\. What is unlocked stays as it was")
    c.shot_text("card", r"File Check \(beta\)")
    c.ok("unlocked=updates history files theme gamecard" in settings_of(c), "settings.ini: as before")


@scenario("twl_unlock_no_answer", "twl", "dsi", card_twl,
          settings=SETTINGS_TESTER.replace("ask_after_tests=off", "ask_after_tests=on"),
          args=BUILTIN + ["--unlock", "none", "--hello-trouble", "silent"],
          unlocked="files",
          desc="The report arrives, and then the server is silent: the report counts as sent, nobody hears of the "
               "question, and what is unlocked stays")
def _(s):
    s.boot().simple("firmware", "firmware").upload_prompt("A")
    s.until("msg Diagnostics sent", 40000).shot("sent").press("A")
    s.menu("card").until("Memory Card").shot("card").press("B")
    return s.exit()


@check
def _(c):
    c.exit_ok()
    sealed(c, want=["upload"])
    hellos(c, 1)
    c.shot_text("sent", r"unlocked|did not answer", present=False)
    c.shot_text("card", r"File Check \(beta\)")


@scenario("pico_dslite_unlock", "pico", "dslite", card_pico, basic=True, settings=SETTINGS_ASKS,
          args=BUILTIN + ["--unlock", "files"],
          desc="A DS Lite: no program can read its serial number, so it goes by its DS Medic ID, and DS Medic says so")
def _(s):
    to_unlock(s.boot()).press("DOWN").press("DOWN").press("A").until("ask Serial number and ID").shot("who")
    s.press("A").wait(5).shot("qr").press("B").until("Unlocked features").press("UP").press("A")
    s.until("msg Features unlocked", 20000).shot("come").press("A").until("Unlocked features").press("B")
    s.until("Settings").press("B")
    s.menu("card").until("Memory Card").shot("card").press("B")
    return s.exit()


@check
def _(c):
    c.exit_ok()
    c.shot_text("who", r"DS Medic ID: [0-9A-F]{4}(-[0-9A-F]{4}){3} .*on the label only")
    c.shot_text("who", r"Serial number: ", present=False)
    c.shot_text("come", r"File Check, in All Tests")
    c.shot_text("card", r"File Check \(beta\)")
    q = hellos(c, 1)
    c.ok(q and sorted(q[0]) == ["edition", "token", "version"] and q[0]["edition"] == "dspico",
         "no serial number, and the DSpico build")


@scenario("twl_unlock_message", "twl", "dsi", card_twl,
          settings=SETTINGS_ASKS.replace("ask_after_tests=off", "ask_after_tests=on"),
          args=BUILTIN + ["--unlock", "none", "--says", "12|Hello|One."],
          args2=BUILTIN + ["--unlock", "none", "--says", "12|Hello|One."],
          desc="A message from the admin page is shown once, also after the next start; the next one has a higher "
               "number, and is shown")
def _(s):
    s.boot().simple("firmware", "firmware").upload_prompt("A")
    s.until("msg Diagnostics sent", 20000).press("A").until("msg Hello").shot("first").press("A")
    s.simple("firmware", "firmware").upload_prompt("A")
    s.until("msg Diagnostics sent", 20000).press("A").until("System").shot("quiet")
    return s.exit()


@second_start
def _(s):
    s.boot().simple("firmware", "firmware").upload_prompt("A")
    s.until("msg Diagnostics sent", 20000).press("A").until("System").shot("quiet")
    s.add("says 13|News|Two.")
    s.menu("firmware").until("firmware").press("B").upload_prompt("A")
    s.until("msg Diagnostics sent", 20000).press("A").until("msg News").shot("second").press("A")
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


def test_version_server(ctx):
    """The server has this version for everyone, and a test version for testers."""
    update_server(SELF_DSI, version=VERSION)(ctx)
    p = os.path.join(ctx["out"], "server", "update.txt")
    text = open(p, encoding="utf-8").read()
    put(ctx["out"], "server/update_test.txt",
        text.replace(f"version = {VERSION}", f"version = {NEW_VERSION}").replace("\ndate =", "\ntest = yes\ndate =")
        .encode())


@scenario("twl_test_version", "twl", "dsi", card_twl, settings=SETTINGS_TESTER, prep=test_version_server,
          args=BUILTIN + ["--unlock", "updates", "--tools", "{out}/server"],
          unlocked="files",
          desc="A tester's Check for Updates offers the test version, says that it is one, and installs it; the "
               "server is told the edition and version, as for every update")
def _(s):
    s.boot()
    check_update(s).until("ask3 Test version available", 20000).shot("offer").press("A")
    s.until("msg Updated", 20000).shot("updated").press("A").until("msg Unlocked features").press("A")
    return s.exit()


@check
def _(c):
    c.exit_ok()
    c.shot_text("offer", r"DS Medic 9\.9\.0 is a test version, only for testers so far\. You have " + re.escape(VERSION))
    c.shot_text("updated", r"is installed at /_nds/DSMedic\.nds and checked")
    c.ok(card_bytes(c, SELF_DSI) == update_files()["twl"], "the card's DS Medic is the test version")
    c.ok(card_bytes(c, SELF_DSI + ".bak") == OLD_SELF, "the old copy is kept as DSMedic.nds.bak")
    log = install_log(c)
    c.ok(re.search(r"dsmedic 9\.9\.0 -> /_nds/DSMedic\.nds: installed", log), "install_log.txt: installed")
    c.ok("dsmedic 9.9.0 -> test version: only for testers so far" in log, "install_log.txt: a test version")
    req = sealed(c, want=["get update.txt", "GET /update/DSMedic_TWL.nds", "updated"])
    c.ok(req and b"token = " in req[0][1] and serial_code(SERIAL).encode() in req[0][1] and
         SERIAL.encode() not in req[0][1], "the question for the list says who asks, with the code of the number")


def _is_test_version(ctx):
    update_server(SELF_DSI, version="1.0.9")(ctx)
    put(ctx["card"], "DSMedic/install_log.txt",
        f"2026-12-22 10:00  dsmedic {VERSION} -> /_nds/DSMedic.nds: installed\r\n"
        f"2026-12-22 10:00  dsmedic {VERSION} -> download counter: told\r\n"
        f"2026-12-22 10:00  dsmedic {VERSION} -> test version: only for testers so far\r\n".encode())


@scenario("twl_test_version_back", "twl", "dsi", card_twl, settings=SETTINGS_TESTER, prep=_is_test_version,
          args=BUILTIN + ["--unlock", "none", "--tools", "{out}/server"],
          unlocked="files",
          desc="This copy is a test version that was taken back: Check for Updates puts the newest one for everyone "
               "back, and that does not count as an update")
def _(s):
    s.boot()
    check_update(s).until("ask3 Test version", 20000).shot("offer").press("A")
    s.until("msg Updated", 20000).shot("back").press("A").until("msg Unlocked features").press("A")
    return s.exit()


@check
def _(c):
    c.exit_ok()
    c.shot_text("offer", r"You have DS Medic " + re.escape(VERSION) + r", a test version\. The newest one for "
                         r"everyone is 1\.0\.9")
    c.shot_text("offer", r"A: Go back")
    c.ok(card_bytes(c, SELF_DSI) == update_files()["twl"], "the card's DS Medic is the one for everyone")
    c.ok(card_bytes(c, SELF_DSI + ".bak") == OLD_SELF, "the test version is kept as DSMedic.nds.bak")
    c.ok(re.search(r"dsmedic 1\.0\.9 -> /_nds/DSMedic\.nds: put back", install_log(c)), "install_log.txt: put back")
    sealed(c, want=["get update.txt", "GET /update/DSMedic_TWL.nds"])      # not counted


@scenario("twl_history", "twl", "dsi", card_twl, settings=SETTINGS_TESTER, args=["--battery", "0x05"],
          prep=lambda ctx: put(ctx["card"], "DSMedic/history.csv",
                               b"date,check,parts\r\n"
                               b"2026-11-02 09:30,Quick,nand=PASS power=PASS\r\n"
                               b"edited by hand, broken\r\n"
                               b"2026-12-01 18:15,Full,nand=FAIL power=PASS battery=\r\n"),
          unlocked="files",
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
    c.shot_text("before", r"Health History 1/2 . 2026-12-01 18:15 +Full . 2026-11-02 09:30 +Quick ")
    c.shot_text("not_stopped", r"Health History 1/2 ")
    c.shot_text("after", r"Quick Health Check 2026-12-20 10:0\d .*Internal memory: Good \(it was: Problem\).*Health History 1/3")
    c.shot_text("entry", r"Internal memory: Good \(it was: Problem\) . System settings: Good")
    c.shot_text("empty", r"There is nothing here yet")
    c.shot_text("empty", r"2026-12-01", present=False)
    c.file("DSMedic/history.csv", present=False)


def _files_to_check(ctx):
    whole = nds_image("DSMEDICNEW", "DSMN", 0x02, 0x20000)
    put(ctx["card"], "whole.nds", whole)
    put(ctx["card"], "copy/whole.nds", whole)
    put(ctx["card"], "copy/cut.nds", whole[:0x15000])
    put(ctx["card"], "notes.txt", b"hello\n")


@scenario("twl_file_check", "twl", "dsi", card_twl, settings=SETTINGS_TESTER, prep=_files_to_check,
          unlocked="files",
          desc="File Check: the checksums of a file, the same as on a PC; the same file in another folder is "
               "recognised, one that was cut off too; B goes one folder up, to where the cursor was")
def _(s):
    s.boot().menu("files").until("File Check").shot("root").press("DOWN")
    s.press("A").until("File Check").shot("folder").press("A").until("file").shot("cut").press("B")
    s.until("File Check").press("DOWN").press("A").until("file").shot("copy").press("B")
    s.until("File Check").press("B").until("File Check").shot("up")
    for _ in range(5):  # past the other folders, BOOT.NDS and nand.bin
        s.press("DOWN")
    s.shot("notes_chosen").press("A").until("file").shot("notes").press("Y").wait(5).shot("qr").press("B")
    s.until("file").press("B").until("File Check").press("DOWN").press("A").until("file").shot("whole").press("B")
    s.until("File Check").press("B")
    return s.exit()


@check
def _(c):
    c.exit_ok()
    whole = nds_image("DSMEDICNEW", "DSMN", 0x02, 0x20000)
    c.shot_text("cut", r"Name\S* cut\.nds")
    c.shot_text("cut", r"Cut off: 45,056 bytes are missing at the end")
    c.shot_text("cut", r"Nothing is missing", present=False)
    c.shot_text("copy", r"Nothing is missing at the end")
    c.shot_text("whole", r"The same, byte for byte, as /copy/whole\.nds, which you checked before")
    c.shot_text("notes", r"Size\S* 6 bytes")
    sha1 = hashlib.sha1(b"hello\n").hexdigest()
    c.shot_text("notes", sha1[:20] + " " + sha1[20:])
    c.shot_text("notes", "%08x" % (zlib.crc32(b"hello\n") & 0xFFFFFFFF))
    qr = decode_qr(c, "qr")
    if qr is not None:
        c.ok(hashlib.sha256(b"hello\n").hexdigest() in qr, "the QR code holds the SHA-256")
    c.shot_text("up", r"copy A: open this folder .* 2/8 ")
    c.ok(len(whole) == 0x20000, "the test file is whole")


@scenario("twl_tester_colours", "twl", "dsi", card_twl, settings=SETTINGS_TESTER,
          unlocked="files",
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
    c.shot_text("chosen", r"Colours: Aurora", run=c.r.first)
    c.accent("splash", 318)
    c.accent("main_menu", 318)
    c.ok("theme=aurora" in settings_of(c), "settings.ini: theme=aurora")
