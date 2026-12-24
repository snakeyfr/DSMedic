"""Repair Mode on the DSi's NAND: its warning and its conditions, the repair, and what happens when it is cut off.

SPDX-License-Identifier: MIT
"""
import filecmp
import os
import re

from cards import card_pico, card_twl
from harness import between, check, scenario, second_start
from images import nand_backup, nand_backup_prep
from pretend_server import SETTINGS_SERVER, TOOLS_ARGS, tools_server
from steps import NAND_REPAIR, check_twlcfg_fixed, check_twlm_settings_kept, enter_from_offer, repair_open


@scenario("twl_repair_nand", "twl", "dsi", card_twl, **NAND_REPAIR, prep=nand_backup_prep,
          desc="Repair Mode: blank TWLCFG1.dat on the NAND. The backups on the card are checked first (one is no good, "
               "the other is). Then one question, with the NOT-responsible warning: it needs L+R+A (A alone does "
               "nothing). The file is rebuilt from its twin and checked again")
def _(s):
    s.boot().quick_check(offer="A")
    enter_from_offer(s).shot("repair_list")
    s.press("A").until("repair detail").shot("repair_detail").press("A")
    s.until("warning strong", 200000).shot("warning_nand").press("A").wait(5).shot("warning_hint")
    s.press("B").until("msg Repair cancelled").press("A")
    repair_open(s)  # the backup is not checked a second time
    s.until("warning strong", 600).press("L+R+A")
    s.until("msg Repaired", 200000).shot("repaired").press("A")
    s.until("repair list").shot("repair_list_after")
    s.repair_tool("log", "repair_tools").until("repairs").shot("repair_log").press("B")
    s.repair_tools_leave().press("B")
    s.until("results").save_report()
    s.press("B")
    return s.exit()


@check
def _(c):
    c.exit_ok()
    c.sec_text("NAND Health", r"Blank/erased: /shared1/TWLCFG1\.dat", present=False)
    c.sec_text("NAND Health", r"Missing: /sys/TWLFontTable\.dat")  # no twin: advice only, left alone
    c.text(r"^\[Repair Mode\]", "report")
    c.text(r"TWLCFG1\.dat blank: repaired and verified", "report")
    c.card_text("DSMedic/repair_log.txt", r"TWLCFG1\.dat blank: repaired and verified", count=1)
    c.file("DSMedic/undo.jnl")
    check_twlcfg_fixed(c)
    c.shot_text("warning_nand", r"DS Medic is NOT responsible")
    c.shot_text("warning_nand", r"Not tested on a real DSi yet\. This writes 32 sectors of the NAND")
    c.shot_text("warning_nand", r"Checked backup: nand_dsi_backup\.bin")  # not nand.bin, which holds only zeros
    c.shot_text("warning_nand", r"TWiLight Menu\+\+ starts DS Medic at the next power-on.*hold B")
    c.shot_text("warning_hint", r"Hold L and R, then press A")
    # boot protection: TWiLight Menu++ autorun during the repair, then its settings exactly as before
    c.card_text("DSMedic/repair_log.txt", r"Boot protection: TWiLight Menu\+\+ autorun on for sd:/_nds/DSMedic\.nds",
                count=1)
    c.card_text("DSMedic/repair_log.txt", r"Boot protection: TWiLight Menu\+\+'s settings put back", count=1)
    check_twlm_settings_kept(c)
    for n in ["repair_list", "repair_detail", "warning_nand", "warning_hint", "repaired", "repair_list_after",
              "repair_log"]:
        c.screen(n)


@scenario("twl_repair_nand_powercut", "twl", "dsi", card_twl, **NAND_REPAIR, prep=nand_backup_prep,
          args=["--cut-power", "1"], args2=["--battery", "0x07"],
          desc="Boot protection: the power fails during a NAND repair while TWiLight Menu++'s autorun is on. The "
               "next start undoes the repair, then puts TWiLight's settings back byte for byte. That works with the "
               "switch for the NAND tools off, but the battery is at half: it waits for the charger")
def _(s):
    s.boot().quick_check(offer="A")
    enter_from_offer(s)
    repair_open(s)
    s.until("warning strong", 200000).press("L+R+A")
    return s.wait(2000)  # the power cut ends the run


@second_start
def _(s):
    s.until("ask Interrupted repair").shot("interrupted").press("A")
    s.until("ask Battery too low").shot("too_low").press("A")
    s.until("ask Battery too low").add("charger on").press("A")
    s.until("msg Repair undone").press("A")
    s.until("msg Boot protection").shot("settings_back").press("A")
    s.until("DS Medic")
    return s.exit()


@between
def _(ctx):  # the switch for the NAND tools is turned off
    p = os.path.join(ctx["card"], "DSMedic", "settings.ini")
    ini = open(p, newline="").read()
    assert "experimental=on" in ini
    open(p, "w", newline="").write(ini.replace("experimental=on\r\n", ""))


@check
def _(c):
    c.ok(c.r.first is not None and c.r.first.code == 3, "first run ends with the power cut (exit 3, got %s)" %
         (c.r.first.code if c.r.first else None))
    c.exit_ok()
    c.image_unchanged("nand")
    c.card_text("DSMedic/repair_log.txt", r"Interrupted repair undone", count=1)
    c.card_text("DSMedic/repair_log.txt", r"settings put back at start-up", count=1)
    c.shot_text("settings_back", r"back as they were")
    c.shot_text("too_low", r"at 70% or more \(3 of its 4 bars\), or the charger connected\. The battery now: 2 of 4 bars")
    check_twlm_settings_kept(c)


@scenario("pico_dsi_repair_nand", "pico", "dsi", card_pico, **NAND_REPAIR, prep=nand_backup_prep,
          desc="DSpico build in DSi mode: no TWiLight autorun from a flashcart, so the question says what to do when "
               "the power fails (Unlaunch is installed: hold A+B), then the NAND repair")
def _(s):
    s.boot().quick_check(offer="A")
    enter_from_offer(s)
    repair_open(s)
    s.until("warning strong", 200000).shot("boot_advice").press("L+R+A")
    s.until("msg Repaired", 200000).press("A")
    s.until("repair list").press("B")
    s.until("results").press("B")
    return s.exit()


@check
def _(c):
    c.exit_ok()
    c.shot_text("boot_advice", r"If the DSi does not start, hold A\+B while switching on \(Unlaunch\)")
    c.card_text("DSMedic/repair_log.txt", r"repaired and verified", count=1)
    c.card_text("DSMedic/repair_log.txt", r"Boot protection", count=0)
    check_twlcfg_fixed(c)


@scenario("twl_repair_nand_backup", "twl", "dsi", card_twl, **NAND_REPAIR,
          desc="NAND repair without a good NAND backup on the card (the one there holds only zeros): DS Medic says why "
               "and makes one first (read back and checked), then repairs. The new backup passes the check")
def _(s):
    s.boot().quick_check(offer="A")
    enter_from_offer(s)
    repair_open(s)
    s.until("ask NAND backup needed", 200000).shot("backup_needed").press("A")
    s.until("msg NAND backup saved", 390000).shot("backup_saved").press("A")
    s.until("warning strong").shot("warning_nand").press("L+R+A")
    s.until("msg Repaired", 200000).press("A")
    s.until("repair list").repair_tool("check").until("Which backup?").shot("which").press("A")
    s.until("msg Good backup", 200000).shot("checked").press("A")
    s.repair_tools_leave().press("B")
    s.until("results").press("B")
    return s.exit()


@check
def _(c):
    c.exit_ok()
    p = os.path.join(c.r.card, "DSMedic", "nand_backup.bin")
    ok = os.path.exists(p) and os.path.getsize(p) == 0xF000040
    c.ok(ok, "DSMedic/nand_backup.bin is a complete no$gba-style backup (0xF000040 bytes)")
    if ok:
        with open(p, "rb") as f:
            want = nand_backup(dict(c.r.ctx, card=os.path.join(c.r.dir, "img")), "other_tool.bin")
            c.ok(filecmp.cmp(p, want, shallow=False), "it is the same as another tool's backup, byte for byte")
            f.seek(0xF000000)
            c.ok(f.read(16) == b"DSi eMMC CID/CPU", "the backup ends with the no$gba footer")
    sha1 = open(p + ".sha1").read() if os.path.exists(p + ".sha1") else ""
    c.ok(re.fullmatch(r"[0-9A-F]{40} \*nand_backup\.bin\n", sha1) is not None, "its SHA-1 is saved next to it")
    c.shot_text("backup_needed", r"nand\.bin cannot be used:.*It is not from this console, or not a NAND backup")
    c.shot_text("warning_nand", r"Checked backup: nand_backup\.bin")
    # it was made before the repair, so the fault is in it
    c.shot_text("checked", r"exactly as it was made\. The NAND had a fault then: The system file /shared1/TWLCFG1\.dat")
    c.card_text("DSMedic/repair_log.txt", r"NAND backup saved and verified \(240 MB", count=1)
    c.card_text("DSMedic/repair_log.txt", r"NAND backup nand_backup\.bin checked", count=1)
    c.card_text("DSMedic/repair_log.txt", r"repaired and verified", count=1)
    c.sec_text("NAND Health", r"Blank/erased: /shared1/TWLCFG1\.dat", present=False)
    check_twlcfg_fixed(c)
    c.screen("backup_needed")
    c.screen("backup_saved")


def tools_and_cut_backup(ctx):
    tools_server(ctx)
    os.remove(os.path.join(ctx["card"], "nand.bin"))
    nand_backup(ctx, "DT0123456789ABCDEF/nand.bin", lambda f: f.truncate(200 << 20))


@scenario("twl_nand_tools_switch", "twl", "dsi", card_twl, nand="dsinand_unl.img", writable=True,
          settings=SETTINGS_SERVER, prep=tools_and_cut_backup, args=TOOLS_ARGS + ["--battery", "0x07"],
          desc="What writes to the NAND is hidden until it is turned on: a repair is only advice, and Unlaunch is not in "
               "Install Tools. The switch warns first (A alone does nothing, B leaves it off). Turned on: the battery is at "
               "half, so the charger is needed, and the backup on the card is not complete, so nothing is written")
def _(s):
    s.boot().quick_check().press("B").until("DS Medic")  # no offer: advice only
    enter_from_offer(s.menu("repair")).shot("off_list").press("DOWN").press("A")
    s.until("repair detail").shot("off_detail").press("B")
    s.until("repair list").press("B")
    s.menu("tools").until("ask Install Tools").press("A")
    s.until("Install Tools", 20000).press("RIGHT").shot("off_tools").press("B")
    s.setting("experimental").until("experimental").shot("switch").press("A").wait(5).shot("switch_hint").press("B")
    s.until("Settings").shot("still_off").press("A").until("experimental").press("L+R+A")
    s.until("Settings").shot("on").press("B")
    s.menu("tools").until("Install Tools").press("LEFT").press("DOWN").press("DOWN").press("DOWN").shot("on_tools")
    s.press("B")
    s.menu("repair").until("repair list").shot("on_list").press("A").until("repair detail").shot("on_detail").press("A")
    s.until("ask Battery too low").shot("too_low").press("A").until("ask Battery too low").add("charger on").press("A")
    s.until("ask NAND backup needed", 20000).shot("backup_needed").press("B")
    s.until("repair list").press("B")
    s.setting("experimental").until("Settings").shot("off_again").press("B")  # turning it off needs no question
    return s.exit()


@check
def _(c):
    c.exit_ok()
    c.image_unchanged("nand")
    c.shot_text("off_list", r"TWLCFG1\.dat blank")
    c.shot_text("off_detail", r"Open System Settings in the DSi's own menu once")
    c.shot_text("off_detail", r"turned off: Settings > Experimental tools")
    c.shot_text("off_detail", r"A: Repair", present=False)
    c.shot_text("off_tools", r"Unlaunch", present=False)
    c.shot_text("off_tools", r"Tools that change the NAND are hidden: Settings > Experimental tools")
    c.shot_text("switch", r"Not tested\s+on real hardware\s+as of December 23, 2026")
    c.shot_text("switch", r"We recommend leaving these tools off")
    c.shot_text("switch_hint", r"Hold L and R, then press A")
    c.shot_text("still_off", r"Experimental tools: OFF")
    c.shot_text("on", r"Experimental tools: ON")
    c.shot_text("on_tools", r"Unlaunch installer")
    c.shot_text("on_detail", r"EXPERIMENTAL")
    c.shot_text("on_detail", r"A: Repair")
    c.shot_text("too_low", r"at 70% or more \(3 of its 4 bars\), or the charger connected\. The battery now: 2 of 4 bars")
    c.shot_text("backup_needed", r"nand\.bin cannot be used: It is not complete: it has 200\.0 MB of 240\.0 MB")
    c.shot_text("backup_needed", r"DT0123", present=False)  # the folder's name is the console's
    c.shot_text("off_again", r"Experimental tools: OFF")
    c.card_text("DSMedic/settings.ini", r"experimental=on", present=False)
    c.file("DSMedic/undo.jnl", present=False)
    for n in ["off_list", "off_detail", "off_tools", "switch", "still_off", "on", "on_tools", "on_list", "too_low",
              "backup_needed"]:
        c.screen(n)


@scenario("twl_nand_jailbreak", "twl", "dsi", card_twl, nand="dsinand_new.img",
          desc="Reported from a real DSi: the System Menu's TMD called damaged because of a jailbreak. The newer Unlaunch "
               "installer keeps Unlaunch in a second System Menu folder, whose TMD has no signature, and a homebrew title "
               "has none either: neither is a fault")
def _(s):
    s.boot().quick_check().press("B")
    s.menu("nand").until("nand").shot("nand")
    for _ in range(12):
        s.press("DOWN")
    s.shot("nand_titles").press("B").sysinfo()
    return s.exit()


@check
def _(c):
    c.exit_ok()
    c.status("nand", "PASS")
    c.no_problems()
    c.sec_text("NAND Health", r"\[PASS\] Unlaunch 2\.0 is installed")
    c.sec_text("NAND Health", r"\[INFO\] 1 homebrew title, not signed by Nintendo")
    c.sec_text("NAND Health", r"TMD damaged|not write-protected|\[WARN\]|\[FAIL\]", present=False)
    c.sec_text("NAND", r"Unlaunch \.+ 2\.0")


@scenario("twl_repair_power_button", "twl", "dsi", card_twl, **NAND_REPAIR, prep=nand_backup_prep,
          args=["--power-at", "3"], args2=[],
          desc="The POWER button is pressed while a NAND repair writes: DS Medic finishes writing, checks the result, "
               "puts TWiLight Menu++'s settings back and writes its log before it ends. Nothing has to be undone at the "
               "next start")
def _(s):
    s.boot().quick_check(offer="A")
    enter_from_offer(s)
    repair_open(s)
    s.until("warning strong", 200000).press("L+R+A")
    return s.wait(2000)  # DS Medic ends by itself


@second_start
def _(s):
    return s.boot().exit()


@check
def _(c):
    first = c.r.first
    c.ok(first.code == 0 and first.head.get("why") == "power", f"the first run ends by the button ({first.code}, "
                                                              f"{first.head.get('why')})")
    c.ok("POWER button: waits" in open(os.path.join(first.dir, "faults.txt")).read(), "it was pressed while writing")
    c.exit_ok()
    c.card_text("DSMedic/repair_log.txt", r"TWLCFG1\.dat blank: repaired and verified", count=1)
    c.card_text("DSMedic/repair_log.txt", r"Boot protection: TWiLight Menu\+\+'s settings put back$", count=1)
    c.card_text("DSMedic/repair_log.txt", r"Interrupted", count=0)
    check_twlm_settings_kept(c)
    check_twlcfg_fixed(c)


@scenario("flash_dsi_interrupted_nand", "pico", "dsi", card_pico, **NAND_REPAIR, prep=nand_backup_prep,
          args=["--cut-power", "1"], args2=[],
          edition2="flash",
          desc="The power fails while the DSpico build repairs the NAND, and the Flashcart build is started next: it says "
               "which build puts the NAND back, and leaves the undo data alone")
def _(s):
    s.boot().quick_check(offer="A")
    enter_from_offer(s)
    repair_open(s)
    s.until("warning strong", 200000).press("L+R+A")
    return s.wait(2000)  # the power cut ends the run


@second_start
def _(s):
    s.until("msg Interrupted repair").shot("interrupted").press("A")
    return s.boot().exit()


@check
def _(c):
    c.exit_ok()
    c.shot_text("interrupted", r"Its undo data is kept on the card\. Start the TWiLight Menu\+\+ or DSpico build of DS "
                               r"Medic in DSi mode so it can put the original data back\.")
    c.ok(any(f == "undo.jnl" and os.path.getsize(os.path.join(c.r.card, "DSMedic", f)) > 0
             for f in os.listdir(os.path.join(c.r.card, "DSMedic"))), "the undo data is still there")
