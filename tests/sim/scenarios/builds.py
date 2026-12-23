"""The three builds: the Flashcart build has what a DS has, and says so when it finds itself in DSi mode. The right build is
one download away.

SPDX-License-Identifier: MIT
"""
import os
import re

from cards import DSPICO_DLDI, R4_DLDI, card_pico, card_r4, card_twl, put
from config import VERSION
from harness import SETTINGS_OFF, between, check, scenario, second_start
from pretend_server import (FLASH_AT, FLASH_SELF, OLD_SELF, SELF_DSI, SETTINGS_SERVER, TOOLS_ARGS, check_tool_gets,
                            check_update_list, update_files, update_server)
from steps import card_bytes, install_log


@scenario("flash_dslite_basic", "flash", "dslite", card_r4, basic=True, settings=None,
          desc="The Flashcart build on a DS Lite, first start: what the Basic Health Check is, then everything that a "
               "DS has. The next start says nothing first")
def _(s):
    s.until("msg Basic Health Check").shot("basic_notice").press("A").consent("B").until("DS Medic").shot("home")
    s.quick_check("basic_results").save_report()
    s.press("B")
    s.sysinfo()
    s.buttons()
    s.until("input").press("B")
    s.touch_all(dsi_mode=False)
    s.display()
    s.audio()
    s.wifi_scan()
    s.network()
    s.simple("about_app", "about", "about")
    s.full_report(exists="A")
    return s.exit()


@second_start
def _(s):
    return s.boot().exit()


@check
def _(c):
    c.exit_ok()
    r = c.r.first
    c.shot_text("basic_notice", r"A Nintendo DS Lite was detected\. It has no NAND, cameras or SD slot", run=r)
    c.shot_text("home", r"DS mode . Flashcart build . Basic", run=r)
    c.shot_text("about", r"DS Medic " + re.escape(VERSION) + r", Flashcart build .* This build is for flashcarts: it checks what a DS",
                run=r)
    for sid in ("nand", "camera"):
        c.ok(not r.sec[sid]["ran"], f"{sid}: not run")
    for sid in ("storage", "firmware", "power", "clock", "memory", "setup", "input", "touch", "display", "audio", "wifi",
                "network"):
        c.ok(r.sec[sid]["ran"] and (r.sec[sid]["status"] in ("PASS", "INFO") or r.sec[sid]["score"] >= 90),
             f"{sid}: fine ({r.sec[sid]['status']} {r.sec[sid]['score']})")
    c.card_text("DSMedic/DSMedic_Report.txt", r"^Build +: Flashcart build")


@scenario("flash_dsi_notice", "flash", "dsi", card_r4, basic=True, nand="dsinand_unl.img", args2=[],
          desc="The Flashcart build in DSi mode: the notice names the DSpico build. Here it checks what a DS has: "
               "nothing of the NAND (which has a fault) or the cameras. \"Don't show this again\" lasts")
def _(s):
    s.until("ask3 DSi mode detected").shot("notice").press("Y").until("DS Medic").shot("home")
    s.menu("tests").until("All Tests").shot("tests").press("B")
    s.quick_check("basic_results").press("B")
    s.simple("setup", "setup", "setup")
    s.sysinfo()
    s.menu("settings").until("Settings").shot("settings").press("B")
    s.menu("repair").until("msg Repair Mode").press("A").until("repair list").shot("repair").press("B")
    return s.exit()


@second_start
def _(s):
    return s.boot().exit()


@check
def _(c):
    c.exit_ok()
    r = c.r.first
    c.ok(r.head.get("basic") == "1" and r.head.get("dsi_mode") == "1", "the Basic Health Check, in DSi mode")
    c.shot_text("notice", r"DSi mode detected on a flashcart\. This Flashcart build only has the DS features\. If this is a "
                          r"DSpico, please get the DSpico build: it has the DSi features too, and still works in DS mode\.",
                run=r)
    c.shot_text("notice", r"A: Get the DSpico build Y: Don't show this again B: Not now", run=r)
    c.shot_text("home", r"DSi mode . Flashcart build . Basic", run=r)
    c.shot_text("tests", r"NAND|Camera", present=False, run=r)
    c.shot_text("setup", r"NAND and cameras: not in this build", run=r)
    c.shot_text("sysinfo_nand", r"NAND\.* ?not in the Flashcart build", run=r)
    c.shot_text("settings", r"DSiWare", present=False, run=r)
    c.shot_text("repair", r"NAND", present=False, run=r)
    for sid in ("nand", "camera"):
        c.ok(not r.sec[sid]["ran"], f"{sid}: not run")
    c.card_text("DSMedic/settings.ini", r"^dsi_mode_notice=off")
    c.ok(not any("build_notice" in x for x in c.r.screens), "the next start does not say it again")


@scenario("flash_dsi_get_dspico", "flash", "dsi", card_pico, basic=True, settings=SETTINGS_SERVER,
          prep=update_server(FLASH_SELF, version=VERSION), args=TOOLS_ARGS + DSPICO_DLDI + FLASH_AT,
          desc="The notice on a DSpico, whose driver says that it is one: Get the DSpico build. It is put next to this "
               "copy, which becomes a .bak, and DS Medic ends so that it can be started")
def _(s):
    s.until("ask3 DSi mode detected").shot("notice").press("A")
    s.until("ask DSpico build", 20000).shot("get").press("A")
    return s.until("ask DSpico build", 20000).shot("got").press("A").wait(200)


@check
def _(c):
    c.exit_ok()
    check_update_list(c, VERSION)
    c.shot_text("notice", r"Your card is a DSpico, so please get the DSpico build: it has the DSi features too")
    c.shot_text("get", r"DS Medic " + re.escape(VERSION) + r", DSpico build \(132 KB\)\. It goes to "
                       r"/Apps/DSMedic_DSpico\.nds and is checked first\. This copy is kept as \.bak\. It counts as one "
                       r"download")
    c.shot_text("got", r"is installed at /Apps/DSMedic_DSpico\.nds and checked.* This copy is now "
                       r"DSMedic_Flashcart\.nds\.bak\. Leave DS Medic now and start DSMedic_DSpico\.nds\?")
    c.ok(card_bytes(c, "Apps/DSMedic_DSpico.nds") == update_files()["dspico"], "the DSpico build is on the card")
    c.ok(card_bytes(c, FLASH_SELF + ".bak") == OLD_SELF, "this copy is kept as .bak")
    c.file(FLASH_SELF, present=False)
    c.ok(re.search(rf"dsmedic {re.escape(VERSION)} -> /Apps/DSMedic_DSpico\.nds: installed", install_log(c)) is not None,
         "install_log.txt")
    check_tool_gets(c, ["update.txt", "update/DSMedic_DSpico.nds"])


@scenario("flash_dsi_get_same_place", "flash", "dsi", card_r4, basic=True, settings=SETTINGS_SERVER,
          prep=update_server(SELF_DSI), args=TOOLS_ARGS,
          desc="The same for a copy with a name of its own and a newer version on the server: it takes this copy's "
               "place. Stay goes on to the start screen")
def _(s):
    s.until("ask3 DSi mode detected").press("A")
    s.until("ask DSpico build", 20000).shot("get").press("A")
    s.until("ask DSpico build", 20000).shot("got").press("B").until("DS Medic")
    return s.exit()


@check
def _(c):
    c.exit_ok()
    c.shot_text("get", r"DS Medic 9\.9\.0, DSpico build \(132 KB\)\. It goes to /_nds/DSMedic\.nds")
    c.shot_text("got", r"The old copy is kept as DSMedic\.nds\.bak\. Leave DS Medic now and start DSMedic\.nds\?")
    c.ok(card_bytes(c, SELF_DSI) == update_files()["dspico"], "the DSpico build has this copy's place")
    c.ok(card_bytes(c, SELF_DSI + ".bak") == OLD_SELF, "this copy is kept as .bak")


@scenario("flash_dsi_get_missing", "flash", "dsi", card_r4, basic=True, settings=SETTINGS_SERVER,
          prep=update_server(SELF_DSI, editions=("twl", "flashcart"), version=VERSION), args=TOOLS_ARGS, args2=[],
          desc="The server does not have the DSpico build, and at the next start there is no server: the releases page "
               "opens on the phone instead, and nothing is changed")
def _(s):
    s.until("ask3 DSi mode detected").press("A")
    s.until("ask DSpico build", 20000).shot("missing").press("A").until("qr").shot("releases_qr").press("B")
    s.until("DS Medic")
    return s.exit()


@between
def _(ctx):
    put(ctx["card"], "DSMedic/settings.ini", SETTINGS_OFF.encode())


@second_start
def _(s):
    s.until("ask3 DSi mode detected").press("A")
    s.until("ask DSpico build").shot("no_server").press("B").until("DS Medic")
    return s.exit()


@check
def _(c):
    c.exit_ok()
    c.shot_text("missing", r"The DS Medic server does not have the DSpico build yet\. The releases page on your phone lists "
                           r"every file", run=c.r.first)
    c.ok(any("releases_qr" in x for x in c.r.first.screens), "the releases page as a QR code")
    c.shot_text("no_server", r"This copy of DS Medic has no server built in")
    c.ok(card_bytes(c, SELF_DSI) == OLD_SELF, "nothing changed")


@scenario("flash_dsi_on_sd", "flash", "dsi", card_twl, basic=True, settings=SETTINGS_SERVER,
          prep=update_server("_nds/DSMedic_Flashcart.nds", version=VERSION),
          args=TOOLS_ARGS + ["--on-sd", "--self", "sd:/_nds/DSMedic_Flashcart.nds"],
          desc="The Flashcart build started from the DSi's own SD card: the notice names the TWiLight Menu++ build, and "
               "so do Updates")
def _(s):
    s.boot().simple("setup", "setup", "setup")
    s.menu("updates").until("ask3 Check for Updates").shot("updates").press("A")
    s.until("ask TWiLight Menu++ build", 20000).shot("get").press("A")
    return s.until("ask TWiLight Menu++ build", 20000).shot("got").press("A").wait(200)


@check
def _(c):
    c.exit_ok()
    c.shot_text("build_notice", r"DSi mode detected on the console's own SD card\. This Flashcart build only has the DS "
                                r"features\. Please get the TWiLight Menu\+\+ build: it has the DSi features too\.")
    c.sec_text("Setup Check", r"TWiLight main menu")       # what is on the card is TWiLight's
    c.shot_text("updates", r"For the console's own SD card there is the TWiLight Menu\+\+ build of DS Medic, which checks "
                           r"more here\. Get that one, or look for a newer Flashcart build\?")
    c.ok(card_bytes(c, "_nds/DSMedic_TWL.nds") == update_files()["twl"], "the TWiLight Menu++ build is on the card")
    c.file("_nds/DSMedic_Flashcart.nds", present=False)


@scenario("flash_dslite_dspico", "flash", "dslite", card_pico, basic=True, settings=SETTINGS_SERVER,
          prep=update_server(FLASH_SELF, version=VERSION), args=TOOLS_ARGS + DSPICO_DLDI + FLASH_AT,
          desc="The Flashcart build on a DSpico in a DS Lite: Setup Check and Updates name the DSpico build; Updates "
               "still looks for a newer Flashcart build, and gets the DSpico build")
def _(s):
    s.boot().simple("setup", "setup", "setup")
    s.menu("updates").until("ask3 Check for Updates").shot("updates").press("B")
    s.menu("updates").until("ask3 Check for Updates").press("Y").until("ask Check for Updates").press("A")
    s.until("msg Up to date", 20000).shot("up_to_date").press("A")
    s.menu("updates").until("ask3 Check for Updates").press("A").until("ask DSpico build", 20000).press("A")
    return s.until("ask DSpico build", 20000).shot("got").press("A").wait(200)


@check
def _(c):
    c.exit_ok()
    c.sec_text("Setup Check", r"Your DSpico has its own build of DS Medic: it checks the card's menu\s+files too")
    c.sec_text("Setup Check", r"Pico Loader ARM9", present=False)
    c.shot_text("updates", r"Your card is a DSpico\. It has its own build of DS Medic, which checks more here\.")
    c.shot_text("updates", r"A: Get the DSpico build Y: Look for a newer Flashcart build B: Back")
    c.shot_text("up_to_date", r"You have the newest version")
    c.ok(card_bytes(c, "Apps/DSMedic_DSpico.nds") == update_files()["dspico"], "the DSpico build is on the card")
    check_tool_gets(c, ["update.txt", "update.txt", "update/DSMedic_DSpico.nds"])


@scenario("flash_dsi_dsmode", "flash", "dsi-dsmode", card_r4, basic=True, settings=None, args=R4_DLDI, args2=DSPICO_DLDI,
          desc="The Flashcart build on a DSi in DS mode, first start: it says which builds check the whole console, on a "
               "DSpico that Updates gets the right one; NAND and Cameras are not listed")
def _(s):
    s.until("msg Basic Health Check").shot("first").press("A").consent("B").until("DS Medic")
    s.menu("tests").until("All Tests").shot("tests").press("B")
    s.simple("setup", "setup", "setup")
    return s.exit()


@between
def _(ctx):
    os.remove(os.path.join(ctx["card"], "DSMedic", "settings.ini"))


@second_start
def _(s):
    s.until("msg Basic Health Check").shot("first_dspico").press("A").consent("B").until("DS Medic")
    return s.exit()


@check
def _(c):
    c.exit_ok()
    c.shot_text("first", r"This is the Flashcart build: on your DSi it checks everything that a DS has too\. For the NAND, the "
                         r"cameras and the SD slot, start DS Medic's TWiLight Menu\+\+ build from the console's SD card, or "
                         r"the DSpico build from a DSpico\.", run=c.r.first)
    c.shot_text("tests", r"NAND|Camera", present=False, run=c.r.first)
    c.shot_text("setup", r"Original R4 / M3 Simply", run=c.r.first)
    c.shot_text("first_dspico", r"Your card is a DSpico: its own build of DS Medic checks the whole console\. More > Updates "
                                r"gets it\.")


@scenario("pico_dsi_on_sd", "pico", "dsi", card_twl, args=["--on-sd"],
          desc="The DSpico build started from the DSi's own SD card checks the whole console, and TWiLight Menu++'s "
               "files instead of a DSpico's")
def _(s):
    s.boot().quick_check().press("B")
    return s.exit()


@check
def _(c):
    c.exit_ok()
    c.head("basic", 0)
    c.status("nand", "PASS", min_score=95)
    c.status("setup", "PASS", min_score=95)
    c.sec_text("Setup Check", r"TWiLight main menu")
    c.sec_text("Setup Check", r"Pico Loader", present=False)
