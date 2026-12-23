#!/usr/bin/env python3
"""Builds plaintext (already decrypted) DSi NAND images for the host tests.

Layout follows the real DSi eMMC: MBR with the standard partition table,
FAT16 system partition (twln) and FAT12 photo partition (twlp), system
files, and titles with valid TMDs (SHA-1 + size of every content).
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


def tmd(tid_high, tid_low, version, cid, content, unlaunch=None, safe=False):
    t = bytearray(0x208)
    struct.pack_into(">I", t, 0, 0x00010001)
    t[0x140:0x140 + 26] = b"Root-CA00000001-CP00000007"
    t[0x180] = 0
    struct.pack_into(">II", t, 0x18C, tid_high, tid_low)
    struct.pack_into(">HH", t, 0x1DC, version, 1)
    struct.pack_into(">IHHQ", t, 0x1E4, cid, 0, 1, len(content))
    t[0x1F4:0x208] = hashlib.sha1(content).digest()
    if safe:
        t[0x190] = 0x47
    if unlaunch:
        off, val = unlaunch
        t += bytes(off + 4 - len(t) + 64)
        struct.pack_into("<I", t, off, val)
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


def twlcfg(data, language, color):
    """The DSi's own settings file: SHA-1, a counter, and from 88h on what the System Menu gives a program."""
    c = bytearray(data)
    c[0x14:0x88] = bytes(0x6C) + bytes([1, 5, 0, 0]) + struct.pack("<I", 0x128)
    c[0x88:0x1B0] = bytes(0x128)
    struct.pack_into("<I", c, 0x88, 0x0100000F)
    c[0x8D], c[0x8E], c[0x8F] = 0x4E, language, 26  # country, language, year
    c[0xCC] = color
    c[0xCE], c[0xCF] = 4, 15  # birthday
    c[0xD0:0xDA] = "Medic".encode("utf-16-le")
    c[0x00:0x14] = hashlib.sha1(c[0x88:0x1B0]).digest()
    return bytes(c)


def build(name, unlaunch=False, damage=False):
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
    for d in ["/sys", "/sys/log", "/shared1", "/shared2", "/title", "/ticket", "/tmp", "/import"]:
        run("mmd", "-i", t0, "::" + d)
    tmp = os.path.join(OUT, "_nandtmp")

    def put(target, path, data):
        with open(tmp, "wb") as f:
            f.write(data)
        run("mcopy", "-i", target, tmp, "::" + path)

    hw = bytearray(rb(0x4000))
    hw[0x90] = 1
    hw[0x91:0x9D] = b"TW1234567890"
    struct.pack_into("<I", hw, 0xA0, 0x484E4145)
    put(t0, "/sys/HWINFO_S.dat", bytes(hw))
    put(t0, "/sys/HWINFO_N.dat", rb(0x4000))
    if not damage:
        put(t0, "/sys/TWLFontTable.dat", rb(120000))
    put(t0, "/sys/cert.sys", rb(0xF40))
    put(t0, "/sys/HWID.sgn", rb(0x100))
    put(t0, "/sys/dev.kp", b"")
    put(t0, "/sys/log/sysmenu.log", b"boot ok\r\nwarm boot\r\nERR 0x12 launcher\r\n")
    cfg = rb(0x4000)
    put(t0, "/shared1/TWLCFG0.dat", cfg if damage else twlcfg(cfg, 1, 11))
    put(t0, "/shared1/TWLCFG1.dat", b"\xff" * 0x4000 if damage else rb(0x4000))
    put(t0, "/shared2/0000", rb(5000))
    titles = [
        (0x00030017, 0x484E4145, 0x0700, 0x00000002, 300000),  # launcher
        (0x00030015, 0x484E4245, 0x0300, 0x00000004, 150000),  # settings
        (0x0003000F, 0x484E4341, 0x0100, 0x00000001, 90000),   # wifi fw
        (0x0003000F, 0x484E4C45, 0x0900, 0x00000009, 0),       # version data (1.4.5U)
        (0x00030005, 0x484E4545, 0x0200, 0x00000003, 70000),   # pictochat
        (0x00030004, 0x4B475545, 0x0000, 0x00000000, 400000),  # DSiWare
    ]
    cats = sorted({t[0] for t in titles})
    for c in cats:
        run("mmd", "-i", t0, f"::/title/{c:08x}")
    for th, tl, ver, cid, size in titles:
        base = f"/title/{th:08x}/{tl:08x}"
        run("mmd", "-i", t0, "::" + base)
        run("mmd", "-i", t0, "::" + base + "/content")
        run("mmd", "-i", t0, "::" + base + "/data")
        content = verdata("1.4.5U") if (th, tl) == (0x0003000F, 0x484E4C45) else rb(size)
        unl = (0xE439, 0x382E3176) if (unlaunch and th == 0x00030017) else None
        put(t0, base + "/content/title.tmd", tmd(th, tl, ver, cid, content, unl))
        if damage and th == 0x00030004:
            content = content[:1000] + b"\x00" + content[1001:]
        put(t0, base + f"/content/{cid:08x}.app", content)
    run("mmd", "-i", t1, "::/photo")
    run("mmd", "-i", t1, "::/photo/DCIM")
    run("mmd", "-i", t1, "::/photo/DCIM/100NIN02")
    for i in range(3):
        put(t1, f"/photo/DCIM/100NIN02/HNI_{i + 1:04d}.JPG", rb(20000))
    os.remove(tmp)


build("dsinand.img")
build("dsinand_unl.img", unlaunch=True, damage=True)
print("NAND images written")
