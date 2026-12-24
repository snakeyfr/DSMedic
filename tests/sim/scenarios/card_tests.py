"""The fake card test and the Game Card Test.

SPDX-License-Identifier: MIT
"""
from cards import card_twl
from harness import SETTINGS_GAMECARD, check, scenario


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
    @scenario("twl_gamecard_" + _name, "twl", "dsi", card_twl, args=["--slot1", _slot], settings=SETTINGS_GAMECARD,
              desc="All Tests > System > Game Card Test (beta) with a " + {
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
    @scenario("twl_gamecard_" + _name, "twl", "dsi", card_twl, args=["--slot1", _slot], settings=SETTINGS_GAMECARD,
              desc="Game Card Test (beta) with " + {"empty": "an empty slot", "locked": "a slot that the loader keeps to itself"}[_name])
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
