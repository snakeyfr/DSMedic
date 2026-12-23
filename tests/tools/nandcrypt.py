#!/usr/bin/env python3
"""Encrypts and decrypts copies of a DSi's NAND, for the emulator tests.

A DSi keeps its NAND encrypted (AES-CTR), with a key made from its console ID and a counter made from the ID of its
NAND chip. A backup made by DS Medic, GodMode9i or Unlaunch has both in a "no$gba footer" at the end. How it works is
described in GBATEK, "DSi SD/MMC Bootloader" and "DSi AES I/O Ports".

    nandcrypt.py encrypt PLAIN.img NAND.bin    with the IDs of a console that does not exist (MADE_UP)
    nandcrypt.py decrypt NAND.bin PLAIN.img    with the IDs in its footer

The tests only need the made-up console. Never publish a copy of a real console's NAND: it has the console's keys and
its owner's data in it.
"""
import array
import hashlib
import subprocess
import sys

FOOTER = b"DSi eMMC CID/CPU"
# A console that does not exist: the ID of its NAND chip (made March 2009, number 11223344, Samsung "M00FPA") and its own
MADE_UP = (bytes.fromhex("3c44332211034d303046504100001500"), 0x08A1234567890123)


def key_and_counter(cid, console):
    lo, hi = console & 0xFFFFFFFF, console >> 32
    x = lo | (lo ^ 0x24EE6906) << 32 | (hi ^ 0xE65B601D) << 64 | hi << 96
    y = 0xE1A00005202DDD1DBD4DC4D30AB9DC76
    k = ((x ^ y) + 0xFFFEFB4E295902582A680F5F1A4F3E79) & (1 << 128) - 1
    k = (k << 42 | k >> 86) & (1 << 128) - 1  # the DSi's "key scrambler"
    return k, int.from_bytes(hashlib.sha1(cid).digest()[:16], "little")


def keystream(ids, size):
    """What the NAND's contents are XORed with, both to encrypt and to decrypt them."""
    key, ctr = key_and_counter(*ids)
    p = subprocess.run(["openssl", "enc", "-aes-128-ctr", "-nosalt", "-nopad", "-K", "%032x" % key, "-iv", "%032x" % ctr],
                       input=bytes(size), stdout=subprocess.PIPE, check=True)
    # the DSi's AES engine works on blocks of 16 bytes with the last byte first
    a = array.array("Q", p.stdout)
    a.byteswap()
    b = array.array("Q", bytes(size))
    b[0::2], b[1::2] = a[1::2], a[0::2]
    return b.tobytes()


def xor(a, b):
    return (int.from_bytes(a, "little") ^ int.from_bytes(b, "little")).to_bytes(len(a), "little")


def footer(ids):
    return FOOTER + ids[0] + ids[1].to_bytes(8, "little") + bytes(24)


def ids_of(data):
    f = data[-64:]
    if f[:16] != FOOTER:
        raise SystemExit("no footer with the console's IDs at the end of this NAND copy")
    return bytes(f[16:32]), int.from_bytes(f[32:40], "little")


def encrypt(plain, ids=MADE_UP):
    return xor(plain, keystream(ids, len(plain))) + footer(ids)


def decrypt(nand):
    return xor(nand[:-64], keystream(ids_of(nand), len(nand) - 64))


def main():
    if len(sys.argv) != 4 or sys.argv[1] not in ("encrypt", "decrypt"):
        raise SystemExit(__doc__)
    data = open(sys.argv[2], "rb").read()
    with open(sys.argv[3], "wb") as f:
        f.write(encrypt(data) if sys.argv[1] == "encrypt" else decrypt(data))


if __name__ == "__main__":
    main()
