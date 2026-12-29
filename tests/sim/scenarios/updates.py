"""More > Updates with its branches, and What's New after an update.

SPDX-License-Identifier: MIT
"""
import re

from cards import card_pico, card_r4, card_twl, put
from config import RELEASED_AS, VERSION
from harness import check, scenario, second_start
from pictures import decode_qr
from pretend_server import (BUILTIN, OLD_SELF, SELF_DS, SELF_DSI, SETTINGS_ASKS, SETTINGS_ON, SETTINGS_SERVER, TOOLS_ARGS,
                            check_tool_gets, check_update, check_update_list, hellos, sealed, update_files, update_server,
                            uploads)
from signing import ALL_UNLOCKED, SERIAL, serial_code
from steps import card_bytes, install_log, settings_of


@scenario("twl_whats_new", "twl", "dsi", card_twl,
          settings="diagnostics=off\r\nask_after_tests=on\r\nlast_version=1.1.0\r\n",
          desc="Updated from 1.1.0: \"What's new\" once at the start, then the changelog from the menu")
def _(s):
    s.news()
    s.until("DS Medic").menu("changelog")
    s.until("changelog").shot("changelog").press("RIGHT").press("RIGHT").shot("third_page")
    for _ in range(140):  # to the last page (paging stops there)
        s.press("RIGHT")
    s.shot("changelog_2").press("B")
    return s.exit()


@check
def _(c):
    c.exit_ok()
    c.shot_text("whats_new", r"A completely new look\. .* NAND Health counts bad blocks\.")
    c.shot_text("whats_new", r"The full list is in More > About")
    c.shot_text("goes_online", r"DS Medic has its own server now\. What you send goes to it encrypted")
    c.shot_text("goes_online", r"An installed update is counted")
    c.shot_text("goes_online", r"unlocked", present=False)     # opted out of diagnostics: it does not look for any
    c.shot_text("changelog", r"Version " + re.escape(RELEASED_AS) + r", this one")
    c.ok("theme=ocean" in settings_of(c), "the new colours take the place of those that everybody started with")
    c.shot_text("third_page", r"Live Monitor: battery, charger, clock")
    c.shot_text("changelog_2", r"Two editions: TWiLight Menu\+\+ and the DSpico flashcart")
    st = settings_of(c)
    c.ok("last_version=" + VERSION in st, f"settings.ini: last_version={VERSION}")
    c.ok("diagnostics=off" in st, "settings.ini keeps diagnostics=off")


def colours_after_update(before, after, desc):
    @scenario(f"twl_{before}_after_update", "twl", "dsi", card_twl,
              settings=f"diagnostics=off\r\ntheme={before}\r\nlast_version=1.5.0\r\ntold_server=on\r\n", desc=desc)
    def _(s):
        s.news(online=False).until("DS Medic")
        return s.exit()

    @check
    def _(c):
        c.exit_ok()
        c.ok(f"theme={after}" in settings_of(c), f"settings.ini: theme={after}")


colours_after_update("mint", "ocean", "Updated from 1.5.0 with the colours it started with: the new ones take their place")
colours_after_update("rose", "rose", "Updated from 1.5.0 with colours that somebody chose: they stay")


@scenario("twl_whats_new_from_130", "twl", "dsi", card_twl,
          settings="diagnostics=on\r\nask_after_tests=off\r\nlast_version=1.3.0\r\ntold_server=on\r\n",
          desc="Updated from 1.3.0, which had the server already: \"What's new\" says only what is new since then")
def _(s):
    s.news()
    s.until("DS Medic")
    return s.exit()


@check
def _(c):
    c.exit_ok()
    c.shot_text("whats_new", r"The full list is in More > About")
    c.shot_text("goes_online", r"looks for features unlocked for this console\. Settings > Unlocked features turns that off")
    c.shot_text("goes_online", r"An installed update is counted: only its version and build are sent")
    c.shot_text("goes_online", r"own server", present=False)
    c.ok("unlocked_features=on" in settings_of(c), "unlocked features: on, as diagnostics are")
    c.ok("last_version=" + VERSION in settings_of(c), f"settings.ini: last_version={VERSION}")


@scenario("twl_whats_new_from_140", "twl", "dsi", card_twl,
          settings="diagnostics=on\r\nask_after_tests=off\r\nunlocked_features=on\r\nlast_version=1.4.0.2\r\ntold_server=on\r\n",
          desc="Updated from 1.4.0: \"What's new\" has only what came after it, and nothing new goes online")
def _(s):
    s.news(online=False, thorough="A").setting("thorough", False).shot("settings").press("B")
    return s.exit()


@check
def _(c):
    c.exit_ok()
    c.shot_text("whats_new", r"A completely new look\. .* NAND Health counts bad blocks\.")
    c.shot_text("ask_thorough", r"walk through every folder, follow every file and verify every installed title")
    c.shot_text("ask_thorough", r"Turn on A Don't ask again Y Not now B")
    c.shot_text("settings", r"Thorough checks ON")
    st = settings_of(c)
    c.ok("last_version=" + VERSION in st and "thorough=on" in st, f"settings.ini: last_version={VERSION}, thorough=on")


@scenario("twl_whats_new_tester", "twl", "dsi", card_twl,
          settings="diagnostics=on\r\nask_after_tests=off\r\nunlocked_features=on\r\nlast_version=1.4.1.1\r\n"
                   "tester=yes\r\nunlocked=updates files\r\n",
          desc="Updated from 1.4.1 on a tester's console: what that version wrote into the settings unlocks nothing any "
               "more, and DS Medic says once how the features come back")
def _(s):
    s.until("msg What's new in " + RELEASED_AS).press("A")
    s.until("msg Unlocked features").shot("testers").press("A").until("ask3 Thorough checks").press("B").until("DS Medic")
    s.menu("card tests").until("Memory Card").shot("card").press("B")
    return s.exit()


@second_start
def _(s):
    return s.boot().exit()


@check
def _(c):
    c.exit_ok()
    c.shot_text("testers", r"To get your features back, go online once: *Settings > Unlocked features > Check now",
                run=c.r.first)
    c.shot_text("card", r"\(beta\)", present=False, run=c.r.first)
    c.ok("unlocked=" not in settings_of(c), "settings.ini has no unlocked features any more")


@scenario("pico_whats_new_from_131", "pico", "dslite", card_pico, basic=True,
          settings="diagnostics=on\r\nask_after_tests=off\r\nlast_version=1.3.1\r\ntold_server=on\r\n",
          desc="Updated from 1.3.1, on a DS Lite: \"What's new\" does not repeat what 1.3.1 said, nor what the Basic "
               "Health Check is")
def _(s):
    s.news(thorough="Y").until("DS Medic")
    return s.exit()


@check
def _(c):
    c.exit_ok()
    c.shot_text("whats_new", r"The full list is in More > About")
    c.shot_text("goes_online", r"looks for features unlocked for this console")
    c.shot_text("goes_online", r"is counted", present=False)
    c.shot_text("ask_thorough", r"NAND", present=False)
    st = settings_of(c)
    c.ok("last_version=" + VERSION in st and "ask_thorough=off" in st and "thorough=on" not in st,
         f"settings.ini: last_version={VERSION}, no thorough checks and no question any more")


@scenario("pico_dslite_update_from_110", "pico", "dslite", card_pico, basic=True, settings=None,
          prep=lambda ctx: put(ctx["card"], "DSMedic/DSMedic_Report.txt", b"DS Medic 1.1.0 report\r\n"),
          args2=[],
          desc="Updated from 1.1.0, which had no settings file: the diagnostics question, then \"What's new\"; "
               "the next start shows neither")
def _(s):
    s.until("msg Basic Health Check").press("A")
    s.until("ask Diagnostics").press("B")
    s.news()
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


@scenario("twl_update_found", "twl", "dsi", card_twl, settings=SETTINGS_ON, args=BUILTIN + ["--tools", "{out}/server"],
          prep=update_server(SELF_DSI),
          desc="DS Medic sends a report, and finds a newer version while it is online: it asks once, and Yes installs it")
def _(s):
    s.boot().simple("firmware", "firmware").upload_prompt("A")
    s.until("msg Diagnostics sent", 20000).press("A").until("ask3 Update available").shot("found").press("A")
    s.until("msg Updated", 40000).press("A")
    s.go("more").until("More").shot("more")
    return s.exit()


@check
def _(c):
    c.exit_ok()
    c.shot_text("found", r"What's new in 9\.9\.0")
    c.shot_text("found", r"DS Medic 9\.9\.0 is out\. You have " + re.escape(VERSION) + r"\. *Update now\? It takes the "
                         r"place of /_nds/DSMedic\.nds \(\d+ KB, checked first\)\. The old copy is kept as \.bak\.")
    c.shot_text("found", r"Yes A Don't ask again Y No B")
    c.shot_text("more", r"is out", present=False)
    c.ok(card_bytes(c, SELF_DSI) == update_files()["twl"], "the running copy is the new version")
    sealed(c, want=["upload", "get update.txt", "GET /update/DSMedic_TWL.nds", "updated"])


@scenario("pico_update_found_no", "pico", "dslite", card_pico, basic=True, settings=SETTINGS_ON + "updates=beta\r\n",
          args=BUILTIN + ["--tools", "{out}/server"], args2=BUILTIN + ["--tools", "{out}/server"],
          prep=update_server(SELF_DS, branch="beta"),
          desc="The same on the Beta branch. No: it does not ask again in this start, and More shows what is out. The next "
               "start asks once more: Don't ask again, and Updates can turn the question back on")
def _(s):
    s.boot().send_info_only().until("msg Diagnostics sent", 20000).press("A")
    s.until("ask3 Update available").press("B")
    s.send_info_only().until("msg Diagnostics sent", 20000).press("A").until("DS Medic").shot("quiet")
    s.go("more").until("More").press("DOWN").shot("more")
    return s.exit()


@second_start
def _(s):
    s.boot().send_info_only().until("msg Diagnostics sent", 20000).press("A")
    s.until("ask3 Update available").press("Y").until("msg Update available").press("A")
    s.menu("ask_updates").until("Updates").shot("on_again")
    return s.exit()


@check
def _(c):
    c.exit_ok()
    first = c.r.first
    sealed(c, run=first, want=["upload", "get beta.txt", "upload"])
    c.shot_text("more", r"9\.9\.0 is out", run=first)
    c.ok("ask_updates=off" not in (settings_of(c)), "settings.ini: the question is on again")
    c.shot_text("on_again", r"Ask about updates ON")
    c.ok(card_bytes(c, SELF_DS) == OLD_SELF, "nothing was installed")


@scenario("twl_update_not_asked", "twl", "dsi", card_twl, settings=SETTINGS_ON + "ask_updates=off\r\n",
          args=BUILTIN + ["--tools", "{out}/server"], prep=update_server(SELF_DSI),
          desc="The question is off: DS Medic does not look for a newer version by itself either")
def _(s):
    s.boot().simple("firmware", "firmware").upload_prompt("A")
    s.until("msg Diagnostics sent", 20000).press("A").until("DS Medic")
    return s.exit()


@check
def _(c):
    c.exit_ok()
    sealed(c, want=["upload"])


@scenario("twl_update_no_server", "twl", "dsi", card_twl,
          desc="Updates with no DS Medic server: a QR code opens the releases page on the phone; nothing is sent")
def _(s):
    s.boot().menu("main").until("ask Check for Updates").shot("no_server").press("A")
    s.until("qr").shot("releases_qr").press("B")
    s.menu("all_versions").until("qr").shot("releases_qr_2").press("B")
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
        c.ok(decode_qr(c, "releases_qr_2") == text, "All versions opens the same page")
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
    c.shot_text("update_available", r"DS Medic 9\.9\.0 \(2027-01-15\) is out\. You have " + re.escape(VERSION))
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
    c.shot_text("up_to_date", r"You have the newest version on Main: DS Medic " + re.escape(VERSION))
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
    c.shot_text("waited", r"DS Medic 9\.9\.0 \(2027-01-15\) is out")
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


# ---- Main, Beta and Tester

BETA = "9.9.1.1"


def two_branches(ctx):
    """prep: the server has this version on Main and a newer one on Beta."""
    update_server(SELF_DSI, version=VERSION)(ctx)
    update_server(SELF_DSI, version=BETA, branch="beta")(ctx)


@scenario("twl_updates_beta", "twl", "dsi", card_twl, settings=SETTINGS_SERVER, prep=two_branches, args=TOOLS_ARGS,
          args2=TOOLS_ARGS,
          desc="Updates starts on Main, where nothing is newer. Beta asks first: no changes nothing, yes looks there and "
               "installs what it has. The next start is on Beta")
def _(s):
    s.boot().menu("updates").until("Updates").shot("list").press("DOWN").shot("about_beta").press("B")
    check_update(s).until("msg Up to date", 20000).press("A")
    s.menu("beta").until("ask Switch to Beta").shot("question").press("B").until("Updates").shot("still_main")
    check_update(s, "beta", switch=True).until("ask3 Update available", 20000).shot("beta").press("A")
    s.until("msg Updated", 20000).shot("updated").press("A")
    return s.exit()


@second_start
def _(s):
    s.boot().menu("updates").until("Updates").shot("list").press("B")
    check_update(s, "beta").until("ask3 Update available", 20000).press("B")
    return s.exit()


@check
def _(c):
    c.exit_ok()
    first = c.r.first
    c.shot_text("list", r"You have DS Medic " + re.escape(VERSION) + r" Main in use . finished versions Beta . "
                        r"what comes next All versions", run=first)
    c.shot_text("list", r"Finished versions\. The right choice for almost everybody", run=first)
    c.shot_text("list", r"Only the version and build are sent", run=first)
    c.shot_text("list", r"Tester", present=False, run=first)
    c.shot_text("about_beta", r"What comes next, before it is finished", run=first)
    c.shot_text("question", r"something in it may not work yet\. You can go back to Main here at any time", run=first)
    c.shot_text("question", r"TWiLight Menu\+\+ build Updates come from Main", run=first)
    c.shot_text("still_main", r"Main in use", run=first)
    c.shot_text("beta", r"DS Medic 9\.9\.1\.1 \(2027-01-15\) is a beta: parts of it may not work yet\. You have "
                + re.escape(VERSION), run=first)
    c.shot_text("updated", r"is installed at /_nds/DSMedic\.nds and checked", run=first)
    c.shot_text("list", r"Main . finished versions Beta in use . what comes next All versions")
    c.ok("updates=beta" in settings_of(c), "settings.ini: updates=beta")
    c.ok(card_bytes(c, SELF_DSI) == update_files()["twl"], "the card's DS Medic is the beta")
    c.ok(card_bytes(c, SELF_DSI + ".bak") == OLD_SELF, "the old copy is kept as DSMedic.nds.bak")
    lines = [h.split(" ")[1] for h, _ in uploads(first.dir)]
    c.ok(lines == ["/dsmedic/update.txt", "/dsmedic/beta.txt", "/dsmedic/update/beta/DSMedic_TWL.nds"],
         f"asked for Main, then for Beta: {lines}")


@scenario("twl_updates_back_to_main", "twl", "dsi", card_twl, settings=SETTINGS_SERVER + "updates=beta\r\n",
          prep=update_server(SELF_DSI, version="1.0.9"), args=TOOLS_ARGS,
          desc="From Beta back to Main, whose newest version is older than this copy: it can stay, or the older one is put "
               "back over it")
def _(s):
    s.boot()
    check_update(s, "main", switch=True).until("ask Older version", 20000).shot("older").press("B")
    check_update(s).until("ask Older version", 20000).press("A").until("msg Updated", 20000).shot("back").press("A")
    return s.exit()


@check
def _(c):
    c.exit_ok()
    c.shot_text("switch_to_main", r"Main has the finished versions of DS Medic\. If this copy is newer than the newest one "
                                  r"there, you can keep it or go back\. Stay with Beta Switch B A")
    c.shot_text("older", r"You have DS Medic " + re.escape(VERSION) + r"\. The newest version on Main is 1\.0\.9, which is "
                         r"older\. Go back puts it over /_nds/DSMedic\.nds \(128 KB, checked first; this copy is kept as "
                         r"\.bak\)\. Keep this one Go back B A")
    c.shot_text("back", r"is installed at /_nds/DSMedic\.nds and checked")
    c.ok(card_bytes(c, SELF_DSI) == update_files()["twl"], "the card's DS Medic is the one from Main")
    c.ok(card_bytes(c, SELF_DSI + ".bak") == OLD_SELF, "this copy is kept as DSMedic.nds.bak")
    c.ok(re.search(r"dsmedic 1\.0\.9 -> /_nds/DSMedic\.nds: put back", install_log(c)), "install_log.txt: put back")
    c.ok("updates=main" in settings_of(c), "settings.ini: updates=main")


FOLLOWS_TESTER = SETTINGS_ASKS + "updates=tester\r\n"


@scenario("twl_updates_tester", "twl", "dsi", card_twl, settings=SETTINGS_ASKS, tester=ALL_UNLOCKED,
          prep=update_server(SELF_DSI, version=BETA, branch="tester"),
          args=BUILTIN + ["--unlock", "updates", "--tools", "{out}/server"],
          desc="A tester has a third branch. DS Medic says which console it is, installs the test version, and tells the "
               "server the build and version, as for every update")
def _(s):
    s.tester = True
    s.boot().menu("updates").until("Updates").press("DOWN").press("DOWN").shot("about_tester").press("B")
    check_update(s, "tester", switch=True).until("ask3 Update available", 20000).shot("offer").press("A")
    s.until("msg Updated", 20000).press("A").until("msg Unlocked features").press("A")
    s.until("Updates").shot("list")
    return s.exit()


@check
def _(c):
    c.exit_ok()
    c.shot_text("about_tester", r"Test versions, for the consoles on the list of testers")
    c.shot_text("about_tester", r"says which console this is")
    c.shot_text("offer", r"DS Medic 9\.9\.1\.1 \(2027-01-15\) is a test version, only for testers so far")
    c.shot_text("list", r"Tester in use")
    c.ok(card_bytes(c, SELF_DSI) == update_files()["twl"], "the card's DS Medic is the test version")
    req = sealed(c, want=["get tester.txt", "GET /update/tester/DSMedic_TWL.nds", "updated"])
    c.ok(req and b"token = " in req[0][1] and serial_code(SERIAL).encode() in req[0][1] and
         SERIAL.encode() not in req[0][1], "the question says who asks, with the code of the serial number")
    c.ok(len(req) == 3 and req[2][1] == b"9.9.1.1 twl", "the download counter is told the version and the build")


@scenario("twl_updates_not_tester", "twl", "dsi", card_twl, settings=FOLLOWS_TESTER, tester=ALL_UNLOCKED,
          prep=two_branches, args=BUILTIN + ["--unlock", "none", "--tools", "{out}/server"],
          desc="Taken off the list of testers: the server says so, the Tester branch is gone, and updates come from Main "
               "again")
def _(s):
    s.boot()
    check_update(s, "tester").until("ask No update information", 20000).shot("not_a_tester").press("B")
    s.until("msg Unlocked features").shot("gone").press("A")
    s.until("Updates").shot("list")
    s.tester = False
    check_update(s).until("msg Up to date", 20000).press("A")
    return s.exit()


@check
def _(c):
    c.exit_ok()
    c.shot_text("not_a_tester", r"This console is not on the testers' list\. Nothing was downloaded")
    c.shot_text("gone", r"Not unlocked for this console any more: Tester branch")
    c.shot_text("list", r"Main in use")
    c.shot_text("list", r"Tester", present=False)
    sealed(c, want=["get tester.txt", "get update.txt"])
    hellos(c, 2)
