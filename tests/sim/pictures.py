"""Simulator tests: reads the pictures that the simulator saves. Their colours, parts of them, and the QR codes on them.

SPDX-License-Identifier: MIT
"""
import os
import re
import struct
import zlib


def png_rows(path):
    """Width, height and RGB rows of a simulator screenshot (8-bit RGB, filter 0)."""
    data = open(path, "rb").read()
    pos, w, h, idat = 8, 0, 0, b""
    while pos + 8 <= len(data):
        n, typ = struct.unpack(">I4s", data[pos:pos + 8])
        body = data[pos + 8:pos + 8 + n]
        if typ == b"IHDR":
            w, h = struct.unpack(">II", body[:8])
        elif typ == b"IDAT":
            idat += body
        pos += 12 + n
    raw = zlib.decompress(idat)
    stride = 1 + 3 * w
    rows = [raw[y * stride:(y + 1) * stride] for y in range(h)]
    assert all(r[0] == 0 for r in rows), "the simulator writes unfiltered rows"
    return w, h, [r[1:] for r in rows]


def shot_area(c, name, x0, y0, x1, y1):
    """The pixels of an area of shot `name`: rows 0..191 are the top screen, 198..389 the bottom one (None: no shot)."""
    fn = next((s for s in c.r.screens if re.search(r"^\d+_" + re.escape(name) + r"\.png$", s)), None)
    if not fn:
        return None
    rows = png_rows(os.path.join(c.r.dir, fn))[2]
    return [row[3 * x0:3 * x1] for row in rows[y0:y1]]


def accent_hue(path, y0=0, y1=192):
    """The mean hue (degrees) of the strongly coloured pixels in rows y0..y1-1 (the top screen by
    default), or None when there are too few."""
    import colorsys
    import math
    w, h, rows = png_rows(path)
    sx = sy = 0.0
    n = 0
    for y in range(y0, min(y1, h)):
        row = rows[y]
        for x in range(w):
            hh, ss, vv = colorsys.rgb_to_hsv(row[3 * x] / 255, row[3 * x + 1] / 255, row[3 * x + 2] / 255)
            if ss > 0.45 and vv > 0.45:
                sx += math.cos(hh * 2 * math.pi)
                sy += math.sin(hh * 2 * math.pi)
                n += 1
    return math.degrees(math.atan2(sy, sx)) % 360 if n >= 50 else None


def decode_qr(c, name):
    """Reads the QR code in a screenshot with zxing-cpp when it is installed."""
    try:
        import zxingcpp
        from PIL import Image
    except ImportError:
        return None
    shots = [n for n in c.r.screens if re.search(r"^\d+_" + re.escape(name) + r"\.png$", n)]
    if not shots:
        return ""
    img = Image.open(os.path.join(c.r.dir, shots[0])).convert("L")
    res = zxingcpp.read_barcodes(img)
    return res[0].text if res else ""


def same_area(c, a, b, area, same=True, what="header"):
    """The area looks the same in shots a and b (same=False: it does not)."""
    pa, pb = shot_area(c, a, *area), shot_area(c, b, *area)
    c.ok(pa is not None and pb is not None and (pa == pb) == same,
         f"{what} in shot {b} {'is the same as' if same else 'differs from'} the one in {a}")


def recompress_png(path):
    data = open(path, "rb").read()
    if data[:8] != b"\x89PNG\r\n\x1a\n":
        return
    out = [data[:8]]
    pos = 8
    idat = b""
    chunks = []
    while pos < len(data):
        ln = struct.unpack(">I", data[pos:pos + 4])[0]
        typ = data[pos + 4:pos + 8]
        body = data[pos + 8:pos + 8 + ln]
        pos += 12 + ln
        if typ == b"IDAT":
            idat += body
        else:
            chunks.append((typ, body))
    raw = zlib.decompress(idat)
    z = zlib.compress(raw, 9)

    def chunk(t, b):
        return struct.pack(">I", len(b)) + t + b + struct.pack(">I", zlib.crc32(t + b) & 0xFFFFFFFF)

    for typ, body in chunks:
        if typ == b"IEND":
            out.append(chunk(b"IDAT", z))
        out.append(chunk(typ, body))
    open(path, "wb").write(b"".join(out))
