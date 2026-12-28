"""The tools that only read the NAND: Check a NAND backup and Save your photos.

SPDX-License-Identifier: MIT
"""
import os

from cards import card_twl, put
from harness import check, scenario
from images import PHOTO_PART, nand_backup, nand_image, photo_fs, photo_sector
from steps import card_bytes, repair_from_menu


def many_backups(ctx):
    """One backup for each thing that the check can find."""
    os.remove(os.path.join(ctx["card"], "nand.bin"))
    nand_backup(ctx, "a_good.bin")
    nand_backup(ctx, "b_nand_cut.bin", lambda f: f.truncate(100 << 20))

    def boot_loader(f):
        f.seek(0x1000)
        f.write(b"\0" * 512)

    nand_backup(ctx, "c_boot_nand.bin", boot_loader)

    def zeros(f):
        for i in range(240):
            f.seek(i << 20)
            f.write(b"\0" * (1 << 20))

    nand_backup(ctx, "d_zeros.bin", zeros)


@scenario("twl_nand_backup_check", "twl", "dsi", card_twl, prep=many_backups,
          desc="Repair Mode > More repair tools > Check a NAND backup: a good one, one that is cut off, one with a damaged "
               "boot loader and one that is no backup of this console. It only reads")
def _(s):
    repair_from_menu(s.boot())
    for i, name in enumerate(["good", "boot", "zeros", "cut"]):  # the cut one is listed last: not the right size
        s.repair_tool("check").until("Which backup?")
        for _ in range(i):
            s.press("DOWN")
        s.shot(f"which_{name}").press("A")
        s.until("msg Good backup" if name == "good" else "msg Not a good backup", 200000).shot(name).press("A")
        s.repair_tools_leave()
    s.until("repair list").press("B")
    return s.exit()


@check
def _(c):
    c.exit_ok()
    c.shot_text("good", r"/a_good\.bin\s+It is an exact copy of this console's NAND as it is now")
    c.shot_text("boot", r"/c_boot_nand\.bin\s+It is damaged\. Its boot loader is not the one on this console")
    c.shot_text("zeros", r"/d_zeros\.bin\s+It is not from this console, or not a NAND backup")
    c.shot_text("cut", r"/b_nand_cut\.bin\s+It is not complete: it has 100\.0 MB of 240\.0 MB")
    c.card_text("DSMedic/repair_log.txt", r"PASS  NAND backup a_good\.bin checked", count=1)
    c.card_text("DSMedic/repair_log.txt", r"WARN  NAND backup \w+\.bin checked", count=3)
    for n in ["good", "boot", "zeros", "cut"]:
        c.screen(n)


def photos_on_card(ctx):
    put(ctx["card"], "DSMedic/Photos/100NIN02/HNI_0001.JPG", b"another photo with this name")


def photo_tool(s):
    return repair_from_menu(s.boot()).repair_tool("photos", "tools")


@scenario("twl_photos_save", "twl", "dsi", card_twl, prep=photos_on_card,
          desc="More repair tools > Save your photos: the photos of the internal memory are copied to the card and checked; "
               "a file with the same name is kept. Done once more, nothing has to be copied")
def _(s):
    photo_tool(s).until("ask Save your photos").shot("ask").press("A")
    s.until("msg Photos saved", 60000).shot("saved").press("A").until("More repair tools").press("A")
    s.until("ask Save your photos").press("A").until("msg Photos saved", 60000).shot("again").press("A")
    s.repair_tools_leave().until("repair list").press("B")
    return s.exit()


@check
def _(c):
    c.exit_ok()
    photo = photo_fs(nand_image("dsinand.img"))[2]
    want = {"HNI_0001.JPG": b"another photo with this name", "HNI_0001_2.JPG": photo("HNI_0001.JPG")[1],
            "HNI_0002.JPG": photo("HNI_0002.JPG")[1], "HNI_0003.JPG": photo("HNI_0003.JPG")[1]}
    d = os.path.join(c.r.card, "DSMedic", "Photos", "100NIN02")
    c.ok(sorted(os.listdir(d)) == sorted(want), f"the right files: {sorted(os.listdir(d))}")
    for name, blob in want.items():
        c.ok(len(blob) in (28, 20000) and card_bytes(c, "DSMedic/Photos/100NIN02/" + name) == blob, f"{name} has the right bytes")
    c.shot_text("ask", r"There are 3 photos \(58\.5 KB\) in the DSi's internal memory")
    c.shot_text("saved", r"3 photos are in DSMedic/Photos on the card, and checked\.\s+The photos on the DSi stay")
    c.shot_text("again", r"3 were there already")
    c.card_text("DSMedic/repair_log.txt", r"PASS  Photos: 3 saved to DSMedic/Photos, 0 there already, 0 damaged, 0 unreadable, of 3$", count=1)
    c.card_text("DSMedic/repair_log.txt", r"PASS  Photos: 0 saved to DSMedic/Photos, 3 there already, 0 damaged, 0 unreadable, of 3$", count=1)
    for n in ["tools", "ask", "saved", "again"]:
        c.screen(n)


def damaged_photos(ctx):
    """The first photo ends after its first cluster, the second has no cluster at all; the card has a whole copy of the
    third, which has lost its end, too."""
    fats, _, photo = photo_fs(ctx["nand"])
    put(ctx["card"], "DSMedic/Photos/100NIN02/HNI_0003.JPG", photo("HNI_0003.JPG")[1])
    with open(ctx["nand"], "r+b") as f:
        for name, keep in (("HNI_0001.JPG", 1), ("HNI_0002.JPG", 0), ("HNI_0003.JPG", 1)):
            chain = photo(name)[0]
            assert len(chain) > keep
            if not keep:  # its entry leads nowhere
                f.seek(PHOTO_PART)
                e = f.read(16 << 20).index(name.replace(".", "").encode())
                f.seek(PHOTO_PART + e + 26)
                f.write(b"\xF0\xFF")
                continue
            c = chain[keep - 1]
            for fat in fats:
                f.seek(PHOTO_PART + fat + c * 3 // 2)
                v = int.from_bytes(f.read(2), "little")
                v = v & 0x000F if c & 1 else v & 0xF000  # "free"
                f.seek(-2, 1)
                f.write(v.to_bytes(2, "little"))


@scenario("twl_photos_damaged", "twl", "dsi", card_twl, writable=True, prep=damaged_photos,
          desc="Save your photos from a damaged file system: what can still be read is saved, nothing is made of a photo that "
               "is gone, and an older whole copy on the card counts")
def _(s):
    photo_tool(s).until("ask Save your photos").press("A")
    s.until("msg Photos saved", 60000).shot("saved").press("A")
    s.repair_tools_leave().until("repair list").press("B")
    return s.exit()


@check
def _(c):
    c.exit_ok()
    c.image_unchanged("nand")
    _, size, photo = photo_fs(nand_image("dsinand.img"))
    d = os.path.join(c.r.card, "DSMedic", "Photos", "100NIN02")
    c.ok(sorted(os.listdir(d)) == ["HNI_0001.JPG", "HNI_0003.JPG"], f"the right files: {sorted(os.listdir(d))}")
    c.ok(card_bytes(c, "DSMedic/Photos/100NIN02/HNI_0001.JPG") == photo("HNI_0001.JPG")[1][:size], "the readable part")
    c.ok(card_bytes(c, "DSMedic/Photos/100NIN02/HNI_0003.JPG") == photo("HNI_0003.JPG")[1], "the whole copy is kept")
    c.shot_text("saved", r"2 photos are in DSMedic/Photos on the card, and checked\. 1 was there already\.")
    c.shot_text("saved", r"1 photo is damaged on the DSi\. DS Medic saved the part that can still be read\.\s+"
                r"1 photo cannot be read any more\.")
    c.card_text("DSMedic/repair_log.txt", r"WARN  Photos: 1 saved to DSMedic/Photos, 1 there already, 1 damaged, 1 unreadable, of 3$")


def bad_block_in_a_photo(ctx):
    """The second cluster of the first photo cannot be read."""
    chain = photo_fs(ctx["nand"])[2]("HNI_0001.JPG")[0]
    ctx["bad"] = "%d:1" % photo_sector(ctx["nand"], chain[1])


@scenario("twl_photos_bad_block", "twl", "dsi", card_twl, prep=bad_block_in_a_photo, args=["--nand-bad", "{bad}"],
          desc="Save your photos when a part of one photo is on a bad block: the part before it is saved, and all other "
               "photos too")
def _(s):
    photo_tool(s).until("ask Save your photos").press("A")
    s.until("msg Photos saved", 60000).shot("saved").press("A")
    s.repair_tools_leave().until("repair list").press("B")
    return s.exit()


@check
def _(c):
    c.exit_ok()
    _, size, photo = photo_fs(nand_image("dsinand.img"))
    whole = {n: photo(n)[1] for n in ("HNI_0001.JPG", "HNI_0002.JPG", "HNI_0003.JPG")}
    whole["HNI_0001.JPG"] = whole["HNI_0001.JPG"][:size]
    for n, want in whole.items():
        c.ok(card_bytes(c, "DSMedic/Photos/100NIN02/" + n) == want, f"{n}: all that can be read")
    c.shot_text("saved", r"3 photos are in DSMedic/Photos on the card, and checked\.\s+1 photo is damaged on the DSi")


def all_photos_gone(ctx):
    """The entries of all three photos lead nowhere."""
    with open(ctx["nand"], "r+b") as f:
        f.seek(PHOTO_PART)
        part = f.read(16 << 20)
        for name in (b"HNI_0001JPG", b"HNI_0002JPG", b"HNI_0003JPG"):
            f.seek(PHOTO_PART + part.index(name) + 26)
            f.write(b"\xF0\xFF")


@scenario("twl_photos_gone", "twl", "dsi", card_twl, writable=True, prep=all_photos_gone,
          desc="Save your photos when nothing can be read of any of them: it says so, and leaves no empty files")
def _(s):
    photo_tool(s).until("ask Save your photos").press("A")
    s.until("msg No photo saved", 60000).shot("gone").press("A")
    s.repair_tools_leave().until("repair list").press("B")
    return s.exit()


@check
def _(c):
    c.exit_ok()
    c.image_unchanged("nand")
    d = os.path.join(c.r.card, "DSMedic", "Photos", "100NIN02")
    c.ok(not os.path.isdir(d) or not os.listdir(d), "no files")
    c.shot_text("gone", r"3 photos cannot be read any more\.\s+The photos on the DSi stay as they were\.")


def no_photos(ctx):
    with open(ctx["nand"], "r+b") as f:
        f.seek(PHOTO_PART)
        at = f.read(16 << 20).index(b"DCIM       ")
        f.seek(PHOTO_PART + at)
        f.write(b"OTHER      ")


def no_photo_partition(ctx):
    with open(ctx["nand"], "r+b") as f:
        f.seek(PHOTO_PART)
        f.write(b"\0" * 512)


for _name, _prep, _more, _text in [
        ("none", no_photos, [], r"There are no photos in the DSi's internal memory"),
        ("unreadable", no_photo_partition, [], r"The part of the internal memory with the photos cannot be read"),
        ("no_room", None, ["--card-free-mb", "1"], r"The photos need 1\.1 MB free on the card, but only 1\.0 MB is free")]:
    @scenario("twl_photos_" + _name, "twl", "dsi", card_twl, writable=True, prep=_prep, args=_more,
              desc="Save your photos: " + {"none": "there are none", "unreadable": "their partition is blank",
                                           "no_room": "the card is full"}[_name])
    def _(s, msg="msg Not enough space" if _name == "no_room" else "msg Save your photos"):
        photo_tool(s).until(msg).shot("no").press("A")
        s.repair_tools_leave().until("repair list").press("B")
        return s.exit()

    @check
    def _(c, text=_text):
        c.exit_ok()
        c.shot_text("no", text)
        c.file("DSMedic/Photos/100NIN02/HNI_0002.JPG", present=False)
