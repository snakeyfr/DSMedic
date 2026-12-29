#!/usr/bin/env python3
# DS Medic - the app's texts in other languages.
# SPDX-License-Identifier: MIT
#
#   lang.py update        makes lang/*.po fit the code: new texts are added
#                         without a translation, texts that are gone are removed
#   lang.py build OUT.c   the tables that src/core/common/lang.c uses
#   lang.py check         looks for mistakes in the translations
#
# lang/<language>.po are the usual translation files (Poedit opens them):
#
#   msgid "%d of %d checked"      the text in the code
#   msgstr "%d von %d geprüft"    what the console shows instead
#
# A text without a translation stays in English. What the code has in English
# on purpose, such as reports, logs and names, is in lang/english.txt.
#
# In a text, %s stands for another text and %d or %lu for a number. They can
# change places: "%2$s ... %1$d". {1?day|days} is "day" when the first number
# is one, and "days" otherwise. The console's fonts have the letters of Western
# Europe (Latin-1) and these signs: ✓ ✗ ▲ ▼ ◀ ▶ • ° ♥ ➤ ⚠ ⓘ

import collections
import glob
import json
import os
import re
import subprocess
import sys
import zlib

import gen_fixes

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
LANGUAGES = ["fr", "de", "it", "es"]  # in the order of dm_lang in src/core/common/lang.h
NAMES = {"fr": "French", "de": "German", "it": "Italian", "es": "Spanish"}
BUILDS = ["-DDM_EDITION_TWL", "-DDM_EDITION_DSPICO", "-DDM_EDITION_FLASHCART"]
CORE_INC = sorted({"-I" + os.path.dirname(p) for d in ("core", "third_party")  # as in the Makefile
                   for p in glob.glob(f"src/{d}/*/*.h", root_dir=ROOT)})

SIGNS = "✓✗▲▼◀▶•°♥➤⚠ⓘ"  # the fonts have these as 0x80, 0x81, ...
PLAIN = {"œ": "oe", "Œ": "OE", "’": "'", "‘": "'", "“": '"', "”": '"', "„": '"', "–": "-", "—": "-", "…": "...",
         "\u202f": " ", "\u2009": " "}


def to_font(s):
    """A text in the letters of the console's fonts. A letter they do not have stays as it is."""
    out = "".join(PLAIN.get(c, c) for c in s)
    return "".join(chr(0x80 + SIGNS.index(c)) if c in SIGNS else c for c in out)


def from_font(s):
    return "".join(SIGNS[ord(c) - 0x80] if 0x80 <= ord(c) < 0x80 + len(SIGNS) else c for c in s)


# ---------------------------------------------------------------------------
# formats: the same rules as src/core/common/lang.c

SPEC = re.compile(r"%(?:(\d+)\$)?([-+ #0]*)(\*|\d+)?(?:\.(\*|\d*))?(hh|h|ll|l|j|z|t)?([a-zA-Z%])")


def text_hash(s):
    h = 2166136261
    b = s.encode("latin-1")
    i = 0
    while i < len(b):
        c = b[i]
        i += 1
        h = ((h ^ c) * 16777619) & 0xFFFFFFFF
        if c != 0x25:
            continue
        while i < len(b) and b[i] in b"-+ #.*0123456789":
            h = ((h ^ b[i]) * 16777619) & 0xFFFFFFFF
            i += 1
        while i < len(b) and b[i] in b"hljzt":
            i += 1
    return h


def specs(s):
    return [m for m in SPEC.finditer(s) if m.group(6) != "%"]


def arguments(en):
    """What kind each argument of a format is: "s" a text, "d" a whole number, "f" a fraction, "c" a letter."""
    return ["d" if m.group(6) in "diuxXo" else "f" if m.group(6) in "feg" else m.group(6) for m in specs(en)]


CHOICE = re.compile(r"\{(\d+)\?([^|{}]*)\|([^{}]*)\}")


def mistakes(en, text):
    """What is wrong with a translation (both as the code has them)."""
    out = []
    if text.startswith("=") and not en.startswith("="):  # not a mark for "the same as in English": people would see it
        out.append("begins with =")
    args = arguments(en)
    found = specs(CHOICE.sub(lambda m: m.group(2), text))
    other = specs(CHOICE.sub(lambda m: m.group(3), text))
    if args or "%%" in en:
        for m in found + other:
            if m.start() < 0:
                continue
        for got in (found, other):
            numbered = [m for m in got if m.group(1)]
            if numbered and len(numbered) != len(got):
                out.append("some of its % have a number and some have not")
                break
            for i, m in enumerate(got):
                n = int(m.group(1)) if m.group(1) else i + 1
                kind = "d" if m.group(6) in "diuxXo" else "f" if m.group(6) in "feg" else m.group(6)
                if n < 1 or n > len(args):
                    out.append(f"{m.group(0)} is more than the English text has")
                elif kind != args[n - 1]:
                    out.append(f"{m.group(0)} is not what the English text has there")
        for m in CHOICE.finditer(text):
            if not 1 <= int(m.group(1)) <= len(args) or args[int(m.group(1)) - 1] != "d":
                out.append(f"{m.group(0)} does not name a number of the English text")
        if len(re.findall("%", text)) != len(re.findall("%", "".join(m.group(0) for m in SPEC.finditer(text)))):
            out.append("a % that means nothing")
        used = {int(m.group(1)) if m.group(1) else i + 1 for got in (found, other) for i, m in enumerate(got)}
        for i, kind in enumerate(args):
            # texts such as the "s" of a plural may be left out
            if i + 1 not in used and kind != "s" and f"{{{i + 1}?" not in text:
                out.append(f"the number {i + 1} of the English text is missing")
    for name, edge in (("start", lambda s: re.match(r"[\s]*", s).group(0)), ("end", lambda s: re.search(r"[\s]*$", s).group(0))):
        if edge(en) != edge(text):
            out.append(f"other spaces or line breaks at the {name}")
    if "\x01" in text:
        out.append("a sign it cannot have")
    for c in sorted(set(text)):
        if c != "\n" and not (" " <= c <= "~" or 0xA0 <= ord(c) <= 0xFF or 0x80 <= ord(c) < 0x80 + len(SIGNS)):
            out.append(f"the fonts have no {c!r}")
    return out


# ---------------------------------------------------------------------------
# .po files

UNESCAPE = {"n": "\n", "t": "\t", '"': '"', "\\": "\\"}


def unquote(s):
    return re.sub(r"\\(.)", lambda m: UNESCAPE.get(m.group(1), m.group(1)), s)


def quote(s):
    return s.replace("\\", "\\\\").replace('"', '\\"').replace("\n", "\\n").replace("\t", "\\t")


def read_po(path):
    """{ English text: translation }, both in the fonts' letters. Marked as "fuzzy": not used."""
    out, entry, field = {}, {}, None
    fuzzy = fuzzy_next = False  # of this entry, and of the one that comes after the "#, fuzzy" line
    if not os.path.exists(path):
        return out

    def done():
        if entry.get("msgid") and entry.get("msgstr") and not fuzzy:
            out[to_font(entry["msgid"])] = to_font(entry["msgstr"])

    with open(path, encoding="utf-8") as f:
        for n, line in enumerate(f, 1):
            line = line.strip()
            m = re.match(r'(msgid|msgstr)?\s*"(.*)"$', line)
            if m:
                if m.group(1) == "msgid":
                    done()
                    entry = {}
                    fuzzy = fuzzy_next
                    fuzzy_next = False
                if m.group(1):
                    field = m.group(1)
                    entry[field] = ""
                entry[field] += unquote(m.group(2))
            elif line.startswith("#,") and "fuzzy" in line:
                fuzzy_next = True
            elif line and not line.startswith("#"):
                sys.exit(f"{path}:{n}: this is not a line of a .po file")
        done()
    return out


def write_po(path, lang, texts, old, where):
    """texts: the English ones, in the order of the code."""
    with open(path, "w", encoding="utf-8") as f:
        f.write(f"# DS Medic in {NAMES[lang]}. tools/lang.py says how this works.\n"
                "# Made with the help of AI. Do you speak it? Corrections are welcome.\n"
                'msgid ""\nmsgstr ""\n'
                f'"Project-Id-Version: DS Medic\\n"\n"Language: {lang}\\n"\n'
                '"MIME-Version: 1.0\\n"\n"Content-Type: text/plain; charset=UTF-8\\n"\n'
                '"Content-Transfer-Encoding: 8bit\\n"\n')
        for en in texts:
            f.write("\n")
            for w in where[en]:
                f.write(f"#: {w}\n")
            for name, s in (("msgid", en), ("msgstr", old.get(en, ""))):
                parts = re.findall(r"[^\n]*\n+|[^\n]+$", from_font(s)) if "\n" in s else [from_font(s)]
                if len(parts) > 1:
                    f.write(f'{name} ""\n' + "".join(f'"{quote(p)}"\n' for p in parts))
                else:
                    f.write(f'{name} "{quote(from_font(s))}"\n')


# ---------------------------------------------------------------------------
# the texts in the code

TOKEN = re.compile(r'"(?:\\.|[^"\\])*"|\'(?:\\.|[^\'\\])*\'|[A-Za-z_]\w*|\d[\w.]*|\s+|.', re.S)
KEYWORDS = {"if", "while", "for", "switch", "return", "sizeof", "do", "else", "case"}
ESCAPES = {"n": "\n", "t": "\t", "r": "\r", "0": "\0", '"': '"', "\\": "\\", "'": "'", "?": "?"}

# Calls whose texts nobody reads on the console.
# Calls that show even a single word in small letters, which looks like a word for programs.
SHOWN = set("""N_ phrase phrase_add vphrase sec_add sec_kv sec_set_kv sec_pass sec_info sec_warn sec_fail sec_note sec_head sec_bar
sec_summary ui_text ui_text_center ui_text_right ui_textf ui_wrap bot_title bot_button step clue msg_box ask_yes_no ask_choice3
repair_log""".split())

NOT_SHOWN = set("""strcmp strncmp strcasecmp strncasecmp strstr strchr strrchr strspn strcspn strpbrk memcmp memcpy fopen fprintf fputs
printf puts remove rename mkdir sscanf __attribute__ asm _Static_assert __asm__ __asm __declspec dm_json_str dm_json_int dm_json_bool dm_json_raw
dm_json_obj dm_json_arr dm_json_key dm_json_num dm_ini_get dm_ini_set dm_ini_bool plat_snapshot fs_exists fs_dir fs_read app_error diag_log
install_log_line install_log tput repair_path crypto_blake2b dm_seal_open cover is_dir has_file starts ends_with has get put_line""".split())


def literal(tok):
    s = tok[1:-1]

    def one(m):
        e = m.group(1)
        if e[0] == "x":
            return chr(int(e[1:], 16))
        if e[0] in "01234567" and len(e) > 1:
            return chr(int(e, 8))
        return ESCAPES.get(e, e)

    return re.sub(r"\\(x[0-9A-Fa-f]{1,2}|[0-7]{1,3}|.)", one, s)


def literals(code):
    """(text, call it is in, argument, variable it belongs to), for each text of preprocessed C code."""
    toks = [t for t in TOKEN.findall(code) if not t.isspace()]
    stack, prev, var, n = [], "", "", 0
    while n < len(toks):
        t = toks[n]
        if t[0] == '"':
            s = literal(t)
            while n + 1 < len(toks) and toks[n + 1][0] == '"':
                n += 1
                s += literal(toks[n])
            call = next((c for c in reversed(stack) if c[0]), stack[-1] if stack else ["", 0])
            yield s, call[0], call[1], var
        elif t == "(":
            stack.append([prev if re.match(r"[A-Za-z_]", prev) and prev not in KEYWORDS else "", 0])
        elif t == "{":
            stack.append(["", 0])
        elif t in ")}":
            if stack:
                stack.pop()
        elif t == ",":
            if stack:
                stack[-1][1] += 1
        elif t == "=" and not any(c[0] for c in stack):
            back = n - 1
            while back > 0 and toks[back] == "]":
                while back > 0 and toks[back] != "[":
                    back -= 1
                back -= 1
            if toks[back] not in "{,.":  # not "[NAME] = " or ".name = " in a list
                var = toks[back]
        elif t == ";" and not stack:
            var = ""
        prev = t
        n += 1


def preprocessed(path, define):
    """The file's own code, as the build with this define has it."""
    if path.startswith("src/plat/ds/"):  # needs the DS toolchain: as it is, without its comments
        code = open(os.path.join(ROOT, path), encoding="utf-8").read()
        return re.sub(r"//[^\n]*|/\*.*?\*/|^\s*#[^\n]*", "", code, flags=re.S | re.M)
    p = subprocess.run(["gcc", "-E", "-DDM_LANG_EXTRACT", define, *CORE_INC, "-Isrc/app", "-Isrc/plat", "-Isrc/third_party/monocypher", "-Isrc/third_party/qrcodegen", "-Isrc/third_party/puff",
                        path], capture_output=True, text=True, cwd=ROOT)
    if p.returncode:
        sys.exit(p.stderr[-2000:])
    out, mine = [], False
    for line in p.stdout.splitlines():
        m = re.match(r'# \d+ "([^"]*)"', line)
        if m:
            mine = m.group(1) == path or (m.group(1).startswith("src/") and "third_party" not in m.group(1))
        elif mine:
            out.append(line)
    return "\n".join(out)


# Texts for programs, not for people: no words, or only one that is a name in code.
CODE = re.compile(r"[a-z0-9_.\-/=:%*#+$]*|[/_.]?[\w.\-/%*]*[/._\\][\w.\-/%*]*|[A-Z0-9_.\-/]*[0-9_./][A-Z0-9_.\-/]*")


# How much room there is: so many letters, or so many lines of so many letters.
TITLE, ITEM, ABOUT = 37, 38, (39, 6)
ROOM = {
    ("msg_box", 0): TITLE, ("msg_box", 1): (40, 11), ("ask_yes_no", 0): TITLE, ("ask_yes_no", 1): (40, 10),
    ("ask_yes_no", 2): 15, ("ask_yes_no", 3): 15, ("ask_choice3", 0): TITLE, ("ask_choice3", 1): (40, 8),
    ("ask_choice3", 2): 36, ("ask_choice3", 3): 36, ("ask_choice3", 4): 36, ("bot_title", 0): TITLE, ("bot_footer", 0): 42,
    ("menu_pick", 0): TITLE, ("menu_pick_ex", 0): TITLE, ("tiles_pick", 0): TITLE, ("qr_screen", 0): TITLE, ("qr_screen", 2): (40, 12),
    ("app_warning", 1): TITLE, ("app_warning", 2): (38, 10), ("work_begin", 0): TITLE, ("work_begin", 1): (40, 3),
    ("work_begin_net", 0): TITLE, ("work_begin_net", 1): (40, 3), ("work_begin_repair", 0): TITLE, ("work_begin_repair", 1): (40, 3),
    ("sec_init", 2): 34, ("sec_kv", 2): 26, ("sec_set_kv", 1): 26, ("sec_head", 1): 40, ("top_describe", 0): 39, ("top_describe", 1): ABOUT,
    ("tip", "title"): 36, ("tip", "text"): (40, 9), ("tool", "name"): 39,
}


def too_long(text, places):
    """Whether a text is too long for a place where it is shown (what depends on its arguments, only the simulator can tell)."""
    if "%" in text:
        return ""
    for place in places:
        room = ROOM.get((place[1], place[2])) or ({0: ITEM, 1: ABOUT}.get(place[2]) if place[3] == "items" and not place[1] else None)
        if isinstance(room, int) and len(text) > room:
            return f"{len(text)} letters, there is room for {room}"
        if isinstance(room, tuple) and len(gen_fixes.wrap(text, room[0])) > room[1]:
            return f"{len(gen_fixes.wrap(text, room[0]))} lines of {room[0]} letters, there is room for {room[1]}"
    return ""


def looks_like_text(s):
    if "\r" in s or s.startswith(("# ", "DSMedic/", "version = ")) or re.fullmatch(r"get \w+\.txt", s) or re.fullmatch(r"[A-Z][a-z]{2} [ \d]\d \d{4}", s):  # for files and for the server; the day of the build
        return False
    if re.fullmatch(r"[ABXYLR+]+: %s", s):  # what a button does: some languages put a space before the colon
        return True
    words = SPEC.sub("", s)
    return bool(re.search(r"[A-Za-z]{2}", words)) and not CODE.fullmatch(s)


def sources():
    return ([p for d in ("src/app", "src/core") for p in sorted(glob.glob(d + "/**/*.c", root_dir=ROOT, recursive=True)) if "/gen/" not in p] + sorted(glob.glob("src/plat/ds/*.c", root_dir=ROOT)))


def in_code():
    """{ text: { (file, call, argument, variable) } } of all builds."""
    found = collections.OrderedDict()
    for path in sources():
        for define in BUILDS if "src/app" in path or "ifdef DM_EDITION" in open(os.path.join(ROOT, path), encoding="utf-8").read() else BUILDS[:1]:
            for s, call, arg, var in literals(preprocessed(path, define)):
                if (looks_like_text(s) and call not in NOT_SHOWN) or (call in SHOWN and re.fullmatch("[a-z]{2,}", s)) or call == "N_":
                    found.setdefault(s, collections.OrderedDict())[(path, call, arg, var)] = True
    # The lists that the app gets from its server, or has built in: what it knows of them is translated, too.
    with open(os.path.join(ROOT, "tools/fixes.txt"), encoding="utf-8") as f:
        tips, problems = gen_fixes.parse(f.read())
    if problems:
        sys.exit("\n".join(problems))
    for tip in tips:
        for field in ("title", "text"):
            found.setdefault(tip[field], collections.OrderedDict())[("tools/fixes.txt", "tip", field, "")] = True
    with open(os.path.join(ROOT, "server/content/tools.json"), encoding="utf-8") as f:
        offered = json.load(f)
    for tool in offered["tools"] + offered["links"]:
        for field in ("name", "about", "note"):
            if field in tool:
                found.setdefault(tool[field], collections.OrderedDict())[("server/content/tools.json", "tool", field, "")] = True
    return found


def read_english():
    """lang/english.txt: texts that stay in English. A line "@ name" stands for all texts of a variable or call."""
    texts, names = set(), set()
    path = os.path.join(ROOT, "lang/english.txt")
    if os.path.exists(path):
        for line in open(path, encoding="utf-8"):
            line = line.rstrip("\n")
            if line.startswith("@ "):
                names.add(line[2:].split("  ")[0].strip())
            elif line and not line.startswith("# "):
                texts.add(to_font(unquote(line)))
    return texts, names


def to_translate():
    """The texts of the code that people read: { text: places }, in the order of the code."""
    texts, names = read_english()
    out = collections.OrderedDict()
    for s, places in in_code().items():
        if s in texts:
            continue
        left = [p for p in places if p[1] not in names and p[3] not in names and os.path.basename(p[0]) not in names]
        if left:
            out[s] = left
    return out


# ---------------------------------------------------------------------------


def po(lang):
    return os.path.join(ROOT, "lang", lang + ".po")


def update():
    texts = to_translate()
    where = {s: sorted({p[0] for p in places}) for s, places in texts.items()}
    os.makedirs(os.path.join(ROOT, "lang"), exist_ok=True)
    for lang in LANGUAGES:
        old = read_po(po(lang))
        write_po(po(lang), lang, list(texts), old, where)
        have = sum(1 for s in texts if s in old)
        print(f"lang/{lang}.po: {have} of {len(texts)} texts translated, {sum(1 for s in old if s not in texts)} taken out")


def tables():
    """(hash, English text) in order, and { language: { English text: translation } }."""
    all_po = {lang: read_po(po(lang)) for lang in LANGUAGES}
    keys = {}
    for texts in all_po.values():
        for en in texts:
            other = keys.setdefault(text_hash(en), en)
            if other != en and text_hash(en) == text_hash(other) and SPEC.sub("%", en) != SPEC.sub("%", other):
                sys.exit(f"two texts have the same hash, change one: {en!r} and {other!r}")
    return sorted(keys.items()), all_po


def build(out):
    keys, all_po = tables()
    lines = ["// Made by tools/lang.py from lang/*.po. Do not edit.", '#include "lang.h"', "",
             f"const int dm_lang_nkeys = {len(keys)};", f"const uint32_t dm_lang_keys[{len(keys) or 1}] = {{"]
    lines += ["    " + ", ".join(f"0x{h:08X}" for h, _ in keys[i:i + 10]) + "," for i in range(0, len(keys), 10)] + ["};"]
    packs = ["    { 0 }, // English: the texts in the code"]
    for lang in LANGUAGES:
        raw = b"".join(all_po[lang].get(en, "").encode("latin-1") + b"\0" for _, en in keys)
        z = zlib.compressobj(9, zlib.DEFLATED, -15)
        packed = z.compress(raw) + z.flush()
        if not all_po[lang]:
            raw = packed = b""
        lines += [f"static const uint8_t k_{lang}[] = {{"]
        lines += ["    " + ",".join(str(b) for b in packed[i:i + 32]) + "," for i in range(0, len(packed), 32)] or ["    0"]
        lines += ["};"]
        packs.append(f"    {{ k_{lang}, {len(packed)}, {len(raw)} }},")
    lines += ["const dm_lang_pack dm_lang_packs[DM_LANG_COUNT] = {"] + packs + ["};", ""]
    os.makedirs(os.path.dirname(os.path.abspath(out)), exist_ok=True)
    with open(out, "w", encoding="utf-8") as f:
        f.write("\n".join(lines))


def check():
    bad = 0
    texts = to_translate()
    _, all_po = tables()
    for lang in LANGUAGES:
        said = all_po[lang]
        for en, text in said.items():
            for what in mistakes(en, text) + [w for w in [too_long(text, texts.get(en, []))] if w]:
                print(f"lang/{lang}.po: {from_font(en)[:70]!r}: {what}")
                bad += 1
            # drawing it twice must not translate it twice
            if text != en and said.get(text, text) != text:
                print(f"lang/{lang}.po: {from_font(en)!r} is {from_font(text)!r}, which is also an English text with another translation")
                bad += 1
        gone = [en for en in said if en not in texts]
        if gone:
            print(f"lang/{lang}.po: {len(gone)} texts are not in the code any more: run tools/lang.py update")
            bad += 1
    missing = {lang: [s for s in texts if s not in all_po[lang]] for lang in LANGUAGES}
    if any(missing.values()):
        print("without a translation, so in English: " + ", ".join(f"{len(v)} in {k}" for k, v in missing.items()))
    print(f"languages: {len(texts)} texts, {len(LANGUAGES)} languages, {bad} mistakes")
    return 1 if bad else 0


if __name__ == "__main__":
    what = sys.argv[1] if len(sys.argv) > 1 else ""
    if what == "update":
        update()
    elif what == "build" and len(sys.argv) == 3:
        build(sys.argv[2])
    elif what == "check":
        sys.exit(check())
    else:
        sys.exit("usage: lang.py update | build OUT.c | check")
