"""How things are shown: colours, results, hidden IDs, long lists, every menu line.

SPDX-License-Identifier: MIT
"""
from cards import card_twl, card_twl_damaged
from harness import check, check_privacy, scenario, second_start
from pictures import same_area, shot_area
from pretend_server import BUILTIN, SETTINGS_ASKS
from screens import CHECK_TILES, MENUS, TABS
from signing import ALL_UNLOCKED
from steps import settings_of


@scenario("twl_themes", "twl", "dsi", card_twl, args=("--snap-all",),
          args2=["--snap-all"],
          desc="Colours: Ocean at the first start, then Settings > Colours: each one is shown as the cursor goes over "
               "it, B goes back to the one before, A takes it; the next start has Mint, the look of 1.4 and 1.5, from "
               "the first frame, and then takes the console's favourite colour (blue)")
def _(s):
    s.boot()
    s.setting("theme", open_it=False).shot("colours_ocean").press("A").until("Colours").shot("list")
    for _ in range(4):
        s.press("DOWN")
    s.until("Colours").shot("colours_rose").press("B").until("Settings").shot("colours_kept")
    s.press("A").until("Colours").press("DOWN").press("A").until("Settings").shot("colours_mint").press("B")
    return s.exit()


@second_start
def _(s):
    s.boot().setting("theme").until("Colours")
    for _ in range(5):
        s.press("DOWN")
    s.press("A").until("Settings").shot("colours_console").press("A").until("Colours")
    for _ in range(6):
        s.press("DOWN")
    s.press("A").until("Settings").shot("colours_green").press("B")
    return s.exit()


@check
def _(c):
    c.exit_ok()
    first = c.r.first
    # --snap-all keeps every new screen: "splash" is the first frame, before the console is identified
    c.shot_text("splash", r"Identifying your console", run=first)
    c.accent("splash", 165, tol=30, run=first)  # the logo is green with every palette
    c.accent("main_menu", 214, run=first)
    c.shot_text("colours_ocean", r"Colours Ocean \(default 2\)", run=first)
    c.shot_text("list", r"Aurora|Sunset", present=False, run=first)      # for testers
    c.accent("colours_rose", 338, run=first)
    c.accent("colours_kept", 214, run=first)
    c.shot_text("colours_kept", r"Colours Ocean \(default 2\)", run=first)
    c.accent("colours_mint", 157, run=first)
    c.shot_text("colours_mint", r"Colours Mint \(default 1\)", run=first)
    c.shot_text("splash", r"Identifying your console")
    c.accent("splash", 165, tol=30)
    c.accent("main_menu", 157)
    c.accent("colours_console", 218)
    c.shot_text("colours_console", r"Colours Console colour \(Blue\)")
    c.accent("colours_green", 135)
    c.shot_text("colours_green", r"Colours Green")
    c.ok("theme=green" in settings_of(c), "settings.ini: theme=green")


@scenario("twl_results_view", "twl", "dsi", card_twl,
          desc="The results, with buttons to tap: a line opens its details, and the three buttons save, repair and go back")
def _(s):
    s.boot().quick_check(shot="results")
    s.press("DOWN").press("DOWN").press("DOWN").press("DOWN").press("A")   # 4: Memory card
    s.until("storage").shot("details").press("B")
    s.until("results").tap(125, 177).until("msg Report saved").press("A")  # START: Save
    s.until("results").tap(215, 177).until("Repair Mode").shot("repair").tap(128, 177)  # X: Repair, and its Back button
    s.until("results").tap(30, 177).until("DS Medic").shot("home")  # B: Back
    s.menu("results").until("results").shot("again").press("B")
    return s.exit()


@check
def _(c):
    c.exit_ok()
    c.shot_text("results", r"1 thing to check 8 parts checked")
    c.shot_text("results", r"System settings Good")
    c.shot_text("results", r"Memory card Format the card again")
    c.shot_text("results", r"Back Save Repair B START X")
    c.shot_text("results", r"\b\d+ ?/ ?100\b|score", present=False)     # nothing is worked out from the results
    c.shot_text("details", r"Storage / SD Card .* Check this .* 1 warning")
    c.shot_text("repair", r"What the checks found FAT32 with only 2013 clusters|What the checks found Format the card again")
    c.shot_text("home", r"1 thing to check 8 parts checked")
    c.shot_text("again", r"1 thing to check 8 parts checked .* Memory card Format the card again")
    c.report_saved()
    c.text(r"^RESULT: 0 with a problem, 1 to check, 7 fine", "report")


@scenario("twl_sysinfo_show_ids", "twl", "dsi", card_twl,
          desc="System Info: Y shows the serial number and MAC address after a question, Y hides them again; "
               "a report saved while they are shown has them, the console ID is never shown")
def _(s):
    s.boot().menu("i_console").until("i_console").shot("masked")
    s.press("Y").until("ask Show IDs?").shot("ask_show").press("A")
    s.until("i_console")
    for _ in range(6):
        s.press("RIGHT")
    s.shot("shown")  # the end of the page
    s.press("R").press("R").press("R").until("i_wifi").shot("wifi_shown")
    s.press("Y").until("i_wifi").shot("wifi_hidden").press("B")
    s.full_report()
    return s.exit()


@check
def _(c):
    c.exit_ok()
    c.shot_text("masked", r"Back Show IDs Run again B Y X")
    c.shot_text("ask_show", r"The DSi's console ID is never shown")
    c.shot_text("ask_show", r"hidden again when DS Medic starts next time")
    c.shot_text("shown", r"TW1234567890")
    c.shot_text("shown", r"Back Hide IDs Run again B Y X")
    c.shot_text("wifi_shown", r"00:09:BF:12:34:56")
    c.shot_text("wifi_hidden", r"00:09:BF:12:34:56", present=False)
    c.shot_text("wifi_hidden", r"Back Show IDs Run again B Y X")
    check_privacy(c, masked=True)  # hidden again before the report was saved


STATUS = (190, 0, 256, 18)  # the clock and the battery in the bar at the top
BAR = (0, 0, 256, 18)


@scenario("twl_results_scroll", "twl", "dsi", card_twl_damaged,
          desc="A Full Report with twelve checks: the list of results scrolls, with the keys and with the stylus")
def _(s):
    s.boot().touch_all().display().wifi_scan()
    s.network()
    s.menu("report").until("ask Generate Full Report").press("B").until("msg Report saved", 400000).press("A")
    s.until("results").shot("top")
    s.press("UP").shot("end")  # above the first is the last
    s.press("A").until("slots").press("B").until("results").shot("back")
    s.press("DOWN").shot("around")
    s.press("RIGHT").press("RIGHT").shot("right").press("LEFT").press("LEFT").press("LEFT").shot("left")  # by screens
    s.add("drag 128 150 128 20 12").wait(60).shot("dragged")  # moves the list and chooses nothing
    s.press("B")
    return s.exit()


@check
def _(c):
    c.exit_ok()
    c.shot_text("top", r"12 parts checked")
    for shot in ("top", "around", "left"):
        c.shot_text(shot, r"Internal memory .* RAM ")
        c.shot_text(shot, r"Game card slots", present=False)
    for shot in ("end", "back"):  # also after opening a check and coming back
        c.shot_text(shot, r"Homebrew setup .* Game card slots ")
        c.shot_text(shot, r"Internal memory", present=False)
    c.shot_text("right", r"Internal memory", present=False)
    c.shot_text("dragged", r"Internal memory", present=False)


@scenario("twl_status_bar", "twl", "dsi", card_twl,
          desc="The clock and the battery in the bar keep up while a menu, a question or a message waits")
def _(s):
    s.boot().shot("menu_start").wait(3700).shot("menu_later")
    s.add("charger on").wait(70).shot("menu_charging")
    s.press("DOWN").until("DS Medic").press("UP").until("DS Medic").shot("menu_drawn_again")
    s.add("charger off").wait(70).shot("menu_unplugged")
    s.setting("diagnostics").until("Diagnostics")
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
        c.shot_text(shot, r"^[A-Z][\w ]+ " + t)
    same_area(c, "menu_later", "menu_charging", STATUS, same=False, what="battery")
    same_area(c, "menu_later", "menu_unplugged", BAR)
    # what is drawn on its own looks exactly like a bar drawn whole, and nothing else on the screen changes
    same_area(c, "menu_charging", "menu_drawn_again", BAR)
    for a, b in (("menu_start", "menu_later"), ("menu_later", "menu_charging"), ("msg_start", "msg_later"),
                 ("ask_start", "ask_later")):
        same_area(c, a, b, (0, 0, 190, 192), what="the screen left of the corner")
        same_area(c, a, b, (190, 18, 256, 192), what="the screen below the corner")


@scenario("twl_privacy_switch", "twl", "dsi", card_twl,
          desc="IDs shown while the checks run, then hidden again: nothing private stays in the results or goes into "
               "a report; shown once more they are back")
def _(s):
    s.boot().setting("privacy").until("Settings").press("B")  # privacy mode off
    s.simple("nand", "nand")
    s.simple("storage", "storage", "storage_shown")
    s.wifi_scan()
    s.network()
    s.setting("privacy").until("Settings").shot("settings_on").press("B")  # on again
    s.menu("report").until("ask Generate Full Report").press("B").until("msg Report saved", 400000).press("A")
    s.until("results").press("B")
    s.setting("privacy").until("Settings").press("B")  # off once more
    s.sysinfo()
    return s.exit()


@check
def _(c):
    c.exit_ok()
    c.shot_text("settings_on", r"Privacy mode ON: serial numbers")
    c.report_saved()
    check_privacy(c, masked=True)
    c.text(r"HomeNet|CoffeeShop|192\.168\.|TW1234567890|SD serial \.+ [0-9A-F]{8}", "report", present=False)
    c.text(r"SD serial \.+ \(hidden\)", "report")
    c.text(r"IP address \.+ \(hidden\)", "report")
    c.text(r"Wi-Fi receives: 7 network", "report")      # the results themselves stay
    c.text(r"Internet: FULL", "report")
    c.sec_text("Storage / SD Card", r"SD serial \.+ 12345678")
    c.sec_text("Wi-Fi Scan", r"Strongest \.+ HomeNet")
    c.sec_text("Network", r"IP address \.+ 192\.168\.1\.50")
    c.sec_text("Network", r"Gateway \.+ 192\.168\.1\.1")
    c.sec_text("NAND", r"Serial \.+ TW1234567890")
    c.sec_text("Storage", r"SD serial \.+ 12345678")
    c.sec_text("Wi-Fi", r"MAC address \.+ 00:09:BF:12:34:56")


# A way around the first tab, and the tile that each key leads to.
AROUND = [("DOWN", "checkup"), ("RIGHT", "battery"), ("DOWN", "results"), ("LEFT", "stress"), ("UP", "checkup"),
          ("UP", "quick"), ("UP", "quick"), ("DOWN", "checkup")]


def chosen_tile(c, shot):
    """The tile of the first tab that is chosen in this shot: its edge is two pixels wide, not one."""
    for name, (x, y, w, h, _) in CHECK_TILES.items():
        row = shot_area(c, shot, x, 198 + y + h // 2, x + 2, 198 + y + h // 2 + 1)
        if row and row[0][:3] == row[0][3:]:
            return name
    return None


@scenario("twl_menus_dpad", "twl", "dsi", card_twl, settings=SETTINGS_ASKS, args=BUILTIN, tester=ALL_UNLOCKED,
          desc="Every tile and every menu line once with the + Control Pad: the names and descriptions fit")
def _(s):
    s.boot()
    s.dpad = s.tester = True
    for tab in TABS + TABS[:1]:
        s.go(tab).shot(f"tab_{tab}")
    s.press("B").until("ask Exit").shot("exit_first").press("B")  # B on the first tab asks, too
    s.go("more").press("B")
    s.tab = "check"  # on the others it goes to the first
    s.until("DS Medic").shot("b_from_more")
    for i, (key, _) in enumerate(AROUND):
        s.press(key).shot(f"check_{i}")
    s.go("tests")
    for i in range(len(s.entries("tests"))):  # line by line
        s.shot(f"tests_{i}")
        if i % 4 == 3:
            s.press("LEFT").press("LEFT").press("LEFT").press("DOWN")
        else:
            s.press("RIGHT")
    s.press("UP").press("UP").shot("tests_top")
    for menu in [m for m, (_, look, names) in MENUS.items() if look == "list" and names]:
        if len(s.entries(menu)) == 1:
            continue
        s.menu(menu).until(MENUS[menu][0]).first_line(len(s.entries(menu)))
        shot = menu.replace(" ", "_")
        for i in range(len(s.entries(menu))):
            s.shot(f"{shot}_{i}").press("DOWN")
        s.shot(f"{shot}_around")
        if menu not in TABS:
            s.press("B")
    return s.exit()


@check
def _(c):
    c.exit_ok()
    c.shot_text("exit_first", r"Leave DS Medic and return to the loader\?")
    same_area(c, "tab_check", "b_from_more", (0, 198, 256, 390), what="the first tab")
    for i, (key, tile) in enumerate(AROUND):
        got = chosen_tile(c, f"check_{i}")
        c.ok(got == tile, f"check_{i}: {key} leads to {tile} (got {got})")
    c.shot_text("tests_0", r"Display Test pictures for stuck or dark dots")
    c.shot_text("tests_7", r"NAND Health The DSi's internal memory")
    c.shot_text("tests_11", r"Setup Check: TWiLight Menu")
    c.shot_text("card_tests_4", r"File Check \(beta\) Size and checksums")
    for menu, (_, look, names) in MENUS.items():
        if look == "list" and names and menu not in ("slot tests",):
            shot = menu.replace(" ", "_")
            same_area(c, f"{shot}_0", f"{shot}_around", (0, 20, 256, 192), what="the first line")
