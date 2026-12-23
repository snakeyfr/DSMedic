#!/usr/bin/env python3
"""DS Medic - tests with broken data: runs the parts of tests/fuzz, several at once.

    python3 tests/fuzz/run.py build/host/fuzzer build/fuzz [--seconds 30] [--jobs 4] [card nand ...]

Each part starts from something sound (SEEDS) and the words it knows (WORDS), and changes them over and over. What
reached new code is kept in <out>/<part>/found for the next run. An input that fails is kept as <out>/<part>/crash-...;
FUZZ=<part> build/host/fuzzer <that file> runs it again.
"""
import argparse
import os
import re
import struct
import subprocess
import sys
import zlib
from concurrent.futures import ThreadPoolExecutor

HERE = os.path.dirname(os.path.abspath(__file__))
TOP = os.path.dirname(os.path.dirname(HERE))


# ---- something sound to start from --------------------------------------------------------------------------------

def crc16(data, crc=0xFFFF):
    for b in data:
        crc ^= b
        for _ in range(8):
            crc = crc >> 1 ^ (0xA001 if crc & 1 else 0)
    return crc


def firmware(console_type):
    """How a firmware chip starts and ends, as fuzz_firmware() puts it together."""
    head = bytearray(b"\xFF" * 0x200)
    head[0x00:0x10] = bytes(8) + b"MACP" + bytes(4)
    head[0x18:0x1D] = bytes([0x21, 0x09, 0x15, 0x03, 0x06])
    head[0x1D] = console_type
    head[0x20:0x22] = struct.pack("<H", 0x3FE00 // 8)
    wifi = bytearray(0x1D6)
    wifi[0:2] = struct.pack("<H", 0x138)
    wifi[3] = 5
    wifi[0xA:0x12] = bytes([0x00, 0x09, 0xBF, 1, 2, 3, 0xFE, 0x3F])
    head[0x2C:0x2C + 0x138] = wifi[:0x138]
    head[0x2A:0x2C] = struct.pack("<H", crc16(bytes(head[0x2C:0x2C + 0x138]), 0))
    user = bytearray(0x100)
    user[0] = 5
    user[2:5] = bytes([3, 7, 14])
    user[6:16] = "Test".encode("utf-16-le").ljust(10, b"\0")
    user[0x1A] = 4
    user[0x58:0x64] = struct.pack("<HHBBHHBB", 0x200, 0x200, 32, 32, 0xE00, 0xE00, 223, 159)
    user[0x64] = 1
    user[0x70:0x72] = struct.pack("<H", 5)
    user[0x72:0x74] = struct.pack("<H", crc16(bytes(user[:0x70])))
    ap = bytearray(0x100)
    ap[0x40:0x44] = b"Home"
    ap[0xFE:0x100] = struct.pack("<H", crc16(bytes(ap[:0xFE]), 0))
    return bytes([0]) + bytes(head) + bytes(user * 2) + bytes(ap * 6)


def program(title=b"TESTGAME", unit=0):
    h = bytearray(0x220)
    h[0:8] = title
    h[0xC:0x12] = b"ATSE01"
    h[0x12] = unit
    h[0x14] = 7
    h[0x20:0x30] = struct.pack("<IIII", 0x4000, 0x2000000, 0x2000000, 0x1000)
    h[0x30:0x40] = struct.pack("<IIII", 0x6000, 0x2380000, 0x2380000, 0x1000)
    h[0x80:0x84] = struct.pack("<I", 0x8000)
    h[0x15C:0x15E] = struct.pack("<H", 0xCF56)
    h[0x15E:0x160] = struct.pack("<H", crc16(bytes(h[:0x15E])))
    return bytes(h)


def read(name):
    with open(os.path.join(TOP, name), "rb") as f:
        return f.read()


def narc(name, data):
    fnt = struct.pack("<IHH", 8, 0, 1) + bytes([len(name)]) + name + b"\0"
    fnt += b"\xFF" * (-len(fnt) % 4)
    fat = struct.pack("<II", 0, len(data))
    body = (b"BTAF" + struct.pack("<II", 12 + len(fat), 1) + fat
            + b"BTNF" + struct.pack("<I", 8 + len(fnt)) + fnt
            + b"GMIF" + struct.pack("<I", 8 + len(data)) + data)
    return b"NARC" + struct.pack("<HHIHH", 0xFFFE, 0x100, 16 + len(body), 16, 3) + body


def seeds():
    deflate = zlib.compressobj(9, zlib.DEFLATED, -15)
    packed = deflate.compress(b"DS Medic " * 40) + deflate.flush()
    fixes = read("tools/fixes.txt")
    tmd = bytearray(0x208)
    tmd[0x18C:0x194] = bytes.fromhex("0003000F484E4C45")
    tmd[0x1DE:0x1E0] = b"\0\1"
    tmd[0x1EC:0x1F4] = struct.pack(">Q", 100)
    sha = b"0123456789abcdef0123456789abcdef01234567"
    plain = [bytes([i, 0, 0, 0]) for i in range(8)]
    return {
        "card": plain + [bytes([i, 1, 3, 0]) for i in range(4)] + [bytes([i, 2, 3, 0]) for i in range(4)],
        "nand": [bytes([i, 0, 0, 0]) for i in (0, 3, 7, 16, 128, 131)] + [bytes([i, 1, 2, 0]) for i in (0, 128)],
        "settings": [b"; DS Medic settings\r\nprivacy=on\r\ntheme=surprise\r\nlanguage=fr\r\nunlocked=updates history\r\n",
                     b"diagnostics=on\nserver=http://example.com/\nresults=scores\nnand_tools=on\nlast_message=5\n",
                     b"[SRLOADER]\r\nROM_PATH = sd:/game.nds\r\nAUTORUNGAME = 0\r\nTHEME=0\r\n\r\n[OTHER]\r\nA=1\r\n",
                     b"[OTHER]\nA=1\n[SRLOADER]\nLAUNCH_TYPE = 1\nPREVIOUS_USED_DEVICE = 1"],
        "logs": [b"\x8F\1# DSMedic battery log v1,DSi,4,1\r\n0,15,0\r\n60,15,0\r\n9000,7,0\r\n18000,1,0\r\n# end\r\n",
                 b"\0\0# DSMedic battery log v1,DS Lite,3,0\n0,0,0\n3600,0,0\n40000,1,0\n",
                 b"\3\1date,check,score,parts\r\n2026-12-23 14:05,Quick,92,nand=100 storage=85 clock=100\r\n"
                 b"(clock not set),Full,40,memory=100\r\n"],
        "help": [b"\2nand\0\0\0\0\0\0\0" + b"MBR signature missing".ljust(79, b"\0") + fixes[:1500],
                 b"\1*\0\0\0\0\0\0\0\0\0\0" + b"exFAT".ljust(79, b"\0") + fixes[1500:4500]],
        "tools": [b"\5[tools]\nupdated = 2026-12-23\n[tool]\nid = test\nname = Test\nversion = 1.0\nfile = test.nds\n"
                  b"install = /test.nds\nsize = 1000\nsha1 = " + sha + b"\nwhere = sd\nconsole = dsi\nkind = installer\n"
                  b"nand = yes\nfixes = BIOS | exFAT\nabout = What it is.\nabout = More.\nnote = Run it.\n"
                  b"[link]\nid = page\nname = A page\nurl = https://example.com/page\ncard = DSpico\nabout = A guide.\n"],
        "answers": [b"[update]\nversion = 1.4.0\ndate = 2026-12-23\nnotes = Something new\nnotes = More\n[file]\n"
                    b"edition = twl\nfile = DSMedic_TWL.nds\nsize = 800000\nsha1 = " + sha + b"\n",
                    b"[unlocked]\ntester = yes\nfeature = updates\nfeature = gamecard\n[message]\nid = 3\ntitle = Hello\n"
                    b"text = One line\\nand another\n",
                    b'{"ok":true,"id":"A1B2-C3D4","deleted":3}', b'{"ok":false,"error":"Too many reports today."}'],
        "http": [b"\1HTTP/1.1 200 OK\r\nContent-Length: 5\r\nDate: Wed, 23 Dec 2026 10:00:00 GMT\r\n\r\nhello",
                 b"\3HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\n5\r\nhello\r\n1a;x=y\r\nabcdefghijklmnopqrstuvwxyz"
                 b"\r\n0\r\n\r\n",
                 b"\2HTTP/1.0 404 Not Found\r\nConnection: close\r\n\r\nno", b"\0http://example.com:8080/a/b?c=d",
                 b"\7HTTP/1.1 100 Continue\r\n\r\nHTTP/1.1 200 OK\r\nContent-Length: 0\r\n\r\n",
                 b"\0Wed, 23 Dec 2026 10:00:00 GMT"],
        "seal": [bytes([how]) + b"8 random" + b"some text" * 5 for how in range(0, 12)],
        "private": [bytes([i, 9]) + b"Joined MyHomeWifi with 192.168.1.23, serial TWM12345678" for i in range(6)],
        "firmware": [firmware(t) for t in (0xFF, 0x20, 0x57, 0x43)],
        "programs": [program() + b"\x10\x01" + program(), program(b"HOMEBREW", 3) + b"\0\0" + bytes(600)],
        "packed": [b"\0" + struct.pack("<H", 360) + packed, b"\1\0\0" + bytes(tmd),
                   b"\1\0\0" + narc(b"version.bin", struct.pack("<HH", 1, 4) + "1.4.5U".encode("utf-16-le") + b"\0\0"),
                   b"\1\0\0" + bytes(256) + narc(b"version.bin", b"\1\0\4\0" + "1.4.5U".encode("utf-16-le")),
                   b"\2\x1e\0https://example.com/", b"\3\0\0" + sha + b"  nand.bin\n"],
    }


# The words of each format: chance alone would take too long to spell them.
WORDS = {
    "settings": "privacy= theme= language= unlocked= server= diagnostics= [SRLOADER] ROM_PATH AUTORUNGAME LAUNCH_TYPE "
                "PREVIOUS_USED_DEVICE = on off",
    "logs": "# DSMedic battery log v1,|DSi|DS Lite|# end|date,check,score,parts|nand=|(clock not set)".replace("|", "\0"),
    "help": "[fixes] [fix] section status contains title text = WARN FAIL any * | \\n updated",
    "tools": "[tools] [tool] [link] id name version file install size sha1 where console card kind nand fixes about note url "
             "= sd any dsi ds installer yes no https:// /_nds/ .. / |",
    "answers": '[update] [file] version date notes edition file size sha1 test = [unlocked] [message] tester feature id title '
               'text yes twl dspico flashcart "ok" "id" "error" "deleted" : { } \\u0041 \\n',
    "http": "HTTP/1.1 Content-Length: Transfer-Encoding: chunked Location: 200 204 304 100 http:// https:// : @ ? # "
            "\\x0d\\x0a \\x0d\\x0a\\x0d\\x0a",
    "private": "TWM12345678 00:1F:32:AA:BB:CC 192.168.1.23 MyHomeWifi (hidden) - : .",
}


def words_file(part, path):
    text = WORDS[part]
    lines = []
    for w in text.split("\0") if "\0" in text else text.split(" "):
        if not re.search(r"\\x[0-9a-f]{2}", w):
            w = w.replace("\\", "\\\\").replace('"', '\\"')
        lines.append('"%s"\n' % w)
    with open(path, "w") as f:
        f.writelines(lines)


# ---- running them ---------------------------------------------------------------------------------------------------

def run(part, start, args):
    folder = os.path.join(args.out, part)
    for sub in ("seeds", "found"):
        os.makedirs(os.path.join(folder, sub), exist_ok=True)
    for i, data in enumerate(start):
        with open(os.path.join(folder, "seeds", "%02d" % i), "wb") as f:
            f.write(data)
    cmd = [os.path.abspath(args.program), "-max_total_time=%d" % args.seconds, "-timeout=20", "-rss_limit_mb=3000",
           "-max_len=%d" % (8192 if part in ("firmware", "help", "programs") else 2048), "-print_final_stats=1",
           "-use_value_profile=1", "-artifact_prefix=" + os.path.join(folder, "")]
    if part in WORDS:
        words_file(part, os.path.join(folder, "words.txt"))
        cmd.append("-dict=" + os.path.join(folder, "words.txt"))
    cmd += [os.path.join(folder, "found"), os.path.join(folder, "seeds")]
    env = dict(os.environ, FUZZ=part, ASAN_OPTIONS="detect_leaks=1:allocator_may_return_null=1", DM_TESTIMG=args.images)
    r = subprocess.run(cmd, env=env, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, errors="replace")
    with open(os.path.join(folder, "log.txt"), "w") as f:
        f.write(r.stdout)
    number = re.search(r"stat::number_of_executed_units: (\d+)", r.stdout)
    cover = re.findall(r" cov: (\d+)", r.stdout)
    print("[%s] %-9s %9s inputs, %5s places in the code reached"
          % ("ok" if r.returncode == 0 else "FAIL", part, number.group(1) if number else "?", cover[-1] if cover else "?"))
    if r.returncode:
        told = [ln for ln in r.stdout.splitlines() if re.search(
            r"NOT TRUE|FAIL |runtime error|ERROR:|does not pass|Test unit written|SUMMARY|^\s+#\d+ .*(src|tests)/", ln)]
        print("\n".join("       " + ln[:200] for ln in told[:14]))
    sys.stdout.flush()
    return r.returncode == 0


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("program")
    ap.add_argument("out")
    ap.add_argument("parts", nargs="*")
    ap.add_argument("--seconds", type=int, default=30)
    ap.add_argument("--jobs", type=int, default=os.cpu_count() or 2)
    ap.add_argument("--images", default="build/testimg")
    args = ap.parse_args()
    start = seeds()
    args.images = os.path.abspath(args.images)
    parts = args.parts or list(start)
    for p in parts:
        if p not in start:
            sys.exit("no such part: %s (there are %s)" % (p, " ".join(start)))
    with ThreadPoolExecutor(args.jobs) as pool:
        good = list(pool.map(lambda p: run(p, start[p], args), parts))
    print("%d of %d parts found nothing wrong" % (sum(good), len(good)))
    sys.exit(0 if all(good) else 1)


if __name__ == "__main__":
    main()
