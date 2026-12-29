"""Simulator and emulator tests: a console that the DS Medic server has unlocked something for. Its card has
DSMedic/unlocked_<DS Medic ID>.txt, signed as server/src/shared/sign.js does it.

The signature is Ed25519, written after RFC 8032, 5.1, with nothing but Python. That is slow, and leaks the key to
whoever measures how long it takes. For a made-up key in a test neither matters.

SPDX-License-Identifier: MIT
"""
import hashlib
import re

from cards import put

SEED = bytes([7] * 32)  # the pretend server's secret (src/plat/sim/server.c)
SECRET = "00112233445566778899aabbccddeeff"  # of the test consoles: the random number in their settings.ini
SERIAL = "TW1234567890"  # of the test NAND
ALL_UNLOCKED = "updates history files theme gamecard signal readtest space"

# The curve -x*x + y*y = 1 + D*x*x*y*y over the numbers modulo P, a point on it, and how many points that one makes.
P = 2**255 - 19
D = -121665 * pow(121666, -1, P) % P
BASE = (15112221349535400772501151409588531511454012693041857206046113283949847762202,
        46316835694926478169428394003475163141307993866256225615783033603165251855960)
ORDER = 2**252 + 27742317777372353535851937790883648493


def _add(a, b):
    (x1, y1), (x2, y2) = a, b
    k = D * x1 * x2 * y1 * y2
    return (x1 * y2 + x2 * y1) * pow(1 + k, -1, P) % P, (y1 * y2 + x1 * x2) * pow(1 - k, -1, P) % P


def _times(n, point):
    out = (0, 1)
    while n:
        if n & 1:
            out = _add(out, point)
        point = _add(point, point)
        n >>= 1
    return (out[1] | (out[0] & 1) << 255).to_bytes(32, "little")


def _number(*parts):
    return int.from_bytes(hashlib.sha512(b"".join(parts)).digest(), "little")


def _key(seed):
    """The server's key pair for signatures: the secret number, what makes each signature different, the public key."""
    h = hashlib.sha512(hashlib.sha512(b"DSMedic sign v1" + seed).digest()[:32]).digest()
    a = int.from_bytes(h[:32], "little") & (1 << 254) - 8 | 1 << 254
    return a, h[32:], _times(a, BASE)


def public_key(seed=SEED):
    return _key(seed)[2].hex()


def sign(text, seed=SEED):
    a, prefix, pub = _key(seed)
    r = _number(prefix, text) % ORDER
    point = _times(r, BASE)
    return (point + ((r + _number(point, pub, text) * a) % ORDER).to_bytes(32, "little")).hex()


def device_id(mac, console_type, secret=SECRET):
    """The DS Medic ID of a console and its card (src/core/online/seal.c)."""
    token = hashlib.sha512(b"DSMedic owner v1" + bytes.fromhex(secret + mac.replace(":", "")) + bytes([console_type])).digest()[:32]
    h = hashlib.sha512(b"DSMedic device v2" + token).hexdigest().upper()
    return "-".join(h[i:i + 4] for i in range(0, 16, 4))


def serial_code(serial):
    return hashlib.sha512(b"DSMedic serial v1" + serial.encode()).hexdigest()[:32]


def unlocked_txt(features, device, serial=None, seed=SEED):
    lines = ["[unlocked]", "tester = yes", *(f"feature = {f}" for f in features.split()), f"device = {device}"]
    text = "\n".join(lines + ([f"serial = {serial_code(serial)}"] if serial else [])) + "\n"
    return f"{text}sign = {sign(text.encode(), seed)}\n".encode()


def make_tester(card, settings, features, device, serial=None):
    """Puts what is unlocked on the card. Returns settings.ini with the console's random number in it."""
    put(card, f"DSMedic/unlocked_{device}.txt", unlocked_txt(features, device, serial))
    for line in (f"device_secret={SECRET}", "unlocked_features=on"):
        if not re.search("^" + line.split("=")[0] + "=", settings, re.M):
            settings += line + "\r\n"
    return settings
