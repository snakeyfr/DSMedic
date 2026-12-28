"""Simulator tests: disk images. Copies of the test images (tests/tools/mkimages.py and mknand.py) with the faults that
real cards get, NAND backups, and fsck.fat for the result.

SPDX-License-Identifier: MIT
"""
import hashlib
import os
import shutil
import struct
import subprocess
import threading

import config
from config import IMG, LANGUAGES


def nand_backup_prep(ctx):
    nand_backup(ctx)


PHOTO_PART = 0x6784D * 512  # the NAND's second partition


def photo_fs(img):
    """The photo partition of a decrypted NAND image: where its FAT copies are, and a photo's clusters and bytes."""
    with open(img, "rb") as f:
        f.seek(PHOTO_PART)
        part = f.read(16 << 20)
    res, nfats, root, fatsz = (int.from_bytes(part[a:a + n], "little") for a, n in ((14, 2), (16, 1), (17, 2), (22, 2)))
    fats = [(res + i * fatsz) * 512 for i in range(nfats)]
    data = (res + nfats * fatsz) * 512 + root * 32
    size = part[13] * 512

    def link(c):
        v = int.from_bytes(part[fats[0] + c * 3 // 2:][:2], "little")
        return v >> 4 if c & 1 else v & 0xFFF

    def photo(name):
        e = part.index(name.replace(".", "").encode(), data)
        c, length, chain = int.from_bytes(part[e + 26:e + 28], "little"), int.from_bytes(part[e + 28:e + 32], "little"), []
        while 2 <= c < 0xFF7:
            chain.append(c)
            c = link(c)
        blob = b"".join(part[data + (c - 2) * size:][:size] for c in chain)
        return chain, blob[:length]

    return fats, size, photo


def photo_sector(img, cluster):
    """The first sector of a cluster of the photo partition, counted from the start of the NAND."""
    with open(img, "rb") as f:
        f.seek(PHOTO_PART)
        b = f.read(512)
    res, nfats, root, fatsz = (int.from_bytes(b[a:a + n], "little") for a, n in ((14, 2), (16, 1), (17, 2), (22, 2)))
    return PHOTO_PART // 512 + res + nfats * fatsz + root // 16 + (cluster - 2) * b[13]


def patch_bytes(path, old, new):
    """Replaces every copy of `old` in a disk image with `new` (same length)."""
    assert len(old) == len(new)
    hits = 0
    with open(path, "r+b") as f:
        pos, tail = 0, b""
        while True:
            chunk = f.read(1 << 20)
            if not chunk:
                break
            buf = tail + chunk
            base = pos - len(tail)
            i = buf.find(old)
            while i >= 0:
                here = f.tell()
                f.seek(base + i)
                f.write(new)
                f.seek(here)
                hits += 1
                i = buf.find(old, i + len(old))
            tail = buf[-(len(old) - 1):] if len(old) > 1 else b""
            pos += len(chunk)
    assert hits, "%r not found in %s" % (old, path)


def sparse_copy(src, dst):
    subprocess.run(["cp", "--sparse=always", src, dst], check=True)
    return dst


def files_equal(a, b):
    if os.path.getsize(a) != os.path.getsize(b):
        return False
    with open(a, "rb") as fa, open(b, "rb") as fb:
        while True:
            x, y = fa.read(1 << 20), fb.read(1 << 20)
            if x != y:
                return False
            if not x:
                return True


class FatImage:
    """Just enough of FAT16/FAT32 to damage a copy of a test image the way real cards get damaged."""

    def __init__(self, path, lba=None):
        self.path = path
        with open(path, "rb") as f:
            s0 = f.read(512)
            if lba is None:
                vbr = s0[0] in (0xEB, 0xE9) and (s0[0x36:0x39] == b"FAT" or s0[0x52:0x57] == b"FAT32")
                lba = 0 if vbr else struct.unpack_from("<I", s0, 0x1C6)[0]
            f.seek(lba * 512)
            b = f.read(512)
        self.lba = lba
        self.spc = b[13]
        self.res = struct.unpack_from("<H", b, 14)[0]
        self.nf = b[16]
        root_ent = struct.unpack_from("<H", b, 17)[0]
        tot = struct.unpack_from("<H", b, 19)[0] or struct.unpack_from("<I", b, 32)[0]
        fsz16 = struct.unpack_from("<H", b, 22)[0]
        self.fat32 = fsz16 == 0
        self.fsz = fsz16 or struct.unpack_from("<I", b, 36)[0]
        self.fsinfo = struct.unpack_from("<H", b, 48)[0] if self.fat32 else 0
        self.bkboot = struct.unpack_from("<H", b, 50)[0] if self.fat32 else 0
        self.root_cluster = struct.unpack_from("<I", b, 44)[0] if self.fat32 else 0
        self.fat_lba = lba + self.res
        self.root_lba = self.fat_lba + self.nf * self.fsz
        self.root_secs = (root_ent * 32 + 511) // 512
        self.data_lba = self.root_lba + self.root_secs
        self.tot = tot
        self.nclus = (tot - (self.data_lba - lba)) // self.spc

    def _pos(self, copy, cl):
        w = 4 if self.fat32 else 2
        return (self.fat_lba + copy * self.fsz) * 512 + cl * w, w

    def get(self, cl, copy=0):
        pos, w = self._pos(copy, cl)
        with open(self.path, "rb") as f:
            f.seek(pos)
            v = int.from_bytes(f.read(w), "little")
        return v & 0x0FFFFFFF if self.fat32 else v

    def set(self, cl, val, copies=None):
        for k in range(self.nf) if copies is None else copies:
            pos, w = self._pos(k, cl)
            with open(self.path, "r+b") as f:
                f.seek(pos)
                old = int.from_bytes(f.read(w), "little")
                if self.fat32:
                    val = (old & 0xF0000000) | (val & 0x0FFFFFFF)
                f.seek(pos)
                f.write(val.to_bytes(w, "little"))

    def eoc(self):
        return 0x0FFFFFFF if self.fat32 else 0xFFFF

    def free(self, n, skip=()):
        out, cl = [], self.nclus + 1
        while cl >= 2 and len(out) < n:
            if cl not in skip and all(self.get(cl, k) == 0 for k in range(self.nf)):
                out.append(cl)
            cl -= 1
        return out

    def chain(self, clusters, copies=None):
        for a, b in zip(clusters, clusters[1:] + [None]):
            self.set(a, b if b else self.eoc(), copies)

    def poke(self, lba, off, data):
        with open(self.path, "r+b") as f:
            f.seek(lba * 512 + off)
            f.write(data)

    def set_dirty(self):
        """'Not safely removed': clears the clean-shutdown bit of FAT[1] in every copy."""
        for k in range(self.nf):
            pos, w = self._pos(k, 1)
            with open(self.path, "r+b") as f:
                f.seek(pos)
                v = bytearray(f.read(w))
                v[w - 1] &= 0xF7 if self.fat32 else 0x7F
                f.seek(pos)
                f.write(v)

    def break_fsinfo(self):
        self.poke(self.lba + self.fsinfo, 0, b"XXXX")

    def break_backup_boot(self):
        self.poke(self.lba + self.bkboot, 3, b"BROKEN!!")

    # -- reading files (to check a repair independently of DS Medic) --------
    def _clusters(self, first):
        out, c = [], first
        while 2 <= c <= self.nclus + 1 and len(out) < 100000:
            out.append(c)
            c = self.get(c)
        return out

    def _read_chain(self, first, size=None):
        data = bytearray()
        with open(self.path, "rb") as f:
            for c in self._clusters(first):
                f.seek((self.data_lba + (c - 2) * self.spc) * 512)
                data += f.read(self.spc * 512)
        return bytes(data if size is None else data[:size])

    def _dir_entries(self, first):
        if first == 0 and not self.fat32:
            with open(self.path, "rb") as f:
                f.seek(self.root_lba * 512)
                raw = f.read(self.root_secs * 512)
        else:
            raw = self._read_chain(first or self.root_cluster)
        for o in range(0, len(raw), 32):
            e = raw[o:o + 32]
            if e[0] == 0:
                break
            if e[0] == 0xE5 or e[11] == 0x0F or e[11] & 0x08:
                continue
            name = e[0:8].decode("latin-1").rstrip()
            ext = e[8:11].decode("latin-1").rstrip()
            cl = struct.unpack_from("<H", e, 26)[0] | (struct.unpack_from("<H", e, 20)[0] << 16 if self.fat32 else 0)
            yield (name + ("." + ext if ext else "")).upper(), e[11], cl, struct.unpack_from("<I", e, 28)[0]

    def read_file(self, path):
        cl, size = 0, None
        for part in [p for p in path.upper().split("/") if p]:
            hit = [e for e in self._dir_entries(cl) if e[0] == part]
            if not hit:
                return None
            _, attr, cl, size = hit[0]
        return self._read_chain(cl, size) if size else b""

    def first_sector(self, path):
        """Where a file starts in the image."""
        cl = 0
        for part in [p for p in path.upper().split("/") if p]:
            cl = [e for e in self._dir_entries(cl) if e[0] == part][0][2]
        return self.data_lba + (cl - 2) * self.spc

    def write_over(self, path, data):
        """New contents of the same size for a file: written into the clusters it has."""
        cl = 0
        for part in [p for p in path.upper().split("/") if p]:
            _, _, cl, size = [e for e in self._dir_entries(cl) if e[0] == part][0]
        assert size == len(data)
        for i, c in enumerate(self._clusters(cl)):
            self.poke(self.data_lba + (c - 2) * self.spc, 0, data[i * self.spc * 512:(i + 1) * self.spc * 512])


def fsck_fat(img, part_path, lba=None):
    """Runs fsck.fat -n on the FAT volume of a disk image (its partition is copied out first)."""
    fi = FatImage(img, lba)
    with open(img, "rb") as f, open(part_path, "wb") as g:
        f.seek(fi.lba * 512)
        left = fi.tot * 512
        while left > 0:
            b = f.read(min(left, 1 << 20))
            if not b:
                break
            left -= len(b)
            if b.count(0) == len(b):
                g.seek(len(b), 1)
            else:
                g.write(b)
        g.truncate()
    p = subprocess.run(["fsck.fat", "-n", "-v", part_path], stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
    os.remove(part_path)
    return p.returncode, p.stdout.decode(errors="replace")


NAND_MAIN = 0x877  # main partition of the test NAND


def nand_backup(ctx, name="nand_dsi_backup.bin", change=None):
    """Puts a whole NAND backup of the simulated console on its card, as other tools make one. change(file) damages the
    copy (its first 0xF000000 bytes are the NAND). Made once for each image: it is 240 MB."""
    image = nand_image(os.path.basename(ctx["nand_image"]))
    kept = image + ".backup"
    with IMG_LOCK:
        if not os.path.exists(kept) or os.path.getmtime(kept) < os.path.getmtime(image):
            subprocess.run([ctx["exe"], "--profile", "dsi", "--out", ctx["out"], "--nand", image, "--save-nand",
                            kept + ".new"], check=True, env=dict(os.environ, ASAN_OPTIONS="detect_leaks=0"))
            os.replace(kept + ".new", kept)
    p = os.path.join(ctx["card"], name)
    os.makedirs(os.path.dirname(p), exist_ok=True)
    if change:
        shutil.copyfile(kept, p)
        with open(p, "r+b") as f:
            change(f)
    else:
        os.link(kept, p)  # it is only read
    return p


def card_faults(ctx, kinds):
    """Damages the copy of the SD card image: fatdiff, dirty, fsinfo, backup, lost."""
    fi = FatImage(ctx["sd"])
    if "lost" in kinds:
        fi.chain(fi.free(3))
    if "fatdiff" in kinds:
        fi.chain(fi.free(2), copies=[1])
    if "dirty" in kinds:
        fi.set_dirty()
    if "fsinfo" in kinds:
        fi.break_fsinfo()
    if "backup" in kinds:
        fi.break_backup_boot()


IMG_LOCK = threading.Lock()


def nand_image(name):
    """A NAND image with the console's language in its settings (TWLCFG0.dat and TWLCFG1.dat, made by mknand.py)."""
    path = os.path.join(IMG, name)
    if config.LANG == "en":
        return path
    own = os.path.join(IMG, f"{config.LANG}_{name}")
    with IMG_LOCK:
        if not os.path.exists(own) or os.path.getmtime(own) < os.path.getmtime(path):
            tmp = sparse_copy(path, own + ".new")
            fi = FatImage(tmp, NAND_MAIN)
            for f in ("/shared1/TWLCFG0.dat", "/shared1/TWLCFG1.dat"):
                d = bytearray(fi.read_file(f))
                if any(d):  # not the blank one
                    d[0x8E] = LANGUAGES[config.LANG]
                    d[:20] = hashlib.sha1(d[0x88:0x1B0]).digest()
                    fi.write_over(f, bytes(d))
            os.replace(tmp, own)
    return own
