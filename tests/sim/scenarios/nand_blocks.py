"""Bad blocks on a DSi's NAND: how many there are, what is on them, and what happens to a NAND backup then.

The NAND of these tests has 1920 blocks of 256 sectors. Its last file ends far below sector 200000.

SPDX-License-Identifier: MIT
"""
import os

from cards import card_twl, card_twl_bare, put
from harness import check, scenario
from images import NAND_MAIN, FatImage, nand_backup, nand_image
from steps import NAND_REPAIR, repair_from_menu, repair_open

GAME = "/title/00030004/4b475545/content/00000000.app"  # 400,000 bytes, so it has a part of four blocks


def bad_game(ctx):
    ctx["game"] = FatImage(ctx["nand"], NAND_MAIN).first_sector(GAME) + 300


@scenario("twl_nand_bad_blocks", "twl", "dsi", card_twl, prep=bad_game,
          args=["--nand-bad", "{game}:1", "--nand-bad", "300000:20", "--io-us", "60"],
          desc="NAND Health with two bad blocks: a sector of a game and an empty place. Two are normal and leave the "
               "health at 98%, but the game that is hit is a warning. Repair Mode has advice for it")
def _(s):
    s.boot().menu("nand").until("blocks", 200000).shot("reading").until("nand", 200000).shot("result")
    s.press("Y").until("block map").shot("map").press("B").until("nand").press("B")
    s.quick_check().save_report().press("B")
    s.menu("repair").until("msg Repair Mode").press("A").until("repair list").shot("repair").press("A")
    s.until("repair detail").shot("advice").press("B").until("repair list").press("B")
    return s.exit()


@check
def _(c):
    c.exit_ok()
    c.status("nand", "WARN")
    c.sec_text("NAND Health", r"\[PASS\] Bad blocks: 2 of 1920")
    c.sec_text("NAND Health", r"That is normal: flash memory has a few bad blocks")
    c.sec_text("NAND Health", r" 98% Block health: 1% less for each bad block")
    c.sec_text("NAND Health", r"\[WARN\] A file is on a bad block")
    c.sec_text("NAND Health", r"^ +Block \d+: /title/00030004/4b475545/content/00000000\.app$")
    c.sec_text("NAND Health", r"^ +Block 1171: nothing is stored on it")
    c.sec_text("NAND Health", r"Make a NAND backup\s+now, while the rest can be read")
    c.sec_text("NAND Health", r"Chip's answer .* its error correction failed")
    c.shot_text("reading", r"One square is one block of 128 KB")
    c.shot_text("reading", r"Bad ones so far: 2 .* B: Skip")
    c.shot_text("result", r"Bad blocks: 2 of 1920 .* Y: Map of the blocks")  # without scrolling
    c.shot_text("map", r"Good 1918 .* Bad 2 Not read 0")
    c.shot_text("quick_results", r"A file is on a bad block")
    c.shot_text("repair", r"A file is on a bad block")
    c.shot_text("advice", r"Save what can still be read")


@scenario("twl_nand_few_bad", "twl", "dsi", card_twl, nand="dsinand.img",
          args=["--nand-bad", "300000:1", "--nand-bad", "480000:200", "--nand-shaky", "350000"],
          desc="Two bad blocks where nothing is stored, and one that needs a second try: that is normal, the health is "
               "98%, and nothing is called a problem")
def _(s):
    s.boot().menu("nand").until("blocks", 200000).shot("reading").until("nand", 200000).shot("result")
    s.press("Y").until("block map").shot("map").press("B").until("nand").press("B")
    s.quick_check().save_report().press("B")
    return s.exit()


@check
def _(c):
    c.exit_ok()
    c.status("nand", "PASS", summary=r"^Health 98%, 2 bad blocks$")
    c.sec_text("NAND Health", r"\[PASS\] Bad blocks: 2 of 1920")
    c.sec_text("NAND Health", r"That is normal")
    c.sec_text("NAND Health", r"^ +Block 1875: nothing is stored on it")
    c.shot_text("result", r"98% .* 1 block could only be read the second time .* Health 98%, 2 bad blocks")
    c.shot_text("map", r"Good 1917 Good at the second try 1 Bad 2 Not read 0")
    c.shot_text("quick_results", r"Internal memory . Good ")
    c.sec_text("NAND Health", r"\[(WARN|FAIL)\]", present=False)


@scenario("twl_nand_some_bad", "twl", "dsi", card_twl, tester="history", nand="dsinand.img",
          args=["--nand-bad", "300000:1", "--nand-bad", "310000:1", "--nand-bad", "480000:200"],
          prep=lambda ctx: put(ctx["card"], "DSMedic/history.csv",
                               b"date,check,parts\r\n2026-12-01 18:15,Quick,nand=PASS badblocks=1\r\n"),
          desc="Three bad blocks where nothing is stored: more than the two that are normal, so there is a small warning. "
               "Health History shows that there are more than the last time")
def _(s):
    s.boot().quick_check().save_report().press("B")
    s.menu("repair").until("msg Repair Mode").press("A").until("repair list").shot("repair").press("A")
    s.until("repair detail").shot("advice").press("B").until("repair list").press("B")
    s.menu("history").until("Health History").shot("history").press("A").until("history").shot("entry").press("B")
    s.until("Health History").press("B")
    return s.exit()


@check
def _(c):
    c.exit_ok()
    c.status("nand", "WARN", summary=r"^Health 97%, 3 bad blocks$")
    c.sec_text("NAND Health", r"\[WARN\] Bad blocks: 3 of 1920")
    c.sec_text("NAND Health", r"One or two are normal, more can\s+mean that the chip is wearing out")
    c.sec_text("NAND Health", r"Nothing is stored there, so nothing is lost")
    c.sec_text("NAND Health", r"\[FAIL\]", present=False)
    c.shot_text("quick_results", r"Internal memory . Check this . Health 97%, 3 bad blocks")
    c.shot_text("repair", r"Bad blocks: 3 of 1920")
    c.shot_text("advice", r"One or two are normal.* Check again in a few weeks")
    c.shot_text("history", r"Bad blocks: 3 \(it was: 1\)")
    c.shot_text("entry", r"Bad blocks: 3 \(it was: 1\)")


@scenario("twl_nand_blocks_skipped", "twl", "dsi", card_twl, args=["--io-us", "40"],
          desc="B while the blocks are read: only that is left out. The files were checked, the count says how far it "
               "got, and the other checks go on")
def _(s):
    s.boot().menu("quick").until("work part", 200000).wait(60).press("B").until("results", 200000).shot("results")
    s.save_report().press("B")
    return s.exit()


@check
def _(c):
    c.exit_ok()
    c.sec_text("NAND Health", r"All 6 essential files are fine")
    c.sec_text("NAND Health", r"\[INFO\] Bad blocks: 0 in the first \d+ of 1920")
    c.sec_text("NAND Health", r"Every block can be read", present=False)
    c.shot_text("results", r"Stopped early|Not run", present=False)
    c.status("memory", "PASS")
    c.status("clock", "PASS")


@scenario("twl_nand_many_bad", "twl", "dsi", card_twl, args=["--nand-bad", "300000:60000"],
          desc="Half of the free space cannot be read: after 50 bad blocks it stops, because that is clear enough")
def _(s):
    s.boot().menu("nand").until("nand", 400000).shot("result").press("Y").until("block map").shot("map").press("B")
    s.until("nand").press("B")
    return s.exit()


@check
def _(c):
    c.exit_ok()
    c.status("nand", "FAIL")
    c.sec_text("NAND Health", r"\[FAIL\] Bad blocks: 50 in the first 1221 of 1920")
    c.sec_text("NAND Health", r"and 42 more")
    c.sec_text("NAND Health", r"DS Medic stopped there, because there may be\s+many more")
    c.shot_text("map", r"Good 1171 .* Bad 50 Not read 699")


def empty_except(path, want, gaps):
    """The 240 MB of `path` are those of `want`, but the sectors of `gaps` are empty."""
    with open(path, "rb") as f, open(want, "rb") as g:
        for sector in range(0, 0xF000000 // 512, 2048):
            a, b = f.read(1 << 20), bytearray(g.read(1 << 20))
            for at, n in gaps:
                if sector <= at < sector + 2048:
                    b[(at - sector) * 512:(at - sector + n) * 512] = bytes(n * 512)
            if a != b:
                return False
    return True


@scenario("twl_nand_backup_gaps", "twl", "dsi", card_twl_bare, args=["--nand-bad", "300000:20", "--nand-bad", "310001:1"],
          prep=lambda ctx: os.remove(nand_backup(ctx)),
          desc="Make a NAND backup of a NAND with places that cannot be read: it goes on, leaves them empty, and says how "
               "much is missing. The copy has its own name and is never taken for a backup")
def _(s):
    repair_from_menu(s.boot())
    s.repair_tool("backup").until("ask Make a NAND backup").press("A")
    s.until("msg Saved, but with gaps", 390000).shot("gaps").press("A")
    s.repair_tools_leave()
    s.repair_tool("check").until("msg Check a NAND backup").shot("none_found").press("A")
    s.repair_tools_leave().press("B")
    return s.exit()


@check
def _(c):
    c.exit_ok()
    c.shot_text("gaps", r"16 KB of the NAND could not be read and are empty in the copy: /DSMedic/nand_incomplete\.bin")
    c.shot_text("none_found", r"No NAND backup was found")
    c.file("DSMedic/nand_backup.bin", present=False)
    c.file("DSMedic/nand_incomplete.bin.sha1")
    c.card_text("DSMedic/repair_log.txt", r"NAND copied, but 16 KB could not be read", count=1)
    c.ok(empty_except(os.path.join(c.r.card, "DSMedic", "nand_incomplete.bin"), nand_image("dsinand.img") + ".backup",
                      [(300000, 24), (310000, 8)]), "everything else in it is as on the NAND")


@scenario("twl_repair_bad_blocks", "twl", "dsi", card_twl, **NAND_REPAIR, args=["--nand-bad", "300000:1"],
          prep=nand_backup, desc="A repair of a NAND with a place that cannot be read: the good backup that is on the "
                                 "card cannot be compared with it, so DS Medic writes nothing")
def _(s):
    repair_from_menu(s.boot())
    repair_open(s)
    s.until("msg No repair of this NAND", 200000).shot("no_repair").press("A").until("repair list").press("B")
    return s.exit()


@check
def _(c):
    c.exit_ok()
    c.shot_text("no_repair", r"The NAND could not be read \(sector 299968\), so nothing can be compared with it\. DS Medic "
                             r"writes nothing to a NAND that is failing")
    c.image_unchanged("nand")
