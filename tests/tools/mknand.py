#!/usr/bin/env python3
"""Builds plaintext (already decrypted) DSi NAND images for the host tests.

Layout follows the real DSi eMMC: MBR with the standard partition table,
FAT16 system partition (twln) and FAT12 photo partition (twlp), system
files with the layouts and checksums of the real ones, and titles with valid
TMDs (SHA-1 + size of every content). What is in them is made up.
"""
import hashlib
import os
import random
import struct
import subprocess
import sys

OUT = sys.argv[1] if len(sys.argv) > 1 else "build/testimg"
os.makedirs(OUT, exist_ok=True)
ENV = dict(os.environ, MTOOLS_SKIP_CHECK="1")
SIZE = 0xF000000
P0, P0N = 0x877, 0x66F89
P1, P1N = 0x6784D, 0x105B3
P2, P2N = 0x77E5D, 0x1A3


def run(*a):
    subprocess.run(a, check=True, env=ENV, stdout=subprocess.DEVNULL, stderr=subprocess.PIPE)


def mbr():
    m = bytearray(512)
    for i, (t, lba, n) in enumerate([(6, P0, P0N), (6, P1, P1N), (1, P2, P2N)]):
        e = 0x1BE + i * 16
        m[e + 1:e + 4] = b"\x03\x18\x04" if i == 0 else b"\x00\x00\x00"
        m[e + 4] = t
        struct.pack_into("<II", m, e + 8, lba, n)
    m[510:512] = b"\x55\xAA"
    return bytes(m)


def crc16(data):
    c = 0xFFFF
    for x in data:
        c ^= x
        for _ in range(8):
            c = (c >> 1) ^ (0xA001 if c & 1 else 0)
    return c


def unlaunch(checksum, size):
    """A made-up file of Unlaunch's size: only the program's name and the header's checksum are the real ones."""
    h = bytearray(0x15E)
    h[:12] = b"UNLAUNCH.DSI"
    # the last two bytes make the checksum come out right
    before = crc16(h[:0x15C])
    for a in range(0x10000):
        c = before
        for x in (a & 0xFF, a >> 8):
            c ^= x
            for _ in range(8):
                c = (c >> 1) ^ (0xA001 if c & 1 else 0)
        if c == checksum:
            return bytes(h[:0x15C]) + struct.pack("<HH", a, checksum) + bytes(size - 0x160)
    raise ValueError(checksum)


UNLAUNCH_18 = 0x5065, 163320
UNLAUNCH_20 = 0x299E, 196088


def tmd(tid_high, tid_low, version, cid, content, marked=False, signed=True):
    t = bytearray(0x208)
    if signed:
        struct.pack_into(">I", t, 0, 0x00010001)
        t[0x140:0x140 + 26] = b"Root-CA00000001-CP00000007"
    t[0x180] = 0
    struct.pack_into(">II", t, 0x18C, tid_high, tid_low)
    struct.pack_into(">HH", t, 0x1DC, version, 1)
    struct.pack_into(">IHHQ", t, 0x1E4, cid, 0, 1, len(content))
    t[0x1F4:0x208] = hashlib.sha1(content).digest()
    if marked:  # what the newer Unlaunch installer changes: G instead of H
        t[0x190] = 0x47
    return bytes(t)


def verdata(ver):
    """Version Data content: 80h-byte signature + NARC with version.bin."""
    files = [(b"eula_url.bin", b"https://cfh.t.app.nintendowifi.net/eula/\0"),
             (b"nup_host.bin", b"nus.t.shop.nintendowifi.net:443\0"),
             (b"time_stamp.bin", b"00281108"),
             (b"version.bin", struct.pack("<HH", 1, 4) + ver.encode("utf-16-le").ljust(0x1C, b"\0"))]
    fat, data = b"", b""
    for _, d in files:
        fat += struct.pack("<II", len(data), len(data) + len(d))
        data += d + b"\0" * (-len(d) % 4)
    btaf = b"BTAF" + struct.pack("<IHH", 12 + len(fat), len(files), 0) + fat
    names = b"".join(bytes([len(n)]) + n for n, _ in files) + b"\0"
    tab = struct.pack("<IHH", 8, 0, 1) + names
    tab += b"\0" * (-len(tab) % 4)
    btnf = b"BTNF" + struct.pack("<I", 8 + len(tab)) + tab
    gmif = b"GMIF" + struct.pack("<I", 8 + len(data)) + data
    body = btaf + btnf + gmif
    narc = b"NARC" + struct.pack("<HHIHH", 0xFFFE, 0x0100, 16 + len(body), 16, 3) + body
    out = bytes(0x80) + narc
    return out + bytes(0x1B50 - len(out)) if len(out) < 0x1B50 else out


def with_sha1(f, start, size):
    """Puts the SHA-1 of a part of the file at its start."""
    f[0x00:0x14] = hashlib.sha1(f[start:start + size]).digest()
    return bytes(f)


def hwinfo_s(data):
    """HWINFO_S.dat: signature (made up), then languages, region (USA), serial number and the launcher's title."""
    f = bytearray(data[:0x80] + b"\xFF" * (0x4000 - 0x80))
    struct.pack_into("<IIII", f, 0x80, 1, 0x1C, 0x26, 0)
    f[0x90] = 1
    f[0x91:0x9D] = b"TW1234567890"
    f[0x9D:0xA0] = b"\0\0\x3C"
    struct.pack_into("<I", f, 0xA0, 0x484E4145)
    return bytes(f)


def hwinfo_n(data):
    """HWINFO_N.dat: SHA-1, then 14h bytes of IDs."""
    f = bytearray(bytes(0x80) + struct.pack("<II", 1, 0x14) + data[:0x14] + b"\xFF" * (0x4000 - 0x9C))
    return with_sha1(f, 0x88, 0x14)


def font_table(rb):
    """TWLFontTable.dat: signature (made up), a list of three fonts with its SHA-1, the fonts with theirs."""
    entries, fonts, at = b"", b"", 0x160
    for name, size in ((b"TBF1_l.NFTR", 60000), (b"TBF1_m.NFTR", 40000), (b"TBF1_s.NFTR", 20000)):
        font = rb(size)
        entries += name.ljust(0x20, b"\0") + struct.pack("<III", size, at, size * 2) + hashlib.sha1(font).digest()
        fonts += font
        at += size
    return rb(0x80) + bytes([0, 0x31, 7, 8, 3]) + bytes(7) + hashlib.sha1(entries).digest() + entries + fonts


def cert_sys(rb):
    """cert.sys: who signed whose key, in the order of a real one, with made-up keys."""
    def cert(kind, issuer, key):
        sig = 0x200 if kind == 0x00010000 else 0x100
        body = 0x100 + 4 + 0x34 if key[:2] != b"MS" else 0x3C + 0x3C
        c = struct.pack(">I", kind) + rb(sig) + bytes(0x3C) + issuer.ljust(0x40, b"\0")
        c += struct.pack(">I", 2 if key[:2] == b"MS" else 1) + key.ljust(0x40, b"\0") + rb(4)
        c += rb(0x3C) + bytes(0x3C) if key[:2] == b"MS" else rb(0x100) + struct.pack(">I", 0x00010001) + bytes(0x34)
        assert len(c) == 4 + sig + 0x3C + 0x40 + 4 + 0x40 + 4 + body
        return c
    ca = b"Root-CA00000001"
    return (cert(0x00010001, ca, b"XS00000006") + cert(0x00010000, b"Root", b"CA00000001") +
            cert(0x00010001, ca, b"CP00000007") + cert(0x00010001, ca, b"MS00000008") +
            cert(0x00010001, ca, b"XS00000003"))


def twlcfg(data, language, color, counter=5):
    """The DSi's own settings file: SHA-1, a counter, and from 88h on what the System Menu gives a program."""
    c = bytearray(data)
    c[0x14:0x88] = bytes(0x6C) + bytes([1, counter, 0, 0]) + struct.pack("<I", 0x128)
    c[0x88:0x1B0] = bytes(0x128)
    struct.pack_into("<I", c, 0x88, 0x0100000F)
    c[0x8D], c[0x8E], c[0x8F] = 0x4E, language, 26  # country, language, year
    c[0xCC] = color
    c[0xCE], c[0xCF] = 4, 15  # birthday
    c[0xD0:0xDA] = "Medic".encode("utf-16-le")
    return with_sha1(c, 0x88, 0x128)


# The tests in the factory: made up, in the format of the real ones. The last
# test went wrong at first, and the console came back once more in 2010.
PRODUCT_LOG = b"""\
0,BOARD,START,1.4,09/02/11,08:15,000000,TWL Ver.2.0,
0,BOARD,OK,1.4,09/02/11,08:16,000000,TWL Ver.2.0,
0,FINAL,START,1.5,09/02/13,10:30,000000,TWL Ver.2.0,
0,FINAL,77-02-99,1.5,09/02/13,10:33,000000,TWL Ver.2.0,
1,FINAL,START,1.5,09/02/13,10:40,000000,TWL Ver.2.0,
1,FINAL,OK,1.5,09/02/13,10:42,000000,TWL Ver.2.0,
2,FINAL,OK,1.8,10/06/02,14:05,000000,TWL Ver.2.0,
"""


def build(name, jailbreak=None, damage=False):
    """jailbreak: how Unlaunch is installed: "old" = appended to the System Menu's title.tmd, "new" = in the backup
    launcher's folder, with a homebrew title beside it."""
    rng = random.Random(42)
    rb = lambda n: bytes(rng.getrandbits(8) for _ in range(n))
    img = os.path.join(OUT, name)
    with open(img, "wb") as f:
        f.truncate(SIZE)
        f.write(mbr())
    run("mkfs.fat", "-F", "16", "-s", "32", "-n", "", "--offset=%d" % P0, img, str(P0N // 2))
    run("mkfs.fat", "-F", "12", "-s", "32", "--offset=%d" % P1, img, str(P1N // 2))
    t0 = f"{img}@@{P0 * 512}"
    t1 = f"{img}@@{P1 * 512}"
    for d in ["/sys", "/sys/log", "/shared1", "/shared2", "/title", "/ticket", "/tmp", "/import", "/progress"]:
        run("mmd", "-i", t0, "::" + d)
    tmp = os.path.join(OUT, "_nandtmp")

    def put(target, path, data):
        with open(tmp, "wb") as f:
            f.write(data)
        run("mcopy", "-i", target, tmp, "::" + path)

    put(t0, "/sys/HWINFO_S.dat", hwinfo_s(rb(0x80)))
    put(t0, "/sys/HWINFO_N.dat", hwinfo_n(rb(0x14)))
    if not damage:
        put(t0, "/sys/TWLFontTable.dat", font_table(rb))
    put(t0, "/sys/cert.sys", cert_sys(rb))
    put(t0, "/sys/HWID.sgn", rb(0x100))
    put(t0, "/sys/dev.kp", b"")
    put(t0, "/sys/log/sysmenu.log", b"boot ok\r\nwarm boot\r\nERR 0x12 launcher\r\n")
    put(t0, "/sys/log/product.log", PRODUCT_LOG)
    unused = b"\xff" * 0x4000  # what a real one is filled up with
    put(t0, "/shared1/TWLCFG0.dat", twlcfg(unused, 1, 11))
    put(t0, "/shared1/TWLCFG1.dat", bytes(0x4000) if damage else twlcfg(unused, 1, 11, 4))
    put(t0, "/shared2/0000", rb(5000))
    titles = [
        (0x00030017, 0x484E4145, 0x0700, 0x00000002, 300000),  # System Menu (launcher)
        (0x00030015, 0x484E4245, 0x0300, 0x00000004, 150000),  # System Settings
        (0x00030015, 0x484E4645, 0x0600, 0x00000006, 80000),   # DSi Shop
        (0x0003000F, 0x484E4341, 0x0100, 0x00000001, 90000),   # Wi-Fi firmware
        (0x0003000F, 0x484E4841, 0x0100, 0x00000001, 60000),   # cartridge whitelist
        (0x0003000F, 0x484E4C45, 0x0900, 0x00000009, 0),       # version data (1.4.5U)
        (0x00030005, 0x484E4441, 0x0100, 0x00000001, 60000),   # DS Download Play
        (0x00030005, 0x484E4541, 0x0000, 0x00000000, 70000),   # PictoChat
        (0x00030005, 0x484E4945, 0x0300, 0x00000003, 90000),   # DSi Camera
        (0x00030005, 0x484E4A45, 0x0200, 0x00000003, 50000),   # Nintendo Zone
        (0x00030005, 0x484E4B45, 0x0100, 0x00000002, 60000),   # DSi Sound
        (0x00030004, 0x4B475545, 0x0000, 0x00000000, 400000),  # DSiWare
    ]
    cats = sorted({t[0] for t in titles})
    for c in cats:
        run("mmd", "-i", t0, f"::/title/{c:08x}")
        run("mmd", "-i", t0, f"::/ticket/{c:08x}")
    for th, tl, ver, cid, size in titles:
        base = f"/title/{th:08x}/{tl:08x}"
        run("mmd", "-i", t0, "::" + base)
        run("mmd", "-i", t0, "::" + base + "/content")
        run("mmd", "-i", t0, "::" + base + "/data")
        content = verdata("1.4.5U") if (th, tl) == (0x0003000F, 0x484E4C45) else rb(size)
        menu = th == 0x00030017
        file = tmd(th, tl, ver, cid, content, marked=menu and jailbreak == "new")
        if menu and jailbreak == "old":
            file += unlaunch(*UNLAUNCH_18)
        put(t0, base + "/content/title.tmd", file)
        if menu and jailbreak == "old":
            run("mattrib", "+r", "-i", t0, "::" + base + "/content/title.tmd")
        if damage and th == 0x00030004:
            content = content[:1000] + b"\x00" + content[1001:]
        put(t0, base + f"/content/{cid:08x}.app", content)
        put(t0, f"/ticket/{th:08x}/{tl:08x}.tik", rb(0x2C4))
    if jailbreak == "new":
        base = "/title/00030017/484e4141"
        for d in ("", "/content"):
            run("mmd", "-i", t0, "::" + base + d)
        put(t0, base + "/content/title.tmd", bytes(0x208) + unlaunch(*UNLAUNCH_20))
        run("mattrib", "+r", "-i", t0, "::" + base + "/content/title.tmd")
        # as NAND Title Manager installs it: no signature, no ticket
        base, content = "/title/00030004/4d454443", rb(70000)
        for d in ("", "/content", "/data"):
            run("mmd", "-i", t0, "::" + base + d)
        put(t0, base + "/content/title.tmd", tmd(0x00030004, 0x4D454443, 0, 0, content, signed=False))
        put(t0, base + "/content/00000000.app", content)
    run("mmd", "-i", t1, "::/photo")
    run("mmd", "-i", t1, "::/photo/DCIM")
    run("mmd", "-i", t1, "::/photo/DCIM/100NIN02")
    for i in range(3):
        put(t1, f"/photo/DCIM/100NIN02/HNI_{i + 1:04d}.JPG", rb(20000))
    os.remove(tmp)


build("dsinand.img")
build("dsinand_unl.img", jailbreak="old", damage=True)
build("dsinand_new.img", jailbreak="new")
print("NAND images written")
