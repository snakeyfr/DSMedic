"""How things are shown: colours, results in plain words or with scores, hidden IDs, long lists, every menu line.

SPDX-License-Identifier: MIT
"""
from cards import card_twl, card_twl_damaged
from harness import check, check_privacy, scenario, second_start
from pictures import same_area
from pretend_server import BUILTIN, SETTINGS_TESTER
from screens import MENUS, SETTINGS_LINES
from steps import settings_of


@scenario("twl_themes", "twl", "dsi", card_twl, args=("--snap-all",),
          args2=["--snap-all"],
          desc="Colours: the console's favourite colour (blue) from the first frame, then Settings > Colours: each "
               "one is shown as the cursor goes over it, B goes back to the one before, A takes it; the next start "
               "is green from the first frame")
def _(s):
    s.boot()
    s.setting("theme", open_it=False).shot("colours_console").press("A").until("Colours").shot("list")
    s.press("DOWN").until("Colours").shot("colours_pink").press("B").until("Settings").shot("colours_kept")
    s.press("A").until("Colours")
    for _ in range(5):
        s.press("DOWN")
    s.press("A").until("Settings").shot("colours_green").press("B")
    return s.exit()


@second_start
def _(s):
    s.boot()
    return s.exit()


@check
def _(c):
    c.exit_ok()
    first = c.r.first
    # --snap-all keeps every new screen: "splash" is the first frame, before the console is identified
    c.shot_text("splash", r"Identifying your console", run=first)
    c.accent("splash", 218, run=first)
    c.accent("main_menu", 218, run=first)
    c.shot_text("colours_console", r"Colours: Console colour \(Blue\)", run=first)
    c.shot_text("list", r"Aurora|Sunset", present=False, run=first)      # for testers
    c.accent("colours_pink", 331, run=first)
    c.accent("colours_kept", 218, run=first)
    c.shot_text("colours_kept", r"Colours: Console colour \(Blue\)", run=first)
    c.accent("colours_green", 135, run=first)
    c.shot_text("colours_green", r"Colours: Green", run=first)
    c.ok("theme=green" in settings_of(c), "settings.ini: theme=green")
    c.shot_text("splash", r"Identifying your console")
    c.accent("splash", 135)
    c.accent("main_menu", 135)


@scenario("twl_simple_view", "twl", "dsi", card_twl, args2=[],
          desc="The results in plain words, with buttons to tap: a line opens its details. Y shows the scores, which "
               "is kept on the card, so the next start shows them first")
def _(s):
    s.boot().quick_check(shot="simple")
    s.press("DOWN").press("DOWN").press("DOWN").press("DOWN").press("A")   # 4: Memory card
    s.until("storage").shot("simple_details").press("B")
    s.until("results").tap(137, 165).until("msg Report saved").press("A")      # START: Save
    s.until("results").tap(45, 165).until("msg Repair Mode").press("A").until("repair list").press("B")  # X: Repair
    s.until("results").press("Y").until("results scores").shot("scores").tap(220, 165)   # B: Back
    return s.exit()


@second_start
def _(s):
    s.boot().menu("quick").until("results scores", 200000).shot("scores_again")
    s.press("Y").until("results").shot("simple_again").press("B")
    return s.exit()


@check
def _(c):
    c.exit_ok()
    first = c.r.first
    c.ok(first is not None, "first start ran")
    if not first:
        return
    for shot, run in (("simple", first), ("simple_again", None)):
        c.shot_text(shot, r"Your DSi works\. 1 thing could be better\.", run=run)
        c.shot_text(shot, r"Y: show the scores", run=run)
        c.shot_text(shot, r"System settings", run=run)
        c.shot_text(shot, r"Memory card", run=run)
        c.shot_text(shot, r"Check this", run=run)
        c.shot_text(shot, r"Good", run=run)
        c.shot_text(shot, r"Health score \d+ of 100", run=run)
    c.shot_text("simple", r"X: Repair START: Save B: Back", run=first)
    c.shot_text("simple_details", r"Storage / SD Card", run=first)
    for shot, run in (("scores", first), ("scores_again", None)):
        c.shot_text(shot, r"\d+ Storage / SD Card WARN", run=run)
        c.shot_text(shot, r"Y: in plain words", run=run)
    c.report_saved()
    c.ok("results=plain" in settings_of(c), "settings.ini: results=plain after switching back")


@scenario("twl_sysinfo_show_ids", "twl", "dsi", card_twl,
          desc="System Info: Y shows the serial number and MAC address after a question, Y hides them again; "
               "a report saved while they are shown has them, the console ID is never shown")
def _(s):
    s.boot().menu("sysinfo").until("i_console").shot("masked")
    s.press("Y").until("ask Show IDs?").shot("ask_show").press("A")
    s.until("i_console").press("RIGHT").press("RIGHT").press("RIGHT").shot("shown")  # near the end of the page
    s.press("R").press("R").press("R").until("i_wifi").shot("wifi_shown")
    s.press("Y").until("i_wifi").shot("wifi_hidden").press("B")
    s.full_report()
    return s.exit()


@check
def _(c):
    c.exit_ok()
    c.shot_text("masked", r"Y: Show serials & MAC")
    c.shot_text("ask_show", r"The DSi's console ID is never shown")
    c.shot_text("ask_show", r"hidden again when DS Medic starts next time")
    c.shot_text("shown", r"TW1234567890")
    c.shot_text("shown", r"Y: Hide serials & MAC")
    c.shot_text("wifi_shown", r"00:09:BF:12:34:56")
    c.shot_text("wifi_hidden", r"00:09:BF:12:34:56", present=False)
    c.shot_text("wifi_hidden", r"Y: Show serials & MAC")
    check_privacy(c, masked=True)  # hidden again before the report was saved


STATUS = (216, 0, 256, 54)   # the clock and the battery in the header
HEADER = (0, 0, 256, 54)


@scenario("twl_results_scroll", "twl", "dsi", card_twl_damaged,
          desc="A Full Report with more than ten checks: both views of the results scroll, with the keys, a tap on a "
               "row and the scroll bar")
def _(s):
    s.boot().touch_all().display().wifi_scan()
    s.network()
    s.menu("report").until("ask Generate Full Report").press("B").until("msg Report saved", 400000).press("A")
    s.until("results").shot("plain_top")
    s.press("UP").until("results").shot("plain_end")                  # above the first is the last
    s.press("A").until("slots").press("B").until("results")
    s.press("LEFT").until("results").shot("plain_left").press("RIGHT").until("results")
    s.press("Y").until("results scores").shot("list_end")
    s.press("A").until("slots").press("B").until("results scores").shot("list_back")
    s.tap(100, 20 + 0 * 15 + 7).until("results scores").shot("list_tapped")  # a tap selects the row on screen...
    s.tap(100, 20 + 0 * 15 + 7).until("power").press("B")                    # ...and a second one opens it
    s.until("results scores").tap(253, 23).until("results scores").shot("list_bar")  # the scroll bar's top
    s.press("B")
    return s.exit()


@check
def _(c):
    c.exit_ok()
    for shot in ("list_end", "list_back"):                          # also after opening a check and coming back
        c.shot_text(shot, r"Full Report 12/12 100 Battery & Power .* 60 Setup Check FAIL Slot-1 / Slot-2 ")
        c.shot_text(shot, r"NAND Health", present=False)
    c.shot_text("list_tapped", r"Full Report 4/12 100 Battery & Power ")   # the row on the screen, not row 1 of the list
    c.shot_text("list_bar", r"Full Report 1/12 100 NAND Health ")
    c.shot_text("plain_top", r"Full Report 1/12 Internal memory ")
    c.shot_text("plain_top", r"Game card slots", present=False)
    c.shot_text("plain_end", r"Full Report 12/12 Battery .* Homebrew setup .* Fix the setup Game card slots ")
    c.shot_text("plain_left", r"Full Report 2/12 System settings ")


@scenario("twl_status_bar", "twl", "dsi", card_twl,
          desc="The clock and the battery in the header keep up while a menu, a question or a message waits")
def _(s):
    s.boot().shot("menu_start").wait(3700).shot("menu_later")
    s.add("charger on").wait(70).shot("menu_charging")
    s.press("DOWN").until("DS Medic").press("UP").until("DS Medic").shot("menu_drawn_again")
    s.add("charger off").wait(70).shot("menu_unplugged")
    s.setting("diag").until("Diagnostics")
    s.press("DOWN").press("DOWN").press("DOWN").press("DOWN").press("A").until("ask Delete my data")
    s.shot("msg_start").wait(3700).shot("msg_later").press("B").until("Diagnostics").press("B").until("Settings")
    s.press("B")
    s.menu("exit").until("ask Exit").shot("ask_start").wait(3700).shot("ask_later").press("B")
    return s.exit()


@check
def _(c):
    c.exit_ok()
    for shot, t in (("menu_start", "10:00"), ("menu_later", "10:01"), ("msg_start", "10:01"), ("msg_later", "10:02"),
                    ("ask_start", "10:02"), ("ask_later", "10:03")):
        c.shot_text(shot, r"^ ?" + t)
    same_area(c, "menu_later", "menu_charging", STATUS, same=False, what="battery")
    same_area(c, "menu_later", "menu_unplugged", HEADER)
    # what is drawn on its own looks exactly like a header drawn whole, and nothing else on the screen changes
    same_area(c, "menu_charging", "menu_drawn_again", HEADER)
    for a, b in (("menu_start", "menu_later"), ("menu_later", "menu_charging"), ("msg_start", "msg_later"),
                 ("ask_start", "ask_later")):
        same_area(c, a, b, (0, 0, 216, 192), what="the screen left of the corner")
        same_area(c, a, b, (216, 54, 256, 192), what="the screen below the corner")


@scenario("twl_privacy_switch", "twl", "dsi", card_twl,
          desc="IDs shown while the checks run, then hidden again: nothing private stays in the results or goes into "
               "a report; shown once more they are back")
def _(s):
    s.boot().menu("settings").until("Settings").press("A").until("Settings").press("B")   # privacy mode off
    s.simple("nand", "nand")
    s.simple("storage", "storage", "storage_shown")
    s.wifi_scan()
    s.network()
    s.menu("settings").until("Settings").press("A").until("Settings").shot("settings_on").press("B")   # on again
    s.menu("report").until("ask Generate Full Report").press("B").until("msg Report saved", 400000).press("A")
    s.until("results").press("B")
    s.menu("settings").until("Settings").press("A").until("Settings").press("B")   # off once more
    s.sysinfo()
    return s.exit()


@check
def _(c):
    c.exit_ok()
    c.shot_text("settings_on", r"Privacy mode: ON")
    c.report_saved()
    check_privacy(c, masked=True)
    c.text(r"HomeNet|CoffeeShop|192\.168\.|TW1234567890|SD serial \.+ [0-9A-F]{8}", "report", present=False)
    c.text(r"SD serial \.+ \(hidden\)", "report")
    c.text(r"IP address \.+ \(hidden\)", "report")
    c.text(r"Wi-Fi radio works: 7 network", "report")      # the results themselves stay
    c.text(r"Internet: FULL", "report")
    c.sec_text("Storage / SD Card", r"SD serial \.+ 12345678")
    c.sec_text("Wi-Fi Scan", r"Strongest \.+ HomeNet")
    c.sec_text("Network", r"IP address \.+ 192\.168\.1\.50")
    c.sec_text("Network", r"Gateway \.+ 192\.168\.1\.1")
    c.sec_text("NAND", r"Serial \.+ TW1234567890")
    c.sec_text("Storage", r"SD serial \.+ 12345678")
    c.sec_text("Wi-Fi", r"MAC address \.+ 00:09:BF:12:34:56")


@scenario("twl_menus_dpad", "twl", "dsi", card_twl, settings=SETTINGS_TESTER, args=BUILTIN,
          unlocked="files",
          desc="Every tile and every menu line once with the + Control Pad: the names and descriptions fit")
def _(s):
    s.boot()
    s.dpad = True
    for i in range(len(s.entries("home"))):
        s.press("RIGHT").shot(f"home_{i}")
    s.press("DOWN").shot("home_down").press("UP").shot("home_up").press("UP").shot("home_wrap").press("DOWN")
    s.shot("home_back").press("B").until("ask Exit").shot("home_exit").press("B")   # B on the start screen asks, too
    for menu in ("tests", "more"):
        s.menu(menu).until(MENUS[menu][0])
        for i in range(len(s.entries(menu))):
            s.shot(f"{menu}_{i}").press("RIGHT")
        s.shot(f"{menu}_wrap").press("B")
    for menu, title in [(m, MENUS[m][0]) for m in ("wireless", "card", "system", "reports", "about")] + [
            ("settings", "Settings")]:
        s.menu(menu).until(title)
        for i in range(len(MENUS[menu][2] if menu in MENUS else SETTINGS_LINES)):
            s.shot(f"{menu}_{i}").press("DOWN")
        s.press("B")
    return s.exit()


@check
def _(c):
    c.exit_ok()
    c.shot_text("home_0", r"Battery Health Test A guided")
    c.shot_text("home_6", r"Quick Health Check Checks the whole console")      # once around
    c.shot_text("home_down", r"Battery Health Test A guided")
    c.shot_text("home_up", r"Quick Health Check Checks the whole console")
    c.shot_text("home_wrap", r"More Tools to install, updates, settings")
    c.shot_text("home_exit", r"Leave DS Medic and return to the loader\?")
    c.shot_text("tests_wrap", r"Display Test pictures for dead pixels")
    c.shot_text("tests_7", r"NAND Health The DSi's internal memory")
    c.shot_text("more_wrap", r"Install Tools Tools and replacement files")
    c.shot_text("card_3", r"File Check \(beta\) Size and checksums")
