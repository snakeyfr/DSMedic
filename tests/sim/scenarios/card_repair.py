"""Repair Mode on the memory card. Cards that write wrong, stop writing or lose power must end up as they were.

SPDX-License-Identifier: MIT
"""
from cards import card_twl, put
from harness import check, scenario, second_start
from images import card_faults
from steps import card_repair, dirty_card, enter_from_offer, repair_open


@scenario("twl_repair_card", "twl", "dsi", card_twl, writable=True,
          prep=lambda ctx: card_faults(ctx, ["lost", "fatdiff", "dirty", "fsinfo", "backup"]),
          desc="SD card with five file system faults (FAT copies differ, not safely removed, FSInfo damaged, "
               "backup boot sector differs, lost clusters): thorough Full Report, then all five repairs; fsck.fat "
               "agrees afterwards")
def _(s):
    s.boot().menu("report").until("ask Generate Full Report").press("A")
    s.until("msg Report saved", 400000).press("A")
    s.until("ask Problems found").shot("offer").press("A")
    enter_from_offer(s).shot("card_list")
    for name in ["fatsync", "dirty", "fsinfo", "backupboot", "lost"]:
        s.until("repair list").press("A").until("repair detail").shot(f"card_{name}").press("A")
        card_repair(s, shot=f"card_{name}_done")
    s.until("repair list").shot("card_list_after").press("B")
    s.until("results").shot("results_after").save_report(exists="A")
    s.press("B")
    return s.exit()


@check
def _(c):
    c.exit_ok()
    for t in [r"FAT copies differ", r"not safely removed", r"FSInfo sector damaged", r"Backup boot sector differs",
              r"lost cluster"]:
        c.sec_text("Storage / SD Card", t, present=False)
    c.status("storage", "PASS", "WARN", min_score=90)  # the one warning left: a FAT32 volume this small
    c.sec_text("Repair Mode", r"SD card: lost clusters: repaired and verified")
    c.card_text("DSMedic/repair_log.txt", r"repaired and verified", count=5)
    c.text(r"^\[Repair Mode\]", "report")
    c.fsck("sd")
    for n in ["offer", "card_list", "card_fatsync", "card_dirty_done", "card_lost_done", "card_list_after"]:
        c.screen(n)


@scenario("twl_repair_card_retry", "twl", "dsi", card_twl, writable=True, prep=dirty_card, args=["--fail-write", "2:2"],
          desc="A card write fails twice (so the retry fails too): the first sector is put back, the user is told, "
               "and the repair works when tried again")
def _(s):
    s.boot().quick_check(offer="A")
    enter_from_offer(s)
    repair_open(s)
    card_repair(s, shot="put_back", result="Failed - put back")
    repair_open(s)
    card_repair(s, shot="repaired")
    s.until("repair list").press("B")
    s.until("results").press("B")
    return s.exit()


@check
def _(c):
    c.exit_ok()
    c.card_text("DSMedic/repair_log.txt", r"write failed .*everything put back", count=1)
    c.card_text("DSMedic/repair_log.txt", r"repaired and verified", count=1)
    c.sec_text("Storage / SD Card", r"not safely removed", present=False)
    c.fsck("sd")
    c.screen("put_back")


@scenario("twl_repair_card_corrupt", "twl", "dsi", card_twl, writable=True, prep=dirty_card,
          args=["--corrupt-write", "2:2"],
          desc="A card write stores wrong data twice: the read-back catches it and the card is put back exactly "
               "as it was, byte for byte")
def _(s):
    s.boot().quick_check(offer="A")
    enter_from_offer(s)
    repair_open(s)
    card_repair(s, shot="put_back", result="Failed - put back")
    s.until("repair list").press("B")
    s.until("results").press("B")
    return s.exit()


@check
def _(c):
    c.exit_ok()
    c.image_unchanged("sd")
    c.card_text("DSMedic/repair_log.txt", r"everything put back", count=1)
    c.sec_text("Storage / SD Card", r"not safely removed")


@scenario("twl_repair_card_damaged", "twl", "dsi", card_twl, writable=True, prep=dirty_card,
          args=["--fail-write", "2", "--fail-restore"], args2=[],
          desc="The card stops taking writes in the middle of a repair, so even the rollback fails: the user is "
               "warned, a retry fails too, and the next start of DS Medic puts everything back")
def _(s):
    s.boot().quick_check(offer="A")
    enter_from_offer(s)
    repair_open(s)
    card_repair(s, shot="repair_failed", result="Repair failed")
    s.until("ask Repair failed").shot("retry").press("A")
    s.until("ask Repair failed").press("B")
    s.until("repair list").press("B")
    s.until("results").press("B")
    return s.exit()


def undone_at_the_next_start(s):
    s.until("ask Interrupted repair").shot("interrupted").press("A")
    s.until("msg Repair undone").shot("undone").press("A")
    s.until("DS Medic")
    return s.exit()


@check
def _(c):
    c.ok(c.r.first is not None and c.r.first.code == 0, "first run exits normally")
    c.exit_ok()
    c.image_unchanged("sd")
    c.card_text("DSMedic/repair_log.txt", r"rollback was incomplete", count=1)
    c.card_text("DSMedic/repair_log.txt", r"Interrupted repair undone", count=1)
    c.screen("interrupted")
    c.screen("undone")


second_start(undone_at_the_next_start)


@scenario("twl_repair_card_powercut", "twl", "dsi", card_twl, writable=True, prep=dirty_card,
          args=["--cut-power", "2"], args2=[],
          desc="The power fails half-way through writing a sector: at the next start DS Medic puts the card back "
               "exactly as it was")
def _(s):
    s.boot().quick_check(offer="A")
    enter_from_offer(s)
    repair_open(s)
    s.until("warning").press("A")
    return s.wait(2000)  # the power cut ends the run


@check
def _(c):
    c.ok(c.r.first is not None and c.r.first.code == 3, "first run ends with the power cut (exit 3, got %s)" %
         (c.r.first.code if c.r.first else None))
    c.exit_ok()
    c.image_unchanged("sd")
    c.card_text("DSMedic/repair_log.txt", r"Interrupted repair undone \(.*\): \d+ sectors? put back and verified", count=1)
    c.screen("interrupted")


second_start(undone_at_the_next_start)


@scenario("twl_repair_card_postcheck", "twl", "dsi", card_twl, writable=True, prep=dirty_card,
          args=["--fault", "post-check"],
          desc="The check after a repair fails: the repair is undone at once and the card is exactly as before")
def _(s):
    s.boot().quick_check(offer="A")
    enter_from_offer(s)
    repair_open(s)
    card_repair(s, shot="undone", result="Repair undone")
    s.until("repair list").press("B")
    s.until("results").press("B")
    return s.exit()


@check
def _(c):
    c.exit_ok()
    c.image_unchanged("sd")
    c.card_text("DSMedic/repair_log.txt", r"check after the repair failed .*everything put back", count=1)
    c.screen("undone")


APPLEDOUBLE = b"\x00\x05\x16\x07\x00\x02\x00\x00Mac OS X        " + bytes(4070)
DS_STORE = b"\x00\x00\x00\x01Bud1" + bytes(6136)


def card_twl_junk(root):
    """A TWiLight Menu++ card a Mac has written to: ._ files, .DS_Store files and the Trash and Spotlight
    folders, plus two look-alikes that must stay."""
    card_twl(root)
    put(root, "._BOOT.NDS", APPLEDOUBLE)
    put(root, "roms/nds/._Homebrew.nds", APPLEDOUBLE)
    put(root, ".DS_Store", DS_STORE)
    put(root, "roms/.DS_Store", DS_STORE)
    put(root, ".Trashes/501/old.nds", b"x" * 100)
    put(root, ".fseventsd/fseventsd-uuid", b"abc")
    put(root, "roms/nds/._notes.txt", b"a file whose name starts with ._ but is not a resource fork")
    put(root, "roms/.Trashes/keep.txt", b"not at the root of the card")


@scenario("twl_junk_repair", "twl", "dsi", card_twl_junk,
          desc="The storage check finds the macOS junk files a Mac left (and not the look-alikes); Repair Mode "
               "moves them to DSMedic/Junk with a list, and the check then finds none")
def _(s):
    s.boot().menu("storage").until("storage", 200000)
    for _ in range(12):
        s.press("DOWN")
    s.shot("storage_junk").press("B")
    s.menu("repair")
    s.until("msg Repair Mode", 200000).shot("junk_intro").press("A")
    s.until("repair list").shot("junk_list")
    s.press("A").until("repair detail").shot("junk_detail").press("A")
    s.until("ask Move junk files").shot("junk_ask").press("A")
    s.until("msg Repaired", 200000).shot("junk_done").press("A")
    s.until("repair list").shot("junk_list_after").press("B")
    s.simple("storage", "storage", "storage_clean")
    return s.exit()


@check
def _(c):
    c.exit_ok()
    c.shot_text("storage_junk", r"macOS junk files: 4 files?, 2 folders?")
    c.shot_text("junk_list", r"SD card: macOS junk files")
    c.shot_text("junk_detail", r"4 hidden files? and 2 folders?")
    c.shot_text("junk_done", r"6 items? moved to DSMedic/Junk")
    c.shot_text("junk_list_after", r"SD card: macOS junk files . Repaired")
    c.sec_text("Storage / SD Card", r"No macOS junk files")
    for rel in ("._BOOT.NDS", "roms/nds/._Homebrew.nds", ".DS_Store", "roms/.DS_Store", ".Trashes", ".fseventsd"):
        c.file(rel, present=False)
    for rel in ("roms/nds/._notes.txt", "roms/.Trashes/keep.txt", "roms/nds/Homebrew.nds", "BOOT.NDS"):
        c.file(rel)
    c.card_text("DSMedic/Junk/list.txt", r"^/roms/nds/\._Homebrew\.nds -> \d{4}_\._Homebrew\.nds$")
    c.card_text("DSMedic/Junk/list.txt", r"^/\.Trashes -> \d{4}_\.Trashes$")
    c.card_text("DSMedic/Junk/list.txt", r" -> ", count=6)
    c.card_text("DSMedic/repair_log.txt", r"macOS junk files: 6 moved to DSMedic/Junk, 0 could not be moved")
    c.card_text("DSMedic/repair_log.txt", r"Homebrew", present=False)  # counts only, no file names


@scenario("twl_repair_low_battery", "twl", "dsi", card_twl, writable=True, args=["--battery", "0x01"],
          prep=lambda ctx: card_faults(ctx, ["dirty"]),
          desc="An almost empty battery: a card repair asks for the charger first, as a NAND repair does")
def _(s):
    s.boot().quick_check(offer="A")
    enter_from_offer(s)
    s.press("A").until("repair detail").press("A").until("msg Battery too low").shot("too_low").press("A")
    s.until("repair list").press("B").until("results").press("B")
    return s.exit()


@check
def _(c):
    c.exit_ok()
    c.shot_text("too_low", r"Connect the charger")
    c.shot_text("too_low", r"Nothing was changed")
    c.image_unchanged("sd")
