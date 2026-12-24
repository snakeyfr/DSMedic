"""The fake card test, the Read Test, Card Space and the Game Card Test.

SPDX-License-Identifier: MIT
"""
import struct

from cards import card_twl
from harness import check, scenario, settings_with


# name, the card (options of the simulator), headline, text, the line in the card's section
for _name, _more, _headline, _text, _line in [
        ("real", [], "Not a fake card", r"1023 places all over the card kept their data, so it has the 64\.0 MB it says",
         r"\[PASS\] Not a fake card: 1023 places all over it kept their data"),
        ("lost", ["--card-lost-mb", "20"], "This is a fake card",
         r"The card says it has 64\.0 MB, but it holds about 19\.9 MB\. What is saved above that is lost",
         r"\[FAIL\] Fake card: it holds about 19\.9 MB, not 64\.0 MB"),
        ("repeats", ["--card-repeat-mb", "32"], "This is a fake card", r"but it holds about 32\.0 MB",
         r"\[FAIL\] Fake card: it holds about 32\.0 MB, not 64\.0 MB"),
        ("worn", ["--fail-write", "1:100000"], "The card is failing", r"The card keeps nothing that is written to it\. It is worn out",
         r"\[FAIL\] The card keeps nothing that is written to it")]:
    @scenario("twl_fake_card_" + _name, "twl", "dsi", card_twl, writable=True, args=_more,
              desc="Memory Card > Fake card test on " + {
                  "real": "a real card", "lost": "a fake card that loses what is written above 20 MB",
                  "repeats": "a fake card that starts again from the beginning after 32 MB",
                  "worn": "a card that takes no more writes"}[_name] + ". The card is the same afterwards")
    def _(s, headline=_headline):
        s.boot().menu("fakecard").until("ask Fake card test").shot("ask").press("A")
        s.until("msg " + headline, 60000).shot("result").press("A")
        s.menu("storage").view_back("storage", "card", 60000)
        s.quick_check().save_report().press("B")
        return s.exit()

    @check
    def _(c, text=_text, line=_line):
        c.exit_ok()
        c.image_unchanged("sd")
        c.shot_text("result", text)
        c.sec_text("Storage / SD Card", line)
        # a line of its own: Repair Mode shows a note as part of the problem above it
        c.sec_text("Storage / SD Card", r"\[INFO\] Not looked for: lost and cross-linked files")


@scenario("twl_fake_card_stopped", "twl", "dsi", card_twl, writable=True, args=["--io-us", "2000"],
          desc="The fake card test, stopped with B while it writes: it puts everything back and has no result")
def _(s):
    s.boot().menu("fakecard").until("ask Fake card test").press("A").until("work").press("B")
    s.until("msg Fake card test", 60000).shot("stopped").press("A")
    return s.exit()


@check
def _(c):
    c.exit_ok()
    c.image_unchanged("sd")
    c.shot_text("stopped", r"Stopped\. Everything on the card is as it was before\.")


for _name, _slot, _headline, _text, _line in [
        ("clean", "0", "The card reads fine", r"MEDIC TEST \(ADME\)\s+Its title page was read 96 times, and every read was right",
         r"\[PASS\] Game card test: all 96 reads were right"),
        ("dirty", "9", "Dirty contacts", r"MEDIC TEST \(ADME\)\s+10 of 96 reads were wrong\. Take the card out and clean",
         r"\[WARN\] Game card test: 10 of 96 reads were wrong"),
        ("dead", "silent", "The card cannot be read", r"Nothing came back from the card\.\s+Take the card out and clean",
         r"\[WARN\] Game card test: the card could not be read\s+Nothing came back from it")]:
    @scenario("twl_gamecard_" + _name, "twl", "dsi", card_twl, args=["--slot1", _slot],
              settings=settings_with("gamecard"), unlocked="gamecard", desc="All Tests > System > Game Card Test (beta) with a " + {
                  "clean": "clean card", "dirty": "card that is read wrong now and then", "dead": "card that does not answer"}[_name])
    def _(s, headline=_headline):
        s.boot().menu("gamecard").until("ask Game Card Test").shot("ask").press("A")
        s.until("msg " + headline, 60000).shot("result").press("A").until("ask Game Card Test").press("B")
        s.quick_check().save_report().press("B")
        return s.exit()

    @check
    def _(c, text=_text, line=_line):
        c.exit_ok()
        c.shot_text("result", text)
        c.sec_text("Slot-1 / Slot-2", line)
        c.ok("MEDIC TEST" not in c.r.sections, "the game's name is not in the report")


for _name, _slot, _msg, _text in [
        ("empty", "empty", "msg Game Card Test", r"There is no game card in the slot"),
        ("locked", "locked", "msg Game Card Test", r"The program that started DS Medic does not let it use the game card slot")]:
    @scenario("twl_gamecard_" + _name, "twl", "dsi", card_twl, args=["--slot1", _slot],
              settings=settings_with("gamecard"), unlocked="gamecard", desc="Game Card Test (beta) with " + {"empty": "an empty slot", "locked": "a slot that the loader keeps to itself"}[_name])
    def _(s, locked=_name == "locked", msg=_msg):
        s.boot().menu("gamecard")
        if not locked:
            s.until("ask Game Card Test").press("A")
        s.until(msg).shot("no").press("A")
        if not locked:
            s.until("ask Game Card Test").press("B")
        return s.exit()

    @check
    def _(c, text=_text):
        c.exit_ok()
        c.shot_text("no", text)


def first_file_sector(ctx):
    """Where the first file of the card's first folder starts: {bad} in the options of the scenario."""
    with open(ctx["sd"], "rb") as f:
        def u16(at):
            return struct.unpack("<H", (f.seek(at), f.read(2))[1])[0]

        def u32(at):
            return struct.unpack("<I", (f.seek(at), f.read(4))[1])[0]
        part = u32(446 + 8)
        boot = part * 512
        per_cluster = (f.seek(boot + 13), f.read(1))[1][0]
        data = part + u16(boot + 14) + 2 * u32(boot + 36)

        def entries(cluster):
            f.seek((data + (cluster - 2) * per_cluster) * 512)
            raw = f.read(per_cluster * 512)
            for i in range(0, len(raw), 32):
                e = raw[i:i + 32]
                if e[0] and e[0] not in (0xE5, ord(".")) and not e[11] & 8:
                    yield e[11] & 16, e[26] | e[27] << 8 | e[20] << 16
        folder = next(c for is_dir, c in entries(2) if is_dir)
        file = next(c for is_dir, c in entries(folder) if not is_dir)
        ctx["bad"] = f"{data + (file - 2) * per_cluster + 1}:3"


@scenario("twl_read_test", "twl", "dsi", card_twl, sd="fat32.img", settings=settings_with("readtest"),
          unlocked="readtest", desc="Memory Card > Read Test on a good card: its files, and then all of it")
def _(s):
    s.boot().menu("readtest").until("ask3 Read Test").shot("ask").press("A")
    s.until("msg All your files can be read", 60000).shot("files").press("A")
    s.until("Memory Card").press("A").until("ask3 Read Test").press("Y")
    s.until("msg The whole card can be read", 60000).shot("whole").press("A")
    s.quick_check().save_report().press("B")
    return s.exit()


@check
def _(c):
    c.exit_ok()
    c.shot_text("ask", r"It never writes")
    c.shot_text("files", r"1\.5 MB, at \d+ KB/s\. The card reported no error\.")
    c.shot_text("whole", r"2\.1 GB, at \d+ KB/s\.")
    c.sec_text("Storage / SD Card", r"\[PASS\] Every sector of the card could be read")


@scenario("twl_read_test_bad", "twl", "dsi", card_twl, sd="fat32.img", settings=settings_with("readtest"),
          unlocked="readtest", prep=first_file_sector, args=["--card-bad", "{bad}"],
          desc="Read Test on a card with three sectors of a file that cannot be read")
def _(s):
    s.boot().menu("readtest").until("ask3 Read Test").press("A")
    s.until("msg The card is failing", 60000).shot("result").press("A")
    s.menu("storage").view_back("storage", "card", 60000)
    return s.exit()


@check
def _(c):
    c.exit_ok()
    c.shot_text("result", r"3 sectors cannot be read, 3 of them in use\. Copy your files to a PC now")
    c.sec_text("Storage / SD Card", r"\[FAIL\] 3 sectors cannot be read")


@scenario("twl_read_test_stopped", "twl", "dsi", card_twl, sd="fat32.img", settings=settings_with("readtest"),
          unlocked="readtest", args=["--io-us", "300"], desc="Read Test, stopped with B: it says how far it got")
def _(s):
    s.boot().menu("readtest").until("ask3 Read Test").press("Y").until("work").wait(60).press("B")
    s.until("msg Stopped before the end", 60000).shot("stopped").press("A")
    return s.exit()


@check
def _(c):
    c.exit_ok()
    c.shot_text("stopped", r"Up to there, everything could be read: .* of 2\.1 GB")
    c.text(r"Every sector of the card could be read", present=False)


@scenario("twl_card_space", "twl", "dsi", card_twl, sd="fat32.img", settings=settings_with("space"), unlocked="space",
          desc="Memory Card > Card Space: the biggest folder first, into it and back")
def _(s):
    s.boot().menu("space").until("card_space", 60000).shot("card")
    s.press("DOWN").shot("second").press("A").wait(20).shot("inside").press("B").wait(10).shot("back")
    s.press("B")
    return s.exit()


@check
def _(c):
    c.exit_ok()
    c.shot_text("card", r"The whole card .* in 1\d files")
    c.shot_text("card", r"_nds/.*_pico/|_nds/.*roms/")
    c.shot_text("inside", r"_pico 288.0 KB|_pico \d+\.\d KB in 5 files")
    c.shot_text("inside", r"picoLoader9\.bin .*A: open B: one folder up")
    c.shot_text("inside", r"TWiLightMenu", present=False)
    c.shot_text("back", r"The whole card")


@scenario("twl_card_space_many", "twl", "dsi", card_twl, sd="fat16.img", settings=settings_with("space"),
          unlocked="space", desc="Card Space: a folder with more files than the list has room for says so")
def _(s):
    s.boot().menu("space").until("card_space", 60000).shot("card").press("A").wait(20).shot("inside")
    s.press("B").wait(10).press("B")
    return s.exit()


@check
def _(c):
    c.exit_ok()
    c.shot_text("card", r"not listed", present=False)
    c.shot_text("inside", r"many .* in 80 files 16 smaller ones are not listed\.")
