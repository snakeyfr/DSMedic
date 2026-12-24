"""Lists from the server: tips for the problems that were found, and Install Tools. Every file is checked (size and SHA-1)
before it goes on the card.

SPDX-License-Identifier: MIT
"""
import os
import re

from cards import card_pico, card_twl, card_twl_damaged, nds_image, put
from config import HERE, ROOT
from harness import check, scenario, second_start
from images import nand_backup
from pretend_server import (DIAG_PRIVATE, SERVER_KEY, SETTINGS_SERVER, TOOLS_ARGS, check_tool_gets, server_file,
                            tools_server, uploads)
from steps import FIXES_ONLINE, card_bytes, install_log, online_check, repair_from_menu


def check_fixes_get(c, req, what):
    head, body = req
    c.ok(head.startswith("GET /dsmedic/fixes.txt HTTP/1.1\r\n"), f"{what}: GET <server>fixes.txt over HTTP/1.1")
    c.ok("\r\nHost: diag.example\r\n" in head + "\r\n", f"{what}: Host header")
    c.ok(re.search(r"\r\nUser-Agent: DSMedic/[\d.]+ \(Nintendo DS\)", head) is not None,
         f"{what}: User-Agent is the app version only")
    c.ok(not body, f"{what}: nothing sent in the body")
    # the request line (/dsmedic/...) and "DSMedic/1.x" are not the nickname "Medic"
    rest = re.sub(r"\r\nUser-Agent: [^\r]*", "", head.split("\r\n", 1)[-1])
    leaks = [p for p in DIAG_PRIVATE + [r"TW\d{10}", r"Cookie", r"device"] if re.search(p, rest, re.I)]
    c.ok(not leaks, f"{what}: nothing private in the request ({leaks})")


@scenario("twl_fixes_online", "twl", "dsi", card_twl, settings=SETTINGS_SERVER, args=["--fixes", FIXES_ONLINE],
          args2=[],
          desc="Check online for fixes: the downloaded list replaces the built-in tip, is kept in "
                         "DSMedic/fixes.txt and is still used at the next start when the server has no list")
def _(s):
    s.boot()
    repair_from_menu(s).press("A").until("repair detail").shot("tip_builtin").press("B")
    s.until("repair list")
    online_check(s, "online_detail", "Fixes list updated", "online_updated")
    s.until("repair list").shot("list_after").press("A").until("repair detail").shot("tip_online").press("B")
    s.until("repair list").press("B")
    return s.exit()


@second_start
def _(s):
    s.boot()
    repair_from_menu(s).press("A").until("repair detail").shot("tip_cached").press("B")
    s.until("repair list")
    online_check(s, "online_detail_cached", "Not updated", "online_404")
    s.until("repair list").press("A").until("repair detail").shot("tip_still_cached").press("B")
    s.until("repair list").press("B")
    return s.exit()


@check
def _(c):
    c.exit_ok()
    first = c.r.first
    c.ok(first is not None, "first start ran")
    if not first:
        return
    # before: the built-in tip for this warning
    c.shot_text("tip_builtin", r"FAT32 with only \d+ clusters", run=first)
    c.shot_text("tip_builtin", r"Format the card again", run=first)
    c.shot_text("online_detail", r"Gets the newest advice for the tips from the DS Medic server", run=first)
    c.shot_text("online_detail", r"In use: the built-in list \(\d+ tips, updated 20\d\d-\d\d-\d\d\)", run=first)
    c.shot_text("online_updated", r"Downloaded 1 tip \(list updated 2027-01-15\)", run=first)
    c.shot_text("online_updated", r"A copy is kept in DSMedic/fixes.txt", run=first)
    # after: the online tip, also at the next start (from the copy on the card)
    for shot, run in (("tip_online", first), ("tip_cached", None), ("tip_still_cached", None)):
        c.shot_text(shot, r"Online tip: small FAT32 volume", run=run)
        c.shot_text(shot, r"This advice came from the online fixes list\.", run=run)
        c.shot_text(shot, r"SD Card Formatter", present=False, run=run)
    c.shot_text("online_detail_cached", r"the downloaded list \(1 tip, updated 2027-01-15\) and the built-in list")
    c.shot_text("online_404", r"The server has no fixes\.txt yet")
    c.shot_text("online_404", r"The tips use the list they had")
    saved = os.path.join(c.r.card, "DSMedic", "fixes.txt")
    c.ok(os.path.exists(saved) and open(saved, "rb").read() == open(FIXES_ONLINE, "rb").read(),
         "DSMedic/fixes.txt is the downloaded list, byte for byte")
    c.file("DSMedic/fixes.tmp", present=False)
    r1, r2 = uploads(first.dir), uploads(c.r.dir)
    c.ok(len(r1) == 1 and len(r2) == 1, f"one request per start (got {len(r1)} and {len(r2)})")
    for i, req in enumerate(r1[:1] + r2[:1]):
        check_fixes_get(c, req, f"start {i + 1}")


@scenario("pico_fixes_no_server", "pico", "dslite", card_pico, basic=True,
          desc="Check online for fixes with no server set up: a message explains it, nothing is sent, the "
               "built-in tips stay")
def _(s):
    s.boot()
    repair_from_menu(s)
    s.repair_tool("online", "online_detail").until("msg Online fixes").shot("no_server").press("A")
    s.repair_tools_leave().press("B")
    s.menu("tools").until("msg Install Tools").shot("tools_no_server").press("A")
    return s.exit()


@check
def _(c):
    c.exit_ok()
    c.shot_text("no_server", r"This copy of DS Medic has no server built in")
    c.shot_text("no_server", r"The tips use the fixes list built into the app")
    c.shot_text("tools_no_server", r"This copy of DS Medic has no server built in")
    c.shot_text("tools_no_server", r"server=http://\.\.\. in DSMedic/settings.ini")
    c.shot_text("tools_no_server", r"tools/diag_server.py")
    c.ok(not uploads(c.r.dir), "nothing was sent")
    c.file("DSMedic/fixes.txt", present=False)
    c.file("DSMedic/install_log.txt", present=False)


@scenario("twl_fixes_cut", "twl", "dsi", card_twl, settings=SETTINGS_SERVER,
          args=["--fixes", os.path.join(ROOT, "tools", "fixes.txt"), "--fixes-cut"],
          args2=["--fixes", os.path.join(HERE, "not_fixes.html")],
          desc="The fixes list download stops halfway, then the server sends something that is not a fixes "
               "list: nothing is replaced either time")
def _(s):
    s.boot()
    repair_from_menu(s)
    online_check(s, "online_detail", "Not updated", "cut_off")
    s.until("repair list").press("A").until("repair detail").shot("tip_builtin").press("B")
    s.until("repair list").press("B")
    return s.exit()


@second_start
def _(s):
    s.boot()
    repair_from_menu(s)
    online_check(s, "online_detail", "Not updated", "not_a_list")
    s.until("repair list").press("B")
    return s.exit()


@check
def _(c):
    c.exit_ok()
    c.shot_text("cut_off", r"The connection was cut off", run=c.r.first)
    c.shot_text("tip_builtin", r"Format the card again", run=c.r.first)
    c.shot_text("not_a_list", r"The server's answer is not a fixes list")
    c.file("DSMedic/fixes.txt", present=False)
    c.file("DSMedic/fixes.tmp", present=False)


def tools_and_backup(ctx):
    tools_server(ctx)
    nand_backup(ctx)


@scenario("twl_tools_install", "twl", "dsi", card_twl, settings=SETTINGS_SERVER + "experimental=on\r\n",
          prep=tools_and_backup, args=TOOLS_ARGS + ["--tools-bad", "broken.nds", "--tools-cut", "cutoff.nds"],
          desc="Install Tools: the list from the DS Medic server; a new tool; the same tool again (no download); "
               "a newer nds-bootstrap over the card's (kept as .bak); the Unlaunch installer, after the NAND backup was "
               "checked, with one question; a DSpico file that is only saved on the DSi's SD card; a download that "
               "arrives damaged or cut off twice changes nothing")
def _(s):
    s.boot()
    s.menu("tools").until("ask Install Tools").shot("tools_intro").press("A")
    s.until("Install Tools", 20000).shot("tools_list")
    s.press("A").until("ask Install?").shot("ask_install").press("A")                 # 0 GodMode9i
    s.until("msg Installed", 20000).shot("installed").press("A")
    s.until("Install Tools").shot("tools_list_after")
    s.press("A").until("msg Already installed").shot("already").press("A")            # 0 again
    s.until("Install Tools").press("DOWN").press("A")                                  # 1 nds-bootstrap
    s.until("ask Install?").shot("ask_replace").press("A")
    s.until("msg Installed", 20000).shot("installed_bak").press("A")
    s.until("Install Tools").press("DOWN").press("DOWN").press("A")                    # 3 Unlaunch
    s.until("warning strong", 200000).shot("nand_warning").press("A").wait(5).shot("nand_warning_hint")  # A alone: no
    s.press("B").until("Install Tools").press("A")                                     # cancelled: nothing sent
    s.until("warning strong", 600).press("L+R+A")                                      # the backup is not checked again
    s.until("msg Installed", 20000).shot("installed_unlaunch").press("A")
    s.until("Install Tools").press("DOWN").shot("list_pico").press("A")               # 4 Pico Loader
    s.until("ask Not for this card").shot("pico_not_here").press("A")                  # Save it here
    s.until("ask Install?").shot("ask_save_here").press("A")
    s.until("msg Installed", 20000).shot("saved_here").press("A")
    s.until("Install Tools").press("DOWN").press("A").until("ask Install?").press("A")  # 5 damaged
    s.until("msg Not installed", 20000).shot("bad_sha1").press("A")
    s.until("Install Tools").press("DOWN").press("A").until("ask Install?").press("A")  # 6 cut off
    s.until("msg Not installed", 20000).shot("cut_off").press("A")
    s.until("Install Tools").press("B")
    return s.exit()


@check
def _(c):
    c.exit_ok()
    mtl = os.path.join(c.r.dir, "make_tools_list.txt")
    log = open(mtl).read() if os.path.exists(mtl) else ""
    c.ok("8 tool(s)" in log and "left out not-there: no file missing.nds" in log,
         "make_tools_list.py lists 7 tools and leaves out the one the server does not have")
    c.shot_text("tools_intro", r"downloads the list of tools from its server.* Only the app's version and build are sent")
    c.shot_text("tools_list", r"GodMode9i")
    c.shot_text("tools_list", r"96 KB\. Not on the card yet")
    c.shot_text("ask_install", r"GodMode9i 3\.6\.0")
    c.shot_text("ask_install", r"It goes to /GodMode9i\.nds")
    c.shot_text("installed", r"GodMode9i is installed at /GodMode9i\.nds and checked")
    c.shot_text("tools_list_after", r"96 KB\. On the card\.")
    c.shot_text("already", r"already on the card at /GodMode9i\.nds, exactly as the server has it")
    c.ok(card_bytes(c, "GodMode9i.nds") == server_file(c, "godmode9i/GodMode9i.nds"), "GodMode9i.nds is the server's file")
    # a newer copy over the old one
    c.shot_text("ask_replace", r"the copy there now is kept as \.bak")
    c.shot_text("installed_bak", r"The old copy is kept as nds-bootstrap-release\.nds\.bak")
    c.ok(card_bytes(c, "_nds/nds-bootstrap-release.nds") == server_file(c, "nds-bootstrap/nds-bootstrap-release.nds"),
         "nds-bootstrap-release.nds is the server's file")
    c.ok(card_bytes(c, "_nds/nds-bootstrap-release.nds.bak") == nds_image("NDSBOOTSTRAP", "NDSB", 0x02),
         "the card's old nds-bootstrap is kept as .bak")
    # an installer, with the note on how to run it
    c.shot_text("nand_warning", r"It goes to /UNLAUNCH\.DSI\. It is an installer: you run it yourself afterwards")
    c.shot_text("nand_warning", r"Unlaunch installer changes the DSi's NAND, its internal storage")
    c.shot_text("nand_warning", r"the DSi may never start again")
    c.shot_text("nand_warning", r"DS Medic has not been tested with it on a real DSi\. Never run it on a 3DS")
    c.shot_text("nand_warning", r"DS Medic is NOT responsible")
    c.shot_text("nand_warning_hint", r"Hold L and R, then press A")
    c.shot_text("installed_unlaunch", r"Make a NAND backup first")
    c.ok(card_bytes(c, "UNLAUNCH.DSI") == server_file(c, "unlaunch/UNLAUNCH.DSI"), "UNLAUNCH.DSI is the server's file")
    # a file for a DSpico, not for the DSi's SD card
    c.shot_text("list_pico", r"for another card")
    c.shot_text("pico_not_here", r"Use a supported card: a DSpico, with DS Medic's DSpico build")
    c.shot_text("pico_not_here", r"Save it here")
    c.shot_text("ask_save_here", r"It goes to /DSMedic/Downloads/picoLoader7\.bin")
    c.shot_text("saved_here", r"installed at /DSMedic/Downloads/picoLoader7\.bin and checked")
    c.ok(card_bytes(c, "DSMedic/Downloads/picoLoader7.bin") == server_file(c, "pico/picoLoader7.bin"),
         "picoLoader7.bin saved in DSMedic/Downloads")
    c.file("_pico/picoLoader7.bin", present=False)
    # downloads that do not match the list change nothing
    c.shot_text("bad_sha1", r"does not match the list \(its SHA-1 differs\)")
    c.shot_text("bad_sha1", r"so it was not used\. Nothing on the card was changed")
    c.shot_text("cut_off", r"The connection was cut off")
    for f in ("broken.nds", "broken.nds.dmtmp", "cutoff.nds", "cutoff.nds.dmtmp", "GodMode9i.nds.dmtmp"):
        c.file(f, present=False)
    log = install_log(c)
    for pat in (r"godmode9i 3\.6\.0 -> /GodMode9i\.nds: installed", r"godmode9i 3\.6\.0 -> /GodMode9i\.nds: already there",
                r"nds-bootstrap-release 1\.0\.0 -> /_nds/nds-bootstrap-release\.nds: installed",
                r"unlaunch 2\.0 -> /UNLAUNCH\.DSI: installed", r"broken - -> /broken\.nds: The download does not match",
                r"cutoff - -> /cutoff\.nds: The connection was cut off"):
        c.ok(re.search(pat, log) is not None, f"install_log.txt: {pat}")
    check_tool_gets(c, ["tools.txt", "tools/godmode9i/GodMode9i.nds", "tools/nds-bootstrap/nds-bootstrap-release.nds",
                        "tools/unlaunch/UNLAUNCH.DSI", "tools/pico/picoLoader7.bin"] +
                    ["tools/broken.nds"] * 2 + ["tools/cutoff.nds"] * 2)


@scenario("pico_dsi_dsmode_tools", "pico", "dsi-dsmode", card_pico, basic=True, settings=SETTINGS_SERVER,
          prep=tools_server, args=TOOLS_ARGS,
          desc="Install Tools from a DSpico on a DSi in DS mode: Pico Loader replaces the card's copy; tools that change "
               "the NAND are not listed, and the list says where they are")
def _(s):
    s.boot()
    s.menu("tools").until("ask Install Tools").press("A")
    s.until("Install Tools", 20000).press("DOWN").press("DOWN").press("DOWN").shot("list_pico").press("A")
    s.until("ask Install?").press("A")
    s.until("msg Installed", 20000).shot("installed_pico").press("A")
    s.until("Install Tools").press("RIGHT").shot("list_end").press("B")
    return s.exit()


@check
def _(c):
    c.exit_ok()
    c.shot_text("list_pico", r"Unlaunch", present=False)
    c.shot_text("list_end", r"Tools that change the NAND are only listed in DSi mode")
    c.shot_text("list_pico", r"The card has another version")
    c.ok(card_bytes(c, "_pico/picoLoader7.bin") == server_file(c, "pico/picoLoader7.bin"),
         "picoLoader7.bin is the server's file")
    c.ok(card_bytes(c, "_pico/picoLoader7.bin.bak") == bytes(range(256)) * 32, "the old picoLoader7.bin is kept as .bak")
    check_tool_gets(c, ["tools.txt", "tools/pico/picoLoader7.bin"])


@scenario("pico_dslite_tools", "pico", "dslite", card_pico, basic=True, settings=SETTINGS_SERVER,
          prep=tools_server, args=TOOLS_ARGS,
          desc="Install Tools on a DS Lite: nothing for a DSi's NAND is listed, a tool that needs a DSi says so, GodMode9i "
               "installs")
def _(s):
    s.boot()
    s.menu("tools").until("ask Install Tools").press("A")
    s.until("Install Tools", 20000).press("RIGHT").shot("list_end").press("UP").shot("list_dsi_only").press("A")
    s.until("msg Can't install here").shot("dsi_only").press("A")
    s.until("Install Tools").press("LEFT").press("A")                                  # GodMode9i
    s.until("ask Install?").press("A")
    s.until("msg Installed", 20000).shot("installed").press("A")
    s.until("Install Tools").press("B")
    return s.exit()


@check
def _(c):
    c.exit_ok()
    c.shot_text("list_end", r"Unlaunch|NAND", present=False)
    c.shot_text("list_dsi_only", r"not for this console")
    c.shot_text("dsi_only", r"DSi tool is for the DSi and DSi XL only\. This console is a Nintendo DS Lite")
    c.file("dsitool.nds", present=False)
    c.file("DSMedic/Downloads/dsitool.nds", present=False)
    c.ok(card_bytes(c, "GodMode9i.nds") == server_file(c, "godmode9i/GodMode9i.nds"), "GodMode9i.nds is the server's file")
    check_tool_gets(c, ["tools.txt", "tools/godmode9i/GodMode9i.nds"])


def card_all_damaged(root):
    card_twl(root)
    for name in ("_nds/TWiLightMenu/main.srldr", "BOOT.NDS", "_nds/nds-bootstrap-release.nds",
                 "_nds/nds-bootstrap-nightly.nds"):
        put(root, name, bytes(0x400))


@scenario("twl_repair_many_files", "twl", "dsi", card_all_damaged, settings=SETTINGS_SERVER,
          desc="More damaged files than Repair Mode has room for: it names some, and says how many more there are")
def _(s):
    s.boot()
    repair_from_menu(s).press("A").until("repair detail").shot("detail").press("B")
    s.until("repair list").press("B")
    return s.exit()


@check
def _(c):
    c.exit_ok()
    c.shot_text("detail", r"The Setup Check found 4 file problems: TWiLight main menu is damaged")
    c.shot_text("detail", r"; and \d more")


@scenario("twl_repair_files", "twl", "dsi", card_twl_damaged, settings=SETTINGS_SERVER, prep=tools_server,
          args=TOOLS_ARGS,
          desc="Repair Mode with a DS Medic server: TWiLight Menu++'s damaged main menu and the missing "
               "nds-bootstrap become one repair that downloads new copies; the Setup Check then passes")
def _(s):
    s.boot()
    repair_from_menu(s).shot("repair_list")
    s.press("A").until("repair detail").shot("files_detail").press("A")
    s.until("ask Get new files").shot("ask_files").press("A")
    s.until("msg Repaired", 40000).shot("files_repaired").press("A")
    s.until("repair list").shot("repair_list_after").press("B")
    return s.exit()


@check
def _(c):
    c.exit_ok()
    c.shot_text("repair_list", r"SD card: missing or damaged files")
    c.shot_text("files_detail", r"The Setup Check found 2 file problems")
    c.shot_text("files_detail", r"TWiLight main menu is damaged \(bad header\)")
    c.shot_text("files_detail", r"Each download is checked \(size and SHA-1\)")
    c.shot_text("files_repaired", r"TWiLight Menu\+\+ main menu: new copy installed")
    c.shot_text("files_repaired", r"nds-bootstrap \(release\): new copy installed")
    c.ok(card_bytes(c, "_nds/TWiLightMenu/main.srldr") == server_file(c, "twlmenu/main.srldr"),
         "main.srldr is the server's file")
    c.ok(card_bytes(c, "_nds/TWiLightMenu/main.srldr.bak") == b"\x00" * 0x100 + bytes(range(256)) * 4,
         "the damaged main.srldr is kept as .bak")
    c.ok(card_bytes(c, "_nds/nds-bootstrap-release.nds") == server_file(c, "nds-bootstrap/nds-bootstrap-release.nds"),
         "nds-bootstrap-release.nds is the server's file")
    c.file("GodMode9i.nds", present=False)  # only files for the problems found
    c.file("UNLAUNCH.DSI", present=False)
    c.sec_text("Setup Check", r"TWiLight main menu OK")
    c.sec_text("Setup Check", r"nds-bootstrap release OK")
    c.sec_text("Setup Check", r"nds-bootstrap not found", present=False)
    c.sec_text("Setup Check", r"is damaged", present=False)
    c.status("setup", "WARN")  # only: no NAND backup in the SD root
    c.sec_text("Setup Check", r"No NAND backup found on the card")
    log = install_log(c)
    c.ok("twlmenu-main - -> /_nds/TWiLightMenu/main.srldr: installed" in log and
         "nds-bootstrap-release 1.0.0 -> /_nds/nds-bootstrap-release.nds: installed" in log,
         "install_log.txt has both files")
    rl = open(os.path.join(c.r.card, "DSMedic", "repair_log.txt"), errors="replace").read() if os.path.exists(
        os.path.join(c.r.card, "DSMedic", "repair_log.txt")) else ""
    c.ok("missing or damaged files: 2 files now right, 0 not" in rl, "repair_log.txt: 2 files now right")
    check_tool_gets(c, ["tools.txt", "tools/nds-bootstrap/nds-bootstrap-release.nds", "tools/twlmenu/main.srldr"])


@scenario("twl_list_again", "twl", "dsi", card_twl, args=["--builtin-server", "http://dsmedic.example/",
                                                          "--builtin-key", SERVER_KEY, "--fixes", FIXES_ONLINE,
                                                          "--net-trouble", "closed,cut,ok,busy,ok"],
          desc="The fixes list from the built-in server: no answer, then half of one, then the list. The next time an "
               "error page comes first. Each time it is asked for again, and nothing is said about it")
def _(s):
    s.boot()
    repair_from_menu(s)
    online_check(s, "online_detail", "Fixes list updated", "updated")
    online_check(s, "online_detail", "Fixes list updated", "updated_again")
    s.until("repair list").press("B")
    return s.exit()


@check
def _(c):
    c.exit_ok()
    get = "get fixes.txt: "
    c.wifi(["on", get + "closed", get + "cut", get + "ok", "off", "on", get + "busy", get + "ok", "off"])
    c.ok(card_bytes(c, "DSMedic/fixes.txt") == open(FIXES_ONLINE, "rb").read(), "the list is on the card, whole")
