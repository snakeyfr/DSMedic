"""Simulator tests: steps and checks that several of the scenario files need.

SPDX-License-Identifier: MIT
"""
import os

from config import HERE
from harness import SETTINGS_OFF
from images import NAND_MAIN, card_faults, FatImage, fsck_fat


def repair_from_menu(s):
    """Main menu -> Repair Mode with no results yet: run the Quick Check, read the intro."""
    s.menu("repair").until("ask Repair Mode").press("A")
    s.until("msg Repair Mode", 200000).press("A")
    return s.until("repair list")


def repair_open(s, index=0):
    """Repair Mode list -> item -> detail -> go ahead."""
    s.until("repair list")
    for _ in range(index):
        s.press("DOWN")
    return s.press("A").until("repair detail").press("A")


def card_repair(s, shot=None, result="Repaired"):
    """A card repair from its detail screen: the one question before it, and the result."""
    s.until("warning").press("A")
    s.until(f"msg {result}", 200000)
    if shot:
        s.shot(shot)
    return s.press("A")


def enter_from_offer(s):
    s.until("msg Repair Mode").shot("repair_intro").press("A")
    return s.until("repair list")


SETTINGS_NAND = SETTINGS_OFF + "experimental=on\r\n"
CARD_REPAIR = dict(writable=True, settings=SETTINGS_NAND)     # repairs of the card need the same switch
NAND_REPAIR = dict(nand="dsinand_unl.img", writable=True, settings=SETTINGS_NAND)


TWLM_SETTINGS = b"[SRLOADER]\nTHEME = 0\n"  # as card_twl writes it


def check_twlm_settings_kept(c):
    p = os.path.join(c.r.card, "_nds", "TWiLightMenu", "settings.ini")
    c.ok(open(p, "rb").read() == TWLM_SETTINGS, "TWiLight Menu++'s settings.ini is byte for byte as before")
    c.file("DSMedic/twlm_settings.bak", present=False)


def check_twlcfg_fixed(c):
    fi = FatImage(c.r.imgs["nand"], NAND_MAIN)
    a, b = fi.read_file("/shared1/TWLCFG0.dat"), fi.read_file("/shared1/TWLCFG1.dat")
    c.ok(a is not None and a == b and any(b), "TWLCFG1.dat on the NAND image now equals TWLCFG0.dat")
    rc, out = fsck_fat(c.r.imgs["nand"], os.path.join(c.r.dir, "img", "nand.part"), lba=NAND_MAIN)
    c.ok(rc == 0, "fsck.fat finds no problem in the NAND's main partition" + ("" if rc == 0 else f": {out[-300:]}"))


def dirty_card(ctx):
    card_faults(ctx, ["dirty"])


def settings_of(c):
    p = os.path.join(c.r.card, "DSMedic", "settings.ini")
    return open(p, encoding="utf-8", errors="replace").read() if os.path.exists(p) else ""


def diag_settings(s, item):
    """Main menu -> Settings -> Diagnostics -> its item (0 on or off, 1 ask after tests, 2 where your data
    goes, 3 view data, 4 delete my data)."""
    s.setting("diag").until("Diagnostics")
    for _ in range(item):
        s.press("DOWN")
    return s.press("A")


FIXES_ONLINE = os.path.join(HERE, "fixes_online.txt")


def online_check(s, detail_shot, result, result_shot):
    """From the first line of Repair Mode's list: More repair tools > Check online for fixes, and back."""
    s.repair_tool("online", detail_shot)
    s.until(f"msg {result}", 20000).shot(result_shot).press("A")
    return s.repair_tools_leave()


def card_bytes(c, rel):
    p = os.path.join(c.r.card, rel)
    return open(p, "rb").read() if os.path.exists(p) else None


def install_log(c):
    p = os.path.join(c.r.card, "DSMedic", "install_log.txt")
    return open(p, encoding="utf-8", errors="replace").read() if os.path.exists(p) else ""


# src/app/ui/keyboard.c: ten 25 px cells from x=3, rows 31 px apart from y=21 (row 3 of the letters starts with
# Shift; row 4 is #+=/ABC (2 cells), Space (4), ?, Del, Done (2))
KB_LAYERS = [["1234567890", "qwertyuiop", "asdfghjkl'", "zxcvbnm,."],
             ["1234567890", "!@#$%&*()-", "_=+/\\:;\"'|", "<>[]{}~^,."]]
KB_SHIFT, KB_LAYER, KB_SPACE, KB_QUESTION, KB_DEL, KB_DONE = (3, 0, 1), (4, 0, 2), (4, 2, 4), (4, 6, 1), \
    (4, 7, 1), (4, 8, 2)


def kb_xy(row, cell, cells=1):
    return 3 + cell * 25 + (cells * 25 - 1) // 2, 21 + row * 31 + 14


def kb_tap(s, key):
    return s.tap(*kb_xy(*key))


def kb_type(s, text):
    """Types text by tapping keys: Shift before a capital, #+= / ABC to change layers."""
    layer = 0
    for ch in text:
        if ch == " ":
            kb_tap(s, KB_SPACE)
            continue
        if ch == "?":
            kb_tap(s, KB_QUESTION)
            continue
        c = ch.lower() if ch.isalpha() else ch
        where = None
        for lay in (layer, 1 - layer):
            for r, row in enumerate(KB_LAYERS[lay]):
                if c in row:
                    where = (lay, r, row.index(c) + (1 if lay == 0 and r == 3 else 0))
                    break
            if where:
                break
        assert where, f"no key for {ch!r}"
        if where[0] != layer:
            kb_tap(s, KB_LAYER)
            layer = where[0]
        if ch.isupper():
            kb_tap(s, KB_SHIFT)
        s.tap(*kb_xy(where[1], where[2]))
    if layer:
        kb_tap(s, KB_LAYER)
    return s


def to_unlock(s):
    """Settings > Unlocked features."""
    return s.setting("unlock").until("Unlocked features")


def check_now(s):
    """To "Check now" there, and A."""
    return to_unlock(s).press("DOWN").press("A")
