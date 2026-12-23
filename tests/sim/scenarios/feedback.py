"""Send Feedback: the on-screen keyboard, the review, the server, the QR code for a GitHub issue and the copy on the card.

SPDX-License-Identifier: MIT
"""
import json
import os
import re
import urllib.parse

from cards import card_pico, card_twl
from config import VERSION
from harness import SETTINGS_OFF, check, scenario
from pictures import decode_qr
from pretend_server import BUILTIN, SETTINGS_SERVER, check_post, no_private, uploads
from steps import KB_DONE, kb_tap, kb_type


def feedback_posts(c):
    return [(h, b) for h, b in uploads(c.r.dir) if h.startswith("POST ") and " /dsmedic/feedback " in h]


def feedback_file(c, name="feedback_0001.txt"):
    p = os.path.join(c.r.card, "DSMedic", "feedback", name)
    return open(p, encoding="utf-8", errors="replace").read() if os.path.exists(p) else None


FB_TEXT = "Touch test stops at 10s? Can't finish it (DSi XL) - 100% repeatable!"


@scenario("twl_feedback_send", "twl", "dsi", card_twl, settings=SETTINGS_SERVER,
          desc="Send Feedback: a problem rated 4 of 5, typed on the keyboard (stylus, D-pad, Shift, symbols, "
               "delete), with the test results; the review shows it and it is sent to the server as JSON with "
               "nothing private in it")
def _(s):
    s.boot().simple("firmware", "firmware")  # diagnostics are off: no "Upload info?"
    s.menu("feedback").until("Send Feedback").shot("kinds").press("A")
    s.until("How is DS Medic?").shot("rating").press("DOWN").press("A")
    s.until("keyboard").shot("keyboard_empty")
    # the D-pad and A type a key, B deletes it
    s.press("RIGHT").press("A").press("B")
    kb_type(s, FB_TEXT).shot("keyboard_typed")
    kb_tap(s, KB_DONE)
    s.until("ask Add test results?").shot("add_results").press("A")
    s.until("ask3 Send Feedback").shot("review").press("A")
    s.until("msg Thank you", 20000).shot("thanks").press("A")
    s.until("DS Medic")
    return s.exit()


@check
def _(c):
    c.exit_ok()
    c.shot_text("kinds", r"Report a problem")
    c.shot_text("rating", r"Skip the rating")
    c.shot_text("keyboard_empty", r"What went wrong\?")
    c.shot_text("keyboard_empty", r"0/280")
    c.shot_text("keyboard_typed", re.escape(FB_TEXT[:30]))
    c.shot_text("keyboard_typed", f"{len(FB_TEXT)}/280")
    c.shot_text("add_results", r"Add how the \d+ tests? you ran ended")
    c.shot_text("review", r"Problem")
    c.shot_text("review", re.escape("Can't finish it"))
    c.shot_text("review", r"A: send it to your own server \(diag\.example\)")
    c.shot_text("review", r"Also sent: DS Medic " + re.escape(VERSION))
    c.shot_text("review", r"are hidden", present=False)
    c.shot_text("thanks", r"Feedback ID: SIM-\d+")
    posts = feedback_posts(c)
    c.ok(len(posts) == 1, f"one feedback POST (got {len(posts)})")
    c.ok(not [h for h, _ in uploads(c.r.dir) if " /dsmedic/upload " in h], "no diagnostics report was sent")
    if not posts:
        return
    head, body = posts[0]
    check_post(c, head, body, path="/dsmedic/feedback")
    try:
        j = json.loads(body)
    except Exception as e:
        c.ok(False, f"feedback is JSON ({e})")
        return
    fb, dev, app = j.get("feedback") or {}, j.get("device") or {}, j.get("app") or {}
    c.ok(j.get("schema") == "dsmedic-feedback/1", "schema dsmedic-feedback/1")
    c.ok(app.get("version") == VERSION and app.get("edition") == "TWiLight", f"app: {app}")
    c.ok(fb.get("kind") == "problem" and fb.get("rating") == 4, f"kind problem, rating 4 ({fb})")
    c.ok(fb.get("text") == FB_TEXT, f"the text as typed ({fb.get('text')!r})")
    c.ok(dev.get("mode") == "DSi" and dev.get("model") and dev.get("system_version"), f"device: {dev}")
    c.ok(set(dev) == {"model", "system_version", "mode", "flashcart"}, f"no other device facts ({sorted(dev)})")
    res = j.get("results") or []
    c.ok(any(r.get("id") == "firmware" for r in res), "the results hold the firmware check")
    c.ok(all(set(r) == {"id", "status", "score"} and r.get("status") in ("PASS", "INFO", "WARN", "FAIL", "SKIP")
             for r in res), "each result is id, status and score only")
    no_private(c, json.dumps(j), "feedback")
    c.ok("serial" not in body.decode(errors="replace"), "no serial number")
    c.ok(feedback_file(c) is None, "nothing saved on the card (it was sent)")


FB_IDEA = "Please add a test for the OldRouter wifi speed"  # the DS-mode Wi-Fi connection saved in the firmware


@scenario("pico_dslite_feedback_no_server", "pico", "dslite", card_pico, basic=True,
          desc="Send Feedback with no server on a DS Lite: an idea without a rating; the Wi-Fi name typed in it "
               "is hidden; a QR code opens a new GitHub issue, then it is saved on the card")
def _(s):
    s.boot().menu("feedback").until("Send Feedback").press("DOWN").press("A")
    s.until("How is DS Medic?")
    for _ in range(5):
        s.press("DOWN")
    s.press("A")
    s.until("keyboard")
    kb_type(s, FB_IDEA)
    s.press("START")
    s.until("ask3 Send Feedback").shot("review").press("A")
    s.until("qr").shot("issue_qr").press("B")
    s.until("ask Send Feedback").shot("after_qr").press("B")
    s.until("ask3 Send Feedback").press("Y")
    s.until("msg Feedback saved").shot("saved").press("A")
    s.until("DS Medic")
    return s.exit()


@check
def _(c):
    c.exit_ok()
    c.shot_text("review", r"This copy of DS Medic has no server built in")
    c.shot_text("review", r"Names, networks and serial numbers are hidden")
    c.shot_text("review", r"Please add a test for the \(hidden\) wifi speed")
    c.shot_text("review", r"OldRouter", present=False)
    c.shot_text("review", r"Add test results", present=False)
    c.shot_text("issue_qr", r"new issue on DS Medic's GitHub page")
    c.shot_text("after_qr", r"Did your phone open the new issue\?")
    c.shot_text("saved", r"DSMedic/feedback/feedback_0001\.txt")
    c.shot_text("saved", r"open github\.com/snakeyfr/DSMedic/issues/new on")
    c.ok(not uploads(c.r.dir), "nothing was sent")
    text = decode_qr(c, "issue_qr")
    if text is not None:
        start = "https://github.com/snakeyfr/DSMedic/issues/new?title=Feedback%3A+Idea+%28DS+Medic+" + VERSION
        c.ok(text.startswith(start), f"the QR code opens a new issue ({text[:90]!r})")
        q = urllib.parse.parse_qs(urllib.parse.urlsplit(text).query)
        body = (q.get("body") or [""])[0]
        c.ok(body.startswith("Please add a test for the (hidden) wifi speed\n\n---\n"), f"issue body ({body!r})")
        c.ok("Nintendo DS Lite, DS mode" in body and "Rating" not in body and "Tests:" not in body,
             "the body names the console, no rating and no tests")
        no_private(c, urllib.parse.unquote_plus(text), "QR code")
    f = feedback_file(c)
    c.ok(f is not None, "DSMedic/feedback/feedback_0001.txt")
    if f:
        c.ok(f.startswith("DS Medic feedback\n"), "the copy starts with its title")
        for want in ("Kind: Idea", "Rating: not given", "Please add a test for the (hidden) wifi speed",
                     "Console: Nintendo DS Lite, DS mode", "Test results: not included",
                     "github.com/snakeyfr/DSMedic/issues/new"):
            c.ok(want in f, f"the copy holds {want!r}")
        no_private(c, f, "the copy")


# The longest texts of the review: with something hidden, and each way to send it.
for _name, _settings, _args, _text in [
        ("builtin", SETTINGS_OFF, BUILTIN, r"A: send it encrypted to the DS Medic server over your saved Wi-Fi\. It is never shared "
                                           r"or used against you\.\s+Y: a QR code opens it on your phone\."),
        ("https", SETTINGS_OFF + "server=https://diag.example/\r\n", [], r"starts with https://, which the DS cannot use\. Use an "
                                                                               r"http://\s+address\.\s+A QR code opens it\s+on your phone as a GitHub issue\.")]:
    @scenario("pico_dslite_feedback_" + _name, "pico", "dslite", card_pico, basic=True, settings=_settings, args=_args,
              desc="Send Feedback with a hidden word: the review's text fits " +
                   {"builtin": "with DS Medic's own server", "https": "when the server address cannot be used"}[_name])
    def _(s):
        s.boot().menu("feedback").until("Send Feedback").press("A").until("How is DS Medic?").press("A").until("keyboard")
        kb_type(s, "OldRouter is slow")
        s.press("START").until("ask3 Send Feedback").shot("review").press("B")
        s.until("keyboard").press("SELECT").until("How is DS Medic?").press("B").until("Send Feedback").press("B").until("DS Medic")
        return s.exit()

    @check
    def _(c, text=_text):
        c.exit_ok()
        c.shot_text("review", r"Read it on the top screen first\. Names,\s+networks and serial numbers are hidden\.")
        c.shot_text("review", text)


@scenario("twl_feedback_server_down", "twl", "dsi", card_twl, settings=SETTINGS_SERVER, args=["--server-fail"],
          desc="Send Feedback when the server does not answer: a copy is saved on the card and the review comes "
               "back; Edit, then SELECT leaves the keyboard with the text kept")
def _(s):
    s.boot().menu("feedback").until("Send Feedback").press("DOWN").press("DOWN").press("A")
    s.until("How is DS Medic?").press("A")
    s.until("keyboard")
    kb_type(s, "The NAND page is hard to read")
    kb_tap(s, KB_DONE)
    s.until("ask3 Send Feedback").press("A")
    s.until("msg Not sent", 20000).shot("not_sent").press("A")
    s.until("ask3 Send Feedback").shot("review_again").press("B")
    s.until("keyboard").shot("kept").press("SELECT")
    s.until("How is DS Medic?").press("B")
    s.until("Send Feedback").press("B")
    s.until("DS Medic")
    return s.exit()


@check
def _(c):
    c.exit_ok()
    c.shot_text("not_sent", r"The DS Medic server did not answer")
    c.shot_text("not_sent", r"DSMedic/feedback/feedback_0001\.txt")
    c.shot_text("kept", r"The NAND page is hard to read")
    posts = feedback_posts(c)
    c.ok(len(posts) == 1, f"it tried once (got {len(posts)})")
    f = feedback_file(c)
    c.ok(f is not None and "Kind: Confusing" in f and "Rating: 5 of 5" in f and "The NAND page is hard to read" in f,
         "the copy on the card")
