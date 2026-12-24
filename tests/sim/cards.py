"""Simulator tests: what is on the made-up memory cards. A card with TWiLight Menu++, one for the DSpico, one for an R4,
and each of them with something broken.

SPDX-License-Identifier: MIT
"""
import os
import struct


def crc16(data, crc=0xFFFF):
    for b in data:
        crc ^= b
        for _ in range(8):
            crc = (crc >> 1) ^ 0xA001 if crc & 1 else crc >> 1
    return crc


def nds_image(title, gamecode, unitcode=0x00, size=0x8000, name=""):
    """A small .nds file with a valid header (logo CRC, header CRC), and with name with a banner that has this title."""
    h = bytearray(0x200)
    h[0:12] = title.encode()[:12].ljust(12, b"\0")
    h[12:16] = gamecode.encode()[:4]
    h[16:18] = b"01"
    h[0x12] = unitcode
    struct.pack_into("<IIII", h, 0x20, 0x4000, 0x02000000, 0x02000000, 0x2000)
    struct.pack_into("<IIII", h, 0x30, 0x6000, 0x02380000, 0x02380000, 0x1000)
    if name:
        struct.pack_into("<I", h, 0x68, 0x7000)
    struct.pack_into("<I", h, 0x80, size)
    struct.pack_into("<H", h, 0x15C, 0xCF56)
    struct.pack_into("<H", h, 0x15E, crc16(h[:0x15E]))
    body = bytearray((i * 7 + 3) & 0xFF for i in range(size - 0x200))
    if name:
        banner = b"\1\0" + bytes(0x23E) + 6 * name.encode("utf-16-le").ljust(0x100, b"\0")
        body[0x7000 - 0x200:0x7000 - 0x200 + len(banner)] = banner
    return bytes(h + body)


def put(root, rel, data):
    p = os.path.join(root, rel)
    os.makedirs(os.path.dirname(p), exist_ok=True)
    with open(p, "wb") as f:
        f.write(data)


def sparse(root, rel, size):
    p = os.path.join(root, rel)
    with open(p, "wb") as f:
        f.truncate(size)


def card_twl(root):
    """A complete TWiLight Menu++ SD card with a NAND backup."""
    put(root, "_nds/TWiLightMenu/main.srldr", nds_image("TWLMENUPP", "SRLA", 0x02))
    put(root, "_nds/TWiLightMenu/settings.ini", b"[SRLOADER]\nTHEME = 0\n")
    put(root, "_nds/nds-bootstrap-release.nds", nds_image("NDSBOOTSTRAP", "NDSB", 0x02))
    put(root, "_nds/nds-bootstrap-nightly.nds", nds_image("NDSBOOTSTRAP", "NDSB", 0x02))
    put(root, "BOOT.NDS", nds_image("TWLMENUPP", "SRLA", 0x02))
    put(root, "roms/nds/Homebrew.nds", nds_image("HOMEBREW", "HBRW"))
    sparse(root, "nand.bin", 0xF000000)  # NAND backup (sparse: no real disk use)


def card_twl_bare(root):
    """An SD card without TWiLight Menu++ (DS Medic launched from Unlaunch)."""
    put(root, "BOOT.NDS", nds_image("SOMETHING", "XXXX"))


def card_twl_damaged(root):
    """TWiLight installed, but main.srldr has a broken header and no bootstrap."""
    put(root, "_nds/TWiLightMenu/main.srldr", b"\x00" * 0x100 + bytes(range(256)) * 4)
    put(root, "_nds/TWiLightMenu/settings.ini", b"[SRLOADER]\n")


def card_pico(root):
    """A DSpico micro-SD card with Pico Launcher and Pico Loader."""
    put(root, "_picoboot.nds", nds_image("PICOLAUNCHER", "PICO", 0x00, 0x10000, "Pico Launcher\nLNH team"))
    put(root, "_pico/picoLoader7.bin", bytes(range(256)) * 32)
    put(root, "_pico/picoLoader9.bin", bytes(range(256)) * 256)
    put(root, "_pico/aplist.bin", b"APLS" + bytes(124))
    put(root, "_pico/savelist.bin", b"SAVE" + bytes(252))
    put(root, "_pico/patchlist.bin", b"PTCH" + bytes(60))
    put(root, "_pico/biosnds7.rom", bytes(0x4000))
    put(root, "_pico/settings.json", b'{"theme":"default"}\n')
    put(root, "_pico/themes/default/theme.json", b"{}\n")
    put(root, "Games/Homebrew.nds", nds_image("HOMEBREW", "HBRW"))


def card_pico_broken(root):
    """Pico Launcher with a corrupt header and a missing Pico Loader ARM9 binary."""
    put(root, "_picoboot.nds", b"\xff" * 0x400)
    put(root, "_pico/picoLoader7.bin", bytes(range(256)) * 32)


def card_akmenu(root):
    """A DSpico that starts another menu, without Pico Loader."""
    put(root, "_picoboot.nds", nds_image("AKMENU", "NEXT", 0x03, name="AKMenu-Next\ngithub.com/coderkei"))


def card_empty(root):
    pass


def card_r4(root):
    """An original R4 card: the R4 kernel's boot file and system folder, and a game folder."""
    put(root, "_DS_MENU.DAT", bytes(range(256)) * 64)
    put(root, "_system_/_sys_data/r4_icon.bmp", b"BM" + bytes(62))
    put(root, "Games/Homebrew.nds", nds_image("HOMEBREW", "HBRW"))


R4_DLDI = ["--dldi", "R4(DS) - Revolution for DS (v3)", "R4TF", "0x23"]


def battery_log(kind):
    """The log of a Battery Test on a DSi with medium brightness. Nintendo says 6 to 9 hours for a new battery. "healthy"
    is low after 5 h 45 min and off after 7 hours, "worn" after 1 h 50 min and 2 h 10 min."""
    out = ["# DSMedic battery log v1,DSi,3,1"]
    if kind == "healthy":
        levels = [(0, 15), (3600, 15), (7200, 11), (10800, 11), (14400, 7), (18000, 7), (20700, 3), (25200, 1)]
    else:
        levels = [(0, 15), (1800, 11), (3600, 7), (5400, 7), (6600, 3), (7800, 1)]
    for t, lvl in levels:
        out.append(f"{t},{lvl},0")
    return "\n".join(out) + "\n"


def seed_card(root, seed):
    for rel, kind in (seed or {}).items():
        put(root, rel, battery_log(kind).encode())


DSPICO_DLDI = ["--dldi", "DSpico", "PICO", "0x23"]
