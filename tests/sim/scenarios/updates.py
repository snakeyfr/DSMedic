"""Check for Updates, and What's New after one.

SPDX-License-Identifier: MIT
"""
import re

from cards import card_pico, card_r4, card_twl, put
from config import VERSION
from harness import check, scenario, second_start
from pictures import decode_qr
from pretend_server import (OLD_SELF, SELF_DS, SELF_DSI, SETTINGS_SERVER, TOOLS_ARGS, check_tool_gets,
                            check_update, check_update_list, update_files, update_server, uploads)
from steps import card_bytes, install_log, settings_of


@scenario("twl_whats_new", "twl", "dsi", card_twl,
          settings="diagnostics=off\r\nask_after_tests=on\r\nlast_version=1.1.0\r\n",
          desc="Updated from 1.1.0: \"What's new\" once at the start, then the changelog from the menu")
def _(s):
    s.until("msg What's new in " + VERSION).shot("whats_new").press("A")
    s.until("msg What goes online").shot("goes_online").press("A")
    s.until("DS Medic").menu("changelog")
    s.until("changelog").shot("changelog")
    for _ in range(24):  # to the last page (paging stops there)
        s.press("RIGHT")
    s.shot("changelog_2").press("B")
    return s.exit()


@check
def _(c):
    c.exit_ok()
    c.shot_text("whats_new", r"Guesses are gone, such as the quick battery test")
    c.shot_text("whats_new", r"The full list: More > About > What's New / Changelog")
    c.shot_text("goes_online", r"DS Medic has its own server now\. What you send goes to it encrypted")
    c.shot_text("goes_online", r"An installed update is counted")
    c.shot_text("goes_online", r"unlocked", present=False)     # opted out of diagnostics: it does not look for any
    c.shot_text("changelog", r"Version " + re.escape(VERSION) + r", this one")
    c.shot_text("changelog", r"the scores out of 100")
    c.shot_text("changelog_2", r"Version 1\.0\.0 \(December 2026\)")
    st = settings_of(c)
    c.ok("last_version=" + VERSION in st, f"settings.ini: last_version={VERSION}")
    c.ok("diagnostics=off" in st, "settings.ini keeps diagnostics=off")


@scenario("twl_whats_new_from_130", "twl", "dsi", card_twl,
          settings="diagnostics=on\r\nask_after_tests=off\r\nlast_version=1.3.0\r\ntold_server=on\r\n",
          desc="Updated from 1.3.0, which had the server already: \"What's new\" says only what is new since then")
def _(s):
    s.until("msg What's new in " + VERSION).shot("whats_new").press("A")
    s.until("msg What goes online").shot("goes_online").press("A")
    s.until("DS Medic")
    return s.exit()


@check
def _(c):
    c.exit_ok()
    c.shot_text("whats_new", r"The full list: More > About > What's New / Changelog")
    c.shot_text("goes_online", r"looks for features unlocked for this console\. Settings > Unlocked features turns that off")
    c.shot_text("goes_online", r"An installed update is counted: only its version and build are sent")
    c.shot_text("goes_online", r"own server", present=False)
    c.ok("unlocked_features=on" in settings_of(c), "unlocked features: on, as diagnostics are")
    c.ok("last_version=" + VERSION in settings_of(c), f"settings.ini: last_version={VERSION}")


@scenario("pico_whats_new_from_131", "pico", "dslite", card_pico, basic=True,
          settings="diagnostics=on\r\nask_after_tests=off\r\nlast_version=1.3.1\r\ntold_server=on\r\n",
          desc="Updated from 1.3.1, on a DS Lite: \"What's new\" does not repeat what 1.3.1 said, nor what the Basic "
               "Health Check is")
def _(s):
    s.until("msg What's new in " + VERSION).shot("whats_new").press("A")
    s.until("msg What goes online").shot("goes_online").press("A").until("DS Medic")
    return s.exit()


@check
def _(c):
    c.exit_ok()
    c.shot_text("whats_new", r"The full list: More > About > What's New / Changelog")
    c.shot_text("goes_online", r"looks for features unlocked for this console")
    c.shot_text("goes_online", r"is counted", present=False)
    c.ok("last_version=" + VERSION in settings_of(c), f"settings.ini: last_version={VERSION}")


@scenario("pico_dslite_update_from_110", "pico", "dslite", card_pico, basic=True, settings=None,
          prep=lambda ctx: put(ctx["card"], "DSMedic/DSMedic_Report.txt", b"DS Medic 1.1.0 report\r\n"),
          args2=[],
          desc="Updated from 1.1.0, which had no settings file: the diagnostics question, then \"What's new\"; "
               "the next start shows neither")
def _(s):
    s.until("msg Basic Health Check").press("A")
    s.until("ask Diagnostics").press("B")
    s.until("msg What's new in " + VERSION).shot("whats_new").press("A")
    s.until("msg What goes online").press("A")
    s.until("DS Medic").shot("main_menu")
    return s.exit()


@second_start
def _(s):
    s.boot()
    return s.exit()


@check
def _(c):
    c.exit_ok()
    c.ok(c.r.first is not None and any("whats_new" in n for n in c.r.first.screens), "first start: What's new")
    c.ok(not any("whats_new" in n for n in c.r.screens), "second start: no What's new")
    st = settings_of(c)
    c.ok("diagnostics=off" in st and "last_version=" + VERSION in st, "settings.ini: opted out, version noted")


@scenario("twl_update_no_server", "twl", "dsi", card_twl,
          desc="Check for Updates with no DS Medic server: a QR code opens the releases page on the phone; "
               "nothing is sent")
def _(s):
    s.boot().menu("updates").until("ask Check for Updates").shot("no_server").press("A")
    s.until("qr").shot("releases_qr").press("B")
    s.until("DS Medic")
    return s.exit()


@check
def _(c):
    c.exit_ok()
    c.shot_text("no_server", r"This copy of DS Medic has no server built in")
    c.shot_text("no_server", r"Your phone can look for updates")
    c.shot_text("releases_qr", r"releases page")
    c.shot_text("releases_qr", r"This is " + re.escape(VERSION))
    text = decode_qr(c, "releases_qr")
    if text is not None:
        c.ok(text == "https://github.com/snakeyfr/DSMedic/releases", f"the QR code opens the releases page ({text!r})")
    c.ok(not uploads(c.r.dir), "nothing was sent")


@scenario("twl_update_install", "twl", "dsi", card_twl, settings=SETTINGS_SERVER, prep=update_server(SELF_DSI),
          args=TOOLS_ARGS,
          desc="Check for Updates: the server offers 9.9.0; what changed is shown, the TWiLight file is checked "
               "and put over the running copy (kept as .bak); checking again downloads nothing")
def _(s):
    s.boot()
    check_update(s).until("ask3 Update available", 20000).shot("update_available").press("A")
    s.until("msg Updated", 20000).shot("updated").press("A")
    check_update(s).until("ask3 Update available", 20000).press("A")
    s.until("msg Already downloaded", 20000).shot("already").press("A")
    return s.exit()


@check
def _(c):
    c.exit_ok()
    check_update_list(c)
    c.shot_text("update_available", r"What's new in 9\.9\.0")
    c.shot_text("update_available", r"Faster checks on big cards")
    c.shot_text("update_available", r"DS Medic 9\.9\.0 is out \(2027-01-15\)")
    c.shot_text("update_available", r"/_nds/DSMedic\.nds")
    c.shot_text("updated", r"is installed at /_nds/DSMedic\.nds and checked")
    c.shot_text("updated", r"Exit and start DS Medic again")
    c.ok(card_bytes(c, SELF_DSI) == update_files()["twl"], "the card's DS Medic is now the new TWiLight file")
    c.ok(card_bytes(c, SELF_DSI + ".bak") == OLD_SELF, "the old copy is kept as DSMedic.nds.bak")
    c.file(SELF_DSI + ".dmtmp", present=False)
    log = install_log(c)
    c.ok(re.search(r"dsmedic 9\.9\.0 -> /_nds/DSMedic\.nds: installed", log), "install_log.txt: installed")
    c.ok(re.search(r"dsmedic 9\.9\.0 -> /_nds/DSMedic\.nds: already there", log), "install_log.txt: already there")
    c.ok("counter" not in log, "a small server at home is not asked to count")
    check_tool_gets(c, ["update.txt", "update/DSMedic_TWL.nds", "update.txt"])
    c.wifi(["on", "get update.txt", "get update/DSMedic_TWL.nds", "off", "on", "get update.txt", "off"])


@scenario("twl_update_bad", "twl", "dsi", card_twl, settings=SETTINGS_SERVER, prep=update_server(SELF_DSI),
          args=TOOLS_ARGS + ["--tools-bad", "DSMedic_TWL.nds"],
          desc="Check for Updates: the download arrives damaged twice; its SHA-1 differs, so the running copy stays")
def _(s):
    s.boot()
    check_update(s).until("ask3 Update available", 20000).press("A")
    s.until("msg Not updated", 20000).shot("not_updated").press("A")
    return s.exit()


@check
def _(c):
    c.exit_ok()
    c.shot_text("not_updated", r"SHA-1 differs")
    c.shot_text("not_updated", r"this version of DS Medic stays")
    c.ok(card_bytes(c, SELF_DSI) == OLD_SELF, "the card's DS Medic is unchanged")
    c.file(SELF_DSI + ".bak", present=False)
    c.file(SELF_DSI + ".dmtmp", present=False)


@scenario("flash_dslite_update_save", "flash", "dslite", card_r4, basic=True, settings=SETTINGS_SERVER,
          prep=update_server(SELF_DS), args=TOOLS_ARGS,
          desc="Check for Updates on a flashcart: the Flashcart file is saved in DSMedic/Downloads (Y), the "
               "running copy is left alone")
def _(s):
    s.boot()
    check_update(s).until("ask3 Update available", 20000).shot("update_available").press("Y")
    s.until("msg Saved", 20000).shot("saved").press("A")
    return s.exit()


@check
def _(c):
    c.exit_ok()
    c.shot_text("update_available", r"/DSMedic\.nds")
    c.ok(card_bytes(c, "DSMedic/Downloads/DSMedic_Flashcart.nds") == update_files()["flashcart"],
         "DSMedic/Downloads/DSMedic_Flashcart.nds is the new Flashcart file")
    c.ok(card_bytes(c, SELF_DS) == OLD_SELF, "the running copy is unchanged")
    c.shot_text("saved", r"Copy it over your DS Medic file")
    check_tool_gets(c, ["update.txt", "update/DSMedic_Flashcart.nds"])


@scenario("twl_update_latest", "twl", "dsi", card_twl, settings=SETTINGS_SERVER,
          prep=update_server(SELF_DSI, version=VERSION), args=TOOLS_ARGS,
          desc="Check for Updates when the server has this version: up to date, nothing downloaded")
def _(s):
    s.boot()
    check_update(s).until("msg Up to date", 20000).shot("up_to_date").press("A")
    return s.exit()


@check
def _(c):
    c.exit_ok()
    check_update_list(c, VERSION)
    c.shot_text("up_to_date", r"You have the newest version: DS Medic " + re.escape(VERSION))
    c.ok(card_bytes(c, SELF_DSI) == OLD_SELF, "nothing changed")
    check_tool_gets(c, ["update.txt"])


@scenario("flash_dslite_update_no_file", "flash", "dslite", card_r4, basic=True, settings=SETTINGS_SERVER,
          prep=update_server(SELF_DS, editions=("twl",)), args=TOOLS_ARGS,
          desc="Check for Updates on a flashcart when the server only has the TWiLight file: says so")
def _(s):
    s.boot()
    check_update(s).until("msg No file for this build", 20000).shot("no_file").press("A")
    return s.exit()


@check
def _(c):
    c.exit_ok()
    check_update_list(c, n=1)
    c.shot_text("no_file", r"DS Medic 9\.9\.0 is out, but the server does not have its Flashcart build")
    c.ok(card_bytes(c, SELF_DS) == OLD_SELF, "nothing changed")


@scenario("twl_update_again", "twl", "dsi", card_twl, settings=SETTINGS_SERVER, prep=update_server(SELF_DSI),
          args=TOOLS_ARGS + ["--net-trouble", "refused,ok,cut,ok"],
          desc="Check for Updates: the server cannot be reached at first, then the download is cut off; each is "
               "tried again over the same connection, and the update is installed")
def _(s):
    s.boot()
    check_update(s).until("work again", 20000).wait(10).shot("again")
    s.until("ask3 Update available", 20000).press("A")
    s.until("work again", 20000).wait(10).shot("again_file")
    s.until("msg Updated", 20000).shot("updated").press("A")
    return s.exit()


@check
def _(c):
    c.exit_ok()
    c.shot_text("again", r"Trying again\.\.\.")
    c.shot_text("again_file", r"Trying again\.\.\.")
    c.shot_text("updated", r"is installed at /_nds/DSMedic\.nds and checked")
    c.wifi(["on", "no connection", "get update.txt: ok", "get update/DSMedic_TWL.nds: cut",
            "get update/DSMedic_TWL.nds: ok", "off"])
    c.ok(card_bytes(c, SELF_DSI) == update_files()["twl"], "the card's DS Medic is now the new TWiLight file")
    c.ok(card_bytes(c, SELF_DSI + ".bak") == OLD_SELF, "the old copy is kept")
    c.file(SELF_DSI + ".dmtmp", present=False)
    c.ok(install_log(c).count("DSMedic.nds: ") == 1, "install_log.txt has it once")


@scenario("pico_update_reconnect", "pico", "dslite", card_pico, basic=True, settings=SETTINGS_SERVER,
          prep=update_server(SELF_DS), args=TOOLS_ARGS + ["--net-trouble", "dead,ok,silent,ok"],
          desc="Check for Updates on a DSpico: nobody takes the connection, and later nobody answers; each time a "
               "new Wi-Fi connection helps. The answer to \"Update?\" takes longer than a minute: the connection "
               "does not wait that long")
def _(s):
    s.boot()
    check_update(s).until("ask3 Update available", 20000).wait(61 * 60).shot("waited").press("A")
    s.until("msg Updated", 20000).shot("updated").press("A")
    return s.exit()


@check
def _(c):
    c.exit_ok()
    c.shot_text("waited", r"DS Medic 9\.9\.0 is out")
    c.shot_text("updated", r"is installed at /DSMedic\.nds and checked")
    get = "get update/DSMedic_DSpico.nds: "
    c.wifi(["on", "no connection", "off", "on", "get update.txt: ok", "off", "on", get + "silent", "off", "on",
            get + "ok", "off"])
    c.ok(card_bytes(c, SELF_DS) == update_files()["dspico"], "the card's DS Medic is now the new DSpico file")


@scenario("twl_update_lid", "twl", "dsi", card_twl, settings=SETTINGS_SERVER, prep=update_server(SELF_DSI),
          args=TOOLS_ARGS,
          desc="Check for Updates: the lid is closed while DS Medic asks \"Update?\", which ends the connection; Update "
               "makes a new one. Checked again, \"Not now\" ends it at once")
def _(s):
    s.boot()
    check_update(s).until("ask3 Update available", 20000).add("lid close").wait(30).add("lid open").wait(5)
    s.press("A").until("msg Updated", 20000).press("A")
    check_update(s).until("ask3 Update available", 20000).press("B")
    return s.exit()


@check
def _(c):
    c.exit_ok()
    c.wifi(["on", "get update.txt", "off", "on", "get update/DSMedic_TWL.nds", "off", "on", "get update.txt", "off"])
    c.ok(card_bytes(c, SELF_DSI) == update_files()["twl"], "the card's DS Medic is now the new TWiLight file")


@scenario("twl_update_gives_up", "twl", "dsi", card_twl, settings=SETTINGS_SERVER, prep=update_server(SELF_DSI),
          args=TOOLS_ARGS + ["--net-trouble", "refused,refused,refused,name,name,silent,silent,busy,busy,refused"],
          desc="Check for Updates when nothing helps: the server cannot be reached, its name cannot be looked up, it "
               "does not answer, it has a problem; DS Medic says which it was. B stops the next try")
def _(s):
    s.boot()
    for shot in ("not_reached", "no_name", "no_answer", "busy"):
        check_update(s).until("ask No update information", 20000).shot(shot).press("B")
    check_update(s).until("work again", 20000).press("B").until("msg Cancelled", 200).shot("cancelled").press("A")
    return s.exit()


@check
def _(c):
    c.exit_ok()
    c.shot_text("not_reached", r"The DS Medic server could not be reached\. Nothing was downloaded")
    c.shot_text("no_name", r"The DS Medic server's address could not be looked up \(DNS\)\.")
    c.shot_text("no_answer", r"The DS Medic server did not answer\.")
    c.shot_text("busy", r"The server has a problem right now \(error 503\)")
    c.shot_text("cancelled", r"Nothing was downloaded")
    c.wifi(["on", "no connection", "no connection", "off", "on", "no connection", "off"] +
           ["on", "no name", "off", "on", "no name", "off"] +
           ["on", "get update.txt: silent", "off", "on", "get update.txt: silent", "off"] +
           ["on", "get update.txt: busy", "get update.txt: busy", "off", "on", "no connection", "off"])
    c.ok(card_bytes(c, SELF_DSI) == OLD_SELF, "the card's DS Medic is unchanged")
