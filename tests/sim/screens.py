"""The user in the tests: a script that taps and presses its way through DS Medic's screens.

Script writes the lines that the simulator and the emulator play ("until" waits for a screen, "press" and "tap" use
the buttons and the touch screen, "shot" takes a picture). MENUS says where everything is, so a test only names what
it opens: s.menu("firmware") goes there from wherever the last test ended.
"""
import os
import re

# What stands on each menu, in its order: the title on the screen, how it looks, and the names used in the tests.
#   "wide"  the start screen: one big button across it, the others below in two columns
#   2 or 3  buttons in two or three columns
#   "list"  lines
MENUS = {
    "home": ("DS Medic", "wide", ["quick", "battery", "tests", "repair", "sysinfo", "reports", "more"]),
    "tests": ("All Tests", 3, ["display", "touch", "buttons", "audio", "cameras", "wireless", "card", "nand", "power",
                               "system", "setup", "moretests"]),
    "wireless": ("Wi-Fi", "list", ["wifi", "network", "signal"]),
    "card": ("Memory Card", "list", ["storage", "speed", "fakecard", "files", "readtest", "space"]),
    "power": ("Battery & Power", "list", ["gauge", "runtime", "led"]),
    "system": ("System", "list", ["firmware", "memory", "clock", "slots", "gamecard"]),
    "reports": ("Reports", "list", ["report", "diag", "share", "history"]),
    "more": ("More", 2, ["tools", "updates", "settings", "feedback", "about", "exit"]),
    "updates": ("Updates", "list", ["main", "beta", "tester", "better_build", "all_versions"]),
    "about": ("About", "list", ["about_app", "ai", "changelog", "website", "github"]),
}
FEATURES = ["signal", "files", "readtest", "space", "gamecard", "history"]  # entries that have to be unlocked
SETTINGS_LINES = ["privacy", "thorough", "diag", "unlock", "theme", "lang", "experimental"]
REPAIR_TOOLS = ["pixels", "online", "log", "photos", "backup", "check"]  # Repair Mode > More repair tools

TARGETS = [(x, y) for y in (24, 96, 167) for x in (24, 128, 231)]  # of the touch accuracy test
INFO_PAGES = ["i_console", "i_cpu", "i_fw", "i_wifi", "i_power", "i_clock", "i_storage", "i_nand", "i_slots",
              "i_regs", "i_soft"]


def way_to(name):
    """The menus to go through from the start screen to `name`."""
    menu = next(m for m, (_, _, names) in MENUS.items() if name in names)
    return ([] if menu == "home" else way_to(menu)) + [menu]


def button_at(i, n, cols, wide, footer):
    """Where to tap: the middle of button i of n (tile_at() in src/app)."""
    y, bottom = 21, 171 if footer else 177
    if wide:
        if i == 0:
            return 128, y + 17
        y, i, n = y + 36, i - 1, n - 1
    w, h = 250 // cols, min((bottom - y + 2) // ((n + cols - 1) // cols), 52)
    return 4 + i % cols * w + (w - 2) // 2, y + i // cols * h + (h - 2) // 2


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
    def __init__(self, basic, dsi_dsmode=False, unlocked="", notice=None):
        self.lines = []
        self.notice = notice
        self.basic = basic
        self.dsi_dsmode = dsi_dsmode
        self.unlocked = unlocked.split()
        self.tester = False  # the Tester branch is unlocked: Updates shows it
        self.better_build = notice == "build"  # another build does more here: Updates has it
        self.path = []  # the menus that are open below the start screen
        self.dpad = False  # True: the buttons are chosen with the + Control Pad, not tapped
        self.at = {"home": 0, "tests": 0, "more": 0}  # the button the cursor is on

    def add(self, *lines):
        self.lines.extend(lines)
        return self

    def wait(self, n):
        return self.add(f"wait {n}")

    def press(self, keys, n=2):
        return self.add(f"press {keys} {n}")

    def tap(self, x, y, n=3):
        return self.add(f"tap {x} {y} {n}")

    def back_to(self, depth):
        """Leaves menus until only the first `depth` below the start screen are open."""
        while len(self.path) > depth:
            self.add(f"until {MENUS[self.path.pop()][0]}", "press B 2")
        return self

    def until(self, name, limit=None):
        if name == "DS Medic":
            self.back_to(0)
        if limit:
            self.add(f"limit {limit}")
        self.add(f"until {name}")
        if limit:
            self.add("limit 30000")
        return self

    def shot(self, name):
        return self.add(f"shot {name}")

    # -- flows --------------------------------------------------------------
    def boot(self):
        if self.notice == "basic":
            self.until("msg Basic Health Check").shot("basic_notice").press("A")
        elif self.notice == "build":
            self.until("ask3 DSi mode detected").shot("build_notice").press("B")
        return self.until("DS Medic").shot("main_menu")

    def entries(self, menu):
        """What is on a menu of this console."""
        # a DSi in DS mode shows NAND and Cameras too, dimmed: they say why they can't run (not in the Flashcart build)
        gone = ["nand", "cameras"] if self.basic and not self.dsi_dsmode else []
        gone += [n for n in ("tester", "better_build") if not getattr(self, n)]
        gone += [n for n in FEATURES if n not in self.unlocked]
        return [n for n in MENUS[menu][2] if n not in gone]

    def choose(self, menu, name):
        """On a menu: opens one of its entries."""
        names, look = self.entries(menu), MENUS[menu][1]
        i = names.index(name)
        if look == "list":
            self.press("LEFT")
            for _ in range(i):
                self.press("DOWN")
            return self.press("A")
        if self.dpad:
            for _ in range((i - self.at[menu]) % len(names)):
                self.press("RIGHT")
            self.press("A")
        else:
            wide = look == "wide"
            self.tap(*button_at(i, len(names), 2 if wide else look, wide, wide))
        self.at[menu] = i
        return self

    def menu(self, name):
        """Opens something, through the menus it is behind. The next menu() or until("DS Medic") leaves them again."""
        way = way_to(name)[1:]
        same = 0
        while same < min(len(way), len(self.path)) and way[same] == self.path[same]:
            same += 1
        self.back_to(same)
        for m in way[same:]:
            here = self.path[-1] if self.path else "home"
            self.add(f"until {MENUS[here][0]}").choose(here, m)
            self.path.append(m)
        here = self.path[-1] if self.path else "home"
        return self.add(f"until {MENUS[here][0]}").choose(here, name)

    def setting(self, name, open_it=True):
        """Settings: to one of its lines, and A."""
        self.menu("settings").until("Settings").press("LEFT")
        for _ in range(SETTINGS_LINES.index(name)):
            self.press("DOWN")
        return self.press("A") if open_it else self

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
        self.menu("sysinfo")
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
        self.tap(210, 155)
        return self

    def touch_all(self):
        self.menu("touch").until("Touch Screen").press("A")
        for (x, y) in TARGETS:
            self.until("touch_accuracy").tap(x, y, 40)
        self.until("touch_accuracy_result").shot("touch_accuracy").press("A")
        self.until("touch_jitter").tap(128, 96, 200).until("touch_jitter_result").shot("touch_jitter").press("A")
        self.until("touch_paint_start").shot("touch_paint_start").add("scribble")
        self.until("touch_paint").shot("touch_paint")
        self.until("touch").shot("touch_report").press("B")
        return self.until("Touch Screen").press("B")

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
        """From the first line of Repair Mode's list: opens one of "More repair tools", the last line."""
        self.until("repair list").press("UP").press("A").until("More repair tools").press("LEFT")
        for _ in range(REPAIR_TOOLS.index(name)):
            self.press("DOWN")
        if shot:
            self.shot(shot)
        return self.press("A")

    def repair_tools_leave(self):
        """Back from "More repair tools" to the first line of the list."""
        return self.until("More repair tools").press("B").until("repair list").press("DOWN")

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
        """The button below the main menu (SELECT)."""
        return self.until("DS Medic").press("SELECT")

    def text(self):
        return "\n".join(self.lines) + "\n"
