#!/usr/bin/env python3
"""Builds the disk images used by the host unit tests.

Every image is created with the stock Linux tools (mkfs.fat + mtools), so
the DS Medic FAT reader is tested against an independent implementation.
A manifest (path, size, CRC32) is written next to each image.
"""
import os
import random
import struct
import subprocess
import sys
import zlib

OUT = sys.argv[1] if len(sys.argv) > 1 else "build/testimg"
os.makedirs(OUT, exist_ok=True)
ENV = dict(os.environ, MTOOLS_SKIP_CHECK="1", MTOOLS_NO_VFAT="0")


def run(*args):
    subprocess.run(args, check=True, env=ENV, stdout=subprocess.DEVNULL, stderr=subprocess.PIPE)


def blank(path, size):
    with open(path, "wb") as f:
        f.truncate(size)


def write_mbr(path, parts):
    """parts: list of (type, lba, sectors)"""
    mbr = bytearray(512)
    for i, (ptype, lba, count) in enumerate(parts):
        e = 0x1BE + i * 16
        mbr[e] = 0x00
        mbr[e + 1:e + 4] = b"\xfe\xff\xff"
        mbr[e + 4] = ptype
        mbr[e + 5:e + 8] = b"\xfe\xff\xff"
        struct.pack_into("<II", mbr, e + 8, lba, count)
    struct.pack_into("<I", mbr, 0x1B8, 0x44534D45)
    mbr[510] = 0x55
    mbr[511] = 0xAA
    with open(path, "r+b") as f:
        f.write(mbr)


def payload(rng, size):
    return bytes(rng.getrandbits(8) for _ in range(size))


def populate(img, offset, files, dirs, manifest):
    target = f"{img}@@{offset * 512}" if offset else img
    for d in dirs:
        run("mmd", "-i", target, "::" + d)
        manifest.append(f"D {d}")
    tmp = os.path.join(OUT, "_tmpfile")
    for path, data in files:
        with open(tmp, "wb") as f:
            f.write(data)
        run("mcopy", "-i", target, tmp, "::" + path)
        manifest.append(f"F {path} {len(data)} {zlib.crc32(data) & 0xffffffff:08x}")
    os.remove(tmp)


def nds_header(title, gamecode, unitcode=0x00):
    """Minimal NDS ROM header with valid logo and header CRCs."""
    h = bytearray(0x200)
    h[0:12] = title.encode()[:12].ljust(12, b"\0")
    h[12:16] = gamecode.encode()[:4]
    h[16:18] = b"00"
    h[0x12] = unitcode
    struct.pack_into("<IIII", h, 0x20, 0x200, 0x02000000, 0x02000000, 0x100)
    struct.pack_into("<IIII", h, 0x30, 0x300, 0x02380000, 0x02380000, 0x100)
    struct.pack_into("<I", h, 0x80, 0x400)
    struct.pack_into("<H", h, 0x15C, 0xCF56)  # logo CRC as stored by retail carts
    struct.pack_into("<H", h, 0x15E, crc16(h[:0x15E]))
    return bytes(h) + bytes(0x200)


def crc16(data, crc=0xFFFF):
    for b in data:
        crc ^= b
        for _ in range(8):
            crc = (crc >> 1) ^ 0xA001 if crc & 1 else crc >> 1
    return crc


def main():
    rng = random.Random(1234)

    # 1) FAT12 "superfloppy" (no partition table)
    img = os.path.join(OUT, "fat12.img")
    blank(img, 2 * 1024 * 1024)
    run("mkfs.fat", "-F", "12", "-n", "DSMTEST12", "-i", "12AB34CD", img)
    man = []
    populate(img, 0, [
        ("/HELLO.TXT", b"Hello FAT12\n"),
        ("/DIR1/SUB/Long File Name Example.txt", payload(rng, 5000)),
        ("/DIR1/EMPTY.BIN", b""),
        ("/odd.dat", payload(rng, 4097)),
    ], ["/DIR1", "/DIR1/SUB"], man)
    open(img + ".manifest", "w").write("\n".join(man) + "\n")

    # 2) FAT16 inside an MBR partition at sector 2048
    img = os.path.join(OUT, "fat16.img")
    size = 64 * 1024 * 1024
    blank(img, size)
    nsec = size // 512 - 2048
    write_mbr(img, [(0x06, 2048, nsec)])
    run("mkfs.fat", "-F", "16", "-s", "4", "-n", "DSMTEST16", "-i", "16161616", "--offset=2048", img, str(nsec // 2))
    man = []
    files = [("/README.TXT", b"FAT16 test volume\n")]
    for i in range(80): # more than Card Space has room for
        files.append((f"/many/file number {i:03d}.bin", payload(rng, rng.randint(0, 9000))))
    files.append(("/big/chunky file.dat", payload(rng, 300000)))
    files.append(("/a/b/c/d/e/deep.txt", b"deep\n" * 100))
    populate(img, 2048, files, ["/many", "/big", "/a", "/a/b", "/a/b/c", "/a/b/c/d", "/a/b/c/d/e"], man)
    open(img + ".manifest", "w").write("\n".join(man) + "\n")

    # 3) FAT32, 32 KB clusters, 4 MB aligned partition: looks like a
    #    well-prepared SD card for TWiLight Menu++ and a DSpico.
    img = os.path.join(OUT, "fat32.img")
    size = 2200 * 1024 * 1024
    blank(img, size)
    nsec = size // 512 - 8192
    write_mbr(img, [(0x0C, 8192, nsec)])
    run("mkfs.fat", "-F", "32", "-s", "64", "-n", "DSMTEST32", "-i", "32323232", "--offset=8192", img, str(nsec // 2))
    man = []
    files = [
        ("/BOOT.NDS", nds_header("UNLAUNCH", "####") + payload(rng, 20000)),
        ("/_nds/TWiLightMenu/settings.ini", b"[SRLOADER]\nTHEME = 0\n"),
        ("/_nds/TWiLightMenu/main.srldr", nds_header("TWLMENUPP", "SRLA", 0x02) + payload(rng, 50000)),
        ("/_nds/nds-bootstrap-release.nds", nds_header("NDSBOOTSTRAP", "####", 0x02) + payload(rng, 90000)),
        ("/_nds/nds-bootstrap-nightly.nds", nds_header("NDSBOOTSTRAP", "####", 0x02) + payload(rng, 90000)),
        ("/_picoboot.nds", nds_header("PICOLAUNCHER", "####", 0x02) + payload(rng, 70000)),
        ("/_pico/picoLoader7.bin", payload(rng, 30000)),
        ("/_pico/picoLoader9.bin", payload(rng, 60000)),
        ("/_pico/aplist.bin", payload(rng, 1200)),
        ("/_pico/savelist.bin", payload(rng, 900)),
        ("/_pico/patchlist.bin", payload(rng, 800)),
        ("/roms/nds/Homebrew Game.nds", nds_header("HOMEBREW", "####") + payload(rng, 120000)),
    ]
    populate(img, 8192, files, ["/_nds", "/_nds/TWiLightMenu", "/_pico", "/roms", "/roms/nds", "/DSMedic"], man)
    open(img + ".manifest", "w").write("\n".join(man) + "\n")

    # 3b) FAT32 with too few clusters (FatFs would call it FAT16)
    img = os.path.join(OUT, "fat32_small.img")
    size = 64 * 1024 * 1024
    blank(img, size)
    nsec = size // 512 - 2048
    write_mbr(img, [(0x0B, 2048, nsec)])
    run("mkfs.fat", "-F", "32", "-s", "64", "-n", "SMALL32", "--offset=2048", img, str(nsec // 2))

    # 4) exFAT-looking boot sector (we only need the signature)
    img = os.path.join(OUT, "exfat.img")
    blank(img, 8 * 1024 * 1024)
    write_mbr(img, [(0x07, 2048, 8192)])
    with open(img, "r+b") as f:
        f.seek(2048 * 512)
        vbr = bytearray(512)
        vbr[0:3] = b"\xEB\x76\x90"
        vbr[3:11] = b"EXFAT   "
        vbr[510:512] = b"\x55\xAA"
        f.write(vbr)
    print("images written to", OUT)


if __name__ == "__main__":
    main()
