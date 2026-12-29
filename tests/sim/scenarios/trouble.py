"""Too little memory, a full card, a write-protected one: DS Medic says so, and nothing looks better than it is.

SPDX-License-Identifier: MIT
"""
import os

from cards import card_twl, put
from harness import check, scenario
from steps import check_twlm_settings_kept

PIECES = (60000, 20000, 3000, 500, 60, 0)  # the biggest piece of memory that is left, in bytes


@scenario("twl_no_memory_nand", "twl", "dsi", card_twl, nand="dsinand_unl.img",
          desc="The NAND check with less and less memory: it never calls files missing, or fine, that it could not "
               "look at")
def _(s):
    s.boot().menu("nand").until("nand", 200000).shot("enough")
    for n in PIECES:
        s.add(f"memory {n}").press("X").until("work").until("nand", 200000).shot(f"piece_{n}")
    s.add("memory all").press("X").until("work").until("nand", 200000).shot("enough_again")
    return s.press("B").exit()


@check
def _(c):
    c.exit_ok()
    c.shot_text("enough", r"The font file is damaged")  # what is wrong in this image
    for n in PIECES:
        c.shot_text(f"piece_{n}", r"Not enough memory")
        c.shot_text(f"piece_{n}", r"\b(missing|damaged|fine|good|wrong)\b", present=False)
    c.shot_text("enough_again", r"The font file is damaged")


@scenario("twl_no_memory_checks", "twl", "dsi", card_twl,
          desc="No memory left for the results of the Quick Health Check: every part of it says so, none looks fine")
def _(s):
    s.boot().add("memory 0").quick_check()
    s.until("results").shot("results").press("B")
    return s.exit()


@check
def _(c):
    c.exit_ok()
    for part in ("firmware", "power", "clock", "memory", "storage", "nand", "setup"):
        c.status(part, "WARN", summary="Not enough memory")


@scenario("twl_card_full", "twl", "dsi", card_twl, args=["--card-full", "1"],
          desc="The card is full: the report cannot be saved, and no half of it stays behind")
def _(s):
    s.boot().quick_check()
    s.until("results").press("START").until("msg Report failed").shot("failed").press("A")
    s.until("results").press("B")
    return s.exit()


@check
def _(c):
    c.exit_ok()
    c.shot_text("failed", r"Could not write the report to")
    c.file("DSMedic/DSMedic_Report.txt", present=False)


@scenario("twl_card_locked", "twl", "dsi", card_twl, args=["--card-locked"],
          desc="The card is write-protected: checks work, the report cannot be saved")
def _(s):
    s.boot().quick_check()
    s.until("results").press("START").until("msg Report failed").press("A")
    s.until("results").press("B")
    return s.exit()


@check
def _(c):
    c.exit_ok()
    c.ok(not os.path.exists(os.path.join(c.r.card, "DSMedic", "DSMedic_Report.txt")), "nothing was written")


def cut_off_backup(root):
    card_twl(root)
    put(root, "DSMedic/twlm_settings.bak.tmp", b"[SRLO")


@scenario("twl_boot_protection_cut_off", "twl", "dsi", cut_off_backup,
          desc="The power failed while TWiLight Menu++'s settings were being saved, before a NAND repair: they were "
               "not changed yet, so the next start leaves them alone")
def _(s):
    return s.boot().exit()


@check
def _(c):
    c.exit_ok()
    check_twlm_settings_kept(c)


OLD_REPORT = b"an earlier report\r\n"


def many_reports(ctx):
    for i in range(1, 121):
        put(ctx["card"], "DSMedic/DSMedic_Report%s.txt" % (f"_{i}" if i > 1 else ""), OLD_REPORT)


@scenario("twl_many_reports", "twl", "dsi", card_twl, prep=many_reports,
          desc="120 reports are on the card already: the new one gets the next number, and none of them is lost")
def _(s):
    s.boot().quick_check().press("START").until("ask3 Report already exists").press("Y")
    s.until("msg Report saved").shot("saved").press("A").until("results").press("B")
    return s.exit()


@check
def _(c):
    c.exit_ok()
    c.shot_text("saved", r"DSM ?edic_Report_121\.txt")
    kept = [n for n in os.listdir(os.path.join(c.r.card, "DSMedic")) if n.startswith("DSMedic_Report")
            and open(os.path.join(c.r.card, "DSMedic", n), "rb").read() == OLD_REPORT]
    c.ok(len(kept) == 120, f"the 120 old reports are as they were ({len(kept)})")
    c.card_text("DSMedic/DSMedic_Report_121.txt", r"^RESULT: ")
