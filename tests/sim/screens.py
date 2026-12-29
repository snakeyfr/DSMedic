"""The user in the tests: a script that taps and presses its way through DS Medic's screens.

Script writes the lines that the simulator and the emulator play ("until" waits for a screen, "press" and "tap" use
the buttons and the touch screen, "shot" takes a picture). MENUS says where everything is, so a test only names what
it opens: s.menu("firmware") goes there from wherever the last test ended.
"""
import os
import re

from config import RELEASED_AS

# What stands on each screen, in its order: the title, how it looks, and the names used in the tests. The first five
# are the tabs. "tiles" are on the first tab, "grid" is the one with the parts of the console, the others are lists.
MENUS = {
    "check": ("DS Medic", "tiles", ["quick", "checkup", "battery", "stress", "results"]),
    "tests": ("All Tests", "grid", ["display tests", "touch tests", "buttons", "sound tests", "cameras", "wifi tests",
                                    "card tests", "nand", "power tests", "chip tests", "slot tests", "setup",
                                    "live tile", "stress tile"]),
    "repair": ("Repair Mode", "list", []),
    "info": ("System Info", "list", ["i_console", "i_cpu", "i_fw", "i_wifi", "i_power", "i_clock", "i_storage", "i_nand",
                                     "i_slots", "i_regs", "i_soft", "live", "report", "share", "history"]),
    "more": ("More", "list", ["tools", "updates", "settings", "feedback", "about", "exit"]),
    "display tests": ("Display", "list", ["display", "screenlab", "hinge"]),
    "touch tests": ("Touch Screen", "list", ["touch", "accuracy", "steady", "paint", "touch live"]),
    "sound tests": ("Sound", "list", ["audio", "loop", "soundlab"]),
    "wifi tests": ("Wi-Fi", "list", ["wifi", "network", "signal"]),
    "card tests": ("Memory Card", "list", ["storage", "speed", "fakecard", "readtest", "files", "space"]),
    "power tests": ("Battery & Power", "list", ["gauge", "runtime", "led"]),
    "chip tests": ("Chips & Memory", "list", ["chips", "memory", "firmware", "clock", "drift"]),
    "slot tests": ("Card Slots", "list", ["slots", "gamecard"]),
    "updates": ("Updates", "list", ["main", "beta", "tester", "better_build", "all_versions", "ask_updates"]),
    "settings": ("Settings", "list", ["theme", "lang", "privacy", "diagnostics", "unlock", "tester", "thorough",
                                      "experimental"]),
    "about": ("About", "list", ["about_app", "ai", "changelog", "website", "github"]),
}
TABS = list(MENUS)[:5]
FEATURES = ["signal", "files", "readtest", "space", "gamecard", "history"]  # entries that have to be unlocked
REPAIR_TOOLS = ["run", "pixels", "online", "photos", "backup", "check", "log"]  # the last lines of Repair Mode
NAND_TOOLS = ["photos", "backup", "check"]  # those of them that need a DSi's NAND

# The first tab: where each tile is (x, y, width, height), and the way to it from the first one with the + Control Pad.
CHECK_TILES = {"quick": (6, 5, 244, 48, ""), "checkup": (6, 58, 119, 39, "DOWN"),
               "battery": (131, 58, 119, 39, "DOWN RIGHT"), "stress": (6, 101, 119, 39, "DOWN DOWN"),
               "results": (131, 101, 119, 39, "DOWN DOWN RIGHT")}
GRID_COLUMNS, GRID_TILES = 4, 12  # of the second tab

TARGETS = [(x, y) for y in (24, 96, 167) for x in (24, 128, 231)]  # of the touch accuracy test
INFO_PAGES = [n for n in MENUS["info"][2] if n.startswith("i_")]


def way_to(name):
    """The tab and the menu to go through to `name`."""
    if name in TABS:
        return []
    menu = next(m for m, (_, _, names) in MENUS.items() if name in names)
    return way_to(menu) + [menu]


def start_notice(edition, profile, card):
    """What DS Medic says first when it starts: "basic" (the Basic Health Check, and why), "build" (another build does
    more here) or None. The rules are in src/app/app.c."""
    p = os.path.join(card, "DSMedic", "settings.ini")
    ini = open(p, errors="replace").read() if os.path.exists(p) else ""
    if profile in ("dsi", "3ds"):
        return "build" if edition == "flash" and "dsi_mode_notice=off" not in ini else None
    seen = re.search(r"^last_version=\S", ini, re.M)
    return "basic" if not seen or (profile == "dsi-dsmode" and edition != "flash") else None


class Script:
    def __init__(self, basic, dsi_dsmode=False, unlocked="", notice=None, nand=False):
        self.lines = []
        self.notice = notice
        self.basic = basic
        self.dsi_dsmode = dsi_dsmode
        self.nand = nand  # DS Medic can reach a DSi's NAND
        self.unlocked = unlocked.split()
        self.tester = False  # the Tester branch is unlocked: Updates shows it
        self.better_build = notice == "build"  # another build does more here: Updates has it
        self.tab = "check"  # the tab that is open
        self.path = []  # the menus that are open on it
        self.dpad = False  # True: only the buttons are used, no taps
        self.tile = 0  # the tile of the second tab that is chosen

    def add(self, *lines):
        self.lines.extend(lines)
        return self

    def wait(self, n):
        return self.add(f"wait {n}")

    def press(self, keys, n=2):
        return self.add(f"press {keys} {n}")

    def tap(self, x, y, n=3):
        return self.add(f"tap {x} {y} {n}")

    def until(self, name, limit=None):
        if name == "DS Medic":
            self.go("check")
        if limit:
            self.add(f"limit {limit}")
        self.add(f"until {name}")
        if limit:
            self.add("limit 30000")
        return self

    def shot(self, name):
        return self.add(f"shot {name}")

    # -- where things are ---------------------------------------------------
    def entries(self, menu):
        """What is on a screen of this console."""
        # a DSi in DS mode shows NAND and Cameras too, dimmed: they say why they can't run (not in the Flashcart build)
        gone = ["nand", "cameras"] if self.basic and not self.dsi_dsmode else []
        gone += [n for n in ("tester", "better_build") if not getattr(self, n)]
        gone += [n for n in FEATURES if n not in self.unlocked]
        names = [n for n in MENUS[menu][2] if n not in gone]
        return names[:GRID_TILES] if MENUS[menu][1] == "grid" else names

    def back_to(self, depth):
        """Leaves menus until only the first `depth` on the tab are open."""
        while len(self.path) > depth:
            self.add(f"until {MENUS[self.path.pop()][0]}", "press B 2")
        return self

    def go(self, tab):
        """To one of the five tabs."""
        self.back_to(0).add(f"until {MENUS[self.tab][0]}")
        if tab == self.tab:
            return self
        here, there = TABS.index(self.tab), TABS.index(tab)
        if self.dpad:
            step = 1 if there > here else -1
            for i in range(here + step, there + step, step):
                self.press("R" if step > 0 else "L").add(f"until {MENUS[TABS[i]][0]}")
        else:
            self.tap(26 + 51 * there, 178)
        self.tab = tab
        return self.add(f"until {MENUS[tab][0]}")

    def first_line(self, lines=16):
        """To the first line of a list: LEFT goes up one screen, which are four lines or more."""
        for _ in range(1 + lines // 4):
            self.press("LEFT")
        return self

    def to_tile(self, name):
        """On the second tab: opens a part of the console."""
        there = self.entries("tests").index(name)
        col, row = there % GRID_COLUMNS, there // GRID_COLUMNS
        across = ["RIGHT"] * (col - self.tile % GRID_COLUMNS) + ["LEFT"] * (self.tile % GRID_COLUMNS - col)
        down = ["DOWN"] * (row - self.tile // GRID_COLUMNS) + ["UP"] * (self.tile // GRID_COLUMNS - row)
        self.tile = there
        if not self.dpad:
            return self.tap(34 + 62 * col, 28 + 53 * row)
        for key in across + down if "DOWN" in down else down + across:  # the last row may not have every column
            self.press(key)
        return self.press("A")

    def choose(self, menu, name):
        """On a screen: opens one of its entries."""
        look = MENUS[menu][1]
        if look == "grid":
            return self.to_tile(name)
        if look == "tiles":
            x, y, w, h, keys = CHECK_TILES[name]
            if not self.dpad:
                return self.tap(x + w // 2, y + h // 2)
            for key in ["UP", "UP"] + keys.split():
                self.press(key)
            return self.press("A")
        names = self.entries(menu)
        self.first_line(len(names))
        for _ in range(names.index(name)):
            self.press("DOWN")
        return self.press("A")

    def menu(self, name):
        """Opens something, through the tab and the menu it is on. The next menu() or until("DS Medic") leaves them
        again."""
        if name in TABS:
            return self.go(name)
        tab, *way = way_to(name)
        if way and tab == "tests" and len(self.entries(way[-1])) == 1:
            name = way.pop()  # a part with a single test has no menu
        if self.tab != tab:
            self.go(tab)
        if self.path != way:
            self.back_to(0)
            for m in way:
                self.add(f"until {MENUS[tab][0]}").choose(tab, m)
                self.path.append(m)
        here = self.path[-1] if self.path else tab
        return self.add(f"until {MENUS[here][0]}").choose(here, name)

    # -- flows --------------------------------------------------------------
    def boot(self):
        if self.notice == "basic":
            self.until("msg Basic Health Check").shot("basic_notice").press("A")
        elif self.notice == "build":
            self.until("ask3 DSi mode detected").shot("build_notice").press("B")
        return self.until("DS Medic").shot("main_menu")

    def news(self, online=True, thorough="B", shots=True):
        """What it says at the first start after an update. online: also what is new about going online. thorough: the
        answer to the question about the thorough checks."""
        said = [("msg What's new in " + RELEASED_AS, "whats_new", "A")]
        said += [("msg What goes online", "goes_online", "A")] if online else []
        for title, shot, key in said + [("ask3 Thorough checks", "ask_thorough", thorough)]:
            self.until(title)
            if shots:
                self.shot(shot)
            self.press(key)
        return self

    def setting(self, name, open_it=True):
        """Settings: to one of its lines, and A."""
        self.menu("settings").until("Settings").first_line(8)
        for _ in range(MENUS["settings"][2].index(name)):
            self.press("DOWN")
        return self.press("A") if open_it else self

    def pages(self, name, n=3):
        """A long page: shots of its top and of what comes further down, all with the same name."""
        self.shot(name)
        for _ in range(n - 1):
            self.press("RIGHT").shot(name)
        return self

    def view_back(self, sec, shot=None, limit=None):
        self.until(sec, limit)
        if shot:
            self.shot(shot)
        return self.press("B")

    def quick_check(self, shot="quick_results", offer=None):
        """offer: the key that answers the Repair Mode offer shown when the checks find something to repair
        (A = open Repair Mode, B = see the results)."""
        self.menu("quick")
        if offer:
            self.until("ask Problems found", 200000).shot(shot + "_offer").press(offer)
            if offer == "A":
                return self
        self.until("results", 200000).shot(shot)
        return self

    def save_report(self, exists=None):
        """From a results screen: START, handle an existing report, confirm."""
        self.press("START")
        if exists:
            self.until("ask3 Report already exists").shot("report_exists").press(exists)
        return self.until("msg Report saved").shot("report_saved").press("A").until("results")

    def full_report(self, thorough=False, exists=None, offer=None):
        self.menu("report").until("ask Generate Full Report").press("A" if thorough else "B")
        if exists:
            self.until("ask3 Report already exists", 400000).press(exists)
        self.until("msg Report saved", 400000).shot("full_report_saved").press("A")
        if offer:
            self.until("ask Problems found").press(offer)
        self.until("results").shot("full_report_results")
        return self.press("B")

    def sysinfo(self, shots=True):
        self.menu("i_console")
        for i, page in enumerate(INFO_PAGES):
            self.until(page)
            if shots:
                self.shot("sysinfo_" + page[2:])
            if i + 1 < len(INFO_PAGES):
                self.press("R")
        return self.press("B")

    def buttons(self, bounce=None, skip=(), lid=True):
        self.menu("buttons").until("msg Buttons & Hinge").press("A").until("buttons")
        for k in ["A", "B", "SELECT", "START", "RIGHT", "LEFT", "UP", "DOWN", "R", "L", "X", "Y"]:
            if k in skip:
                continue
            if k == bounce:
                self.add(f"bounce {k}")
            self.press(k, 6).wait(4)
        if lid:
            self.add("lid close").wait(30).add("lid open").wait(10)
        self.shot("buttons_live")
        self.tap(200, 178)
        return self

    def touch_all(self):
        self.menu("touch")
        for (x, y) in TARGETS:
            self.until("touch_accuracy").tap(x, y, 40)
        self.until("touch_accuracy_result").shot("touch_accuracy").press("A")
        self.until("touch_jitter").tap(128, 96, 200).until("touch_jitter_result").shot("touch_jitter").press("A")
        self.until("touch_paint_start").shot("touch_paint_start").add("scribble")
        self.until("touch_paint").shot("touch_paint")
        return self.until("touch").shot("touch_report").press("B")

    def display(self, answers=("B", "B", "B"), backlight="A", backlight_ok="A"):
        self.menu("display").until("msg Display test").press("A").until("Red").shot("display_red")
        for i in range(10):  # Red -> Green -> ... -> Edges & grid -> questions
            self.press("A")
            if i == 5:
                self.until("Colour bars").shot("display_bars")
            if i == 7:
                self.until("Checkerboard").wait(190).shot("display_checker")  # label hidden after 3 s
            if i == 8:
                self.until("Edges & grid").shot("display_grid")
        for a in answers:
            self.until("ask Display test").press(a)
        self.until("ask Backlight test").press(backlight)
        if backlight == "A":
            self.until("backlight").shot("backlight").until("ask Backlight test", 5000).press(backlight_ok)
        return self.until("display").shot("display_report").press("B")

    def audio(self, loud=6000, answers=("A", "A", "A")):
        self.menu("audio").until("ask Audio test").press("A")
        for title, a in zip(("Left speaker", "Right speaker", "Frequency sweep"), answers):
            self.until(f"ask {title}").press(a)
        self.until("Microphone: stay quiet").shot("mic_quiet")
        self.until("Microphone: make noise").add(f"mic {loud}").wait(100).shot("mic_loud")
        self.until("audio").add("mic 60").shot("audio_report")
        return self.press("B")

    def cameras(self):
        self.menu("cameras").until("camera_inner_start").wait(80).shot("camera_inner").press("A")
        self.until("ask Inner camera").press("A")
        self.until("camera_outer_start").wait(80).shot("camera_outer").press("A")
        self.until("ask Outer camera").press("A")
        return self.until("camera").shot("camera_report").press("B")

    def wifi_scan(self):
        self.menu("wifi").until("wifi_scanning").wait(200).shot("wifi_scanning")
        self.until("wifi_scan", 2000).shot("wifi_scan").press("A")
        return self.until("wifi").shot("wifi_report").press("B")

    def network(self):
        self.menu("network").until("ask Network Test").press("A")
        return self.until("network", 20000).shot("network_report").press("B")

    def simple(self, item, sec, shot=None, limit=200000):
        return self.menu(item).view_back(sec, shot, limit)

    def exit(self):
        return self.menu("exit").until("ask Exit").press("A")

    # -- Repair Mode ----------------------------------------------------------
    def repair_tool(self, name, shot=None):
        """Repair Mode: opens one of its tools, which are the last lines of its list."""
        tools = [t for t in REPAIR_TOOLS if self.nand or t not in NAND_TOOLS]
        self.until("Repair Mode").first_line()
        for _ in range(len(tools) - tools.index(name)):  # before the first line comes the last one
            self.press("UP")
        if shot:
            self.shot(shot)
        return self.press("A")

    def repair_first(self):
        """Back to the first line of its list."""
        return self.until("Repair Mode").first_line()

    # -- diagnostics ----------------------------------------------------------
    def consent(self, key="A", shot="consent"):
        """The question at the first start: A = OK, B = Opt out."""
        return self.until("ask Diagnostics").shot(shot).press(key)

    def upload_prompt(self, key, shot=None):
        """"Upload info?" after a test: A = Upload, Y = Don't ask again, B = Not now."""
        self.until("ask3 Upload info?")
        if shot:
            self.shot(shot)
        return self.press(key)

    def diag_button(self):
        """The button on the first tab (SELECT)."""
        return self.until("DS Medic").press("SELECT")

    def send_now(self):
        """The same, and yes: a report of everything so far."""
        return self.diag_button().until("ask Send Diagnostics").press("A")

    def send_info_only(self):
        """The same before any test: what the console says about itself."""
        return self.diag_button().until("ask3 Send Diagnostics").press("Y").until("ask Send Diagnostics").press("A")

    def text(self):
        return "\n".join(self.lines) + "\n"
