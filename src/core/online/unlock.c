// DS Medic - unlocked features (see unlock.h).
// SPDX-License-Identifier: MIT
#include "unlock.h"

#include <stdio.h>
#include <stdlib.h>

#include "monocypher-ed25519.h"
#include "seal.h"
#include "textlist.h"

static const struct
{
    const char *id, *name, *where;
} k_features[DM_FEAT_COUNT] = {
    [DM_FEAT_UPDATES] = { "updates", "Tester branch", "in More > Updates" },
    [DM_FEAT_HISTORY] = { "history", "Health History", "in System Info" },
    [DM_FEAT_FILES] = { "files", "File Check", "in All Tests > Card" },
    [DM_FEAT_THEME] = { "theme", "Tester colours", "in Settings > Colours" },
    [DM_FEAT_GAMECARD] = { "gamecard", "Game Card Test", "in All Tests > Slots" },
    [DM_FEAT_SIGNAL] = { "signal", "Signal Meter", "in All Tests > Wi-Fi" },
    [DM_FEAT_READTEST] = { "readtest", "Read Test", "in All Tests > Card" },
    [DM_FEAT_SPACE] = { "space", "Card Space", "in All Tests > Card" },
};

const char *dm_feature_id(dm_feature f)
{
    return k_features[f].id;
}
const char *dm_feature_name(dm_feature f)
{
    return k_features[f].name;
}
const char *dm_feature_where(dm_feature f)
{
    return k_features[f].where;
}

// The bit of the feature with this name; 0: this DS Medic does not have it.
static uint32_t feature_bit(const char *id)
{
    for (int i = 0; i < DM_FEAT_COUNT; i++)
        if (!strcmp(k_features[i].id, id))
            return 1u << i;
    return 0;
}

// ---------------------------------------------------------------------------
// what DS Medic says

void dm_serial_code(const char *serial, char out[33])
{
    static const char tag[] = "DSMedic serial v1";
    uint8_t h[64];
    crypto_sha512_ctx c;
    crypto_sha512_init(&c);
    crypto_sha512_update(&c, (const uint8_t *)tag, sizeof(tag) - 1);
    crypto_sha512_update(&c, (const uint8_t *)serial, strlen(serial));
    crypto_sha512_final(&c, h);
    for (int i = 0; i < 16; i++)
        snprintf(out + 2 * i, 3, "%02x", h[i]);
}

size_t dm_hello(char *out, size_t len, const char *edition, dm_branch branch, const uint8_t token[32],
                const char *serial)
{
    char hex[65], code[33];
    for (int i = 0; i < 32; i++)
        snprintf(hex + 2 * i, 3, "%02x", token[i]);
    bool known = serial && serial[0];
    if (known)
        dm_serial_code(serial, code);
    int n = snprintf(out, len, "version = " DM_VERSION_FULL "\nedition = %s\nbranch = %s\ntoken = %s\n%s%s%s", edition,
                     dm_branch_id(branch), hex, known ? "serial = " : "", known ? code : "", known ? "\n" : "");
    return n > 0 && (size_t)n < len ? (size_t)n : 0;
}

// ---------------------------------------------------------------------------
// what the server answers

bool dm_unlock_parse(dm_unlock *u, const char *text, size_t len)
{
    memset(u, 0, sizeof(*u));
    enum { NOWHERE, UNLOCKED, MESSAGE } in = NOWHERE;
    bool found = false, full = false;
    dm_textlist l;
    dm_textlist_open(&l, text, len);
    while (dm_textlist_next(&l))
    {
        const char *key = l.key, *v = l.value;
        if (!v) // a new block
        {
            in = !strcmp(key, "unlocked") ? UNLOCKED : !strcmp(key, "message") ? MESSAGE : NOWHERE;
            found |= in == UNLOCKED;
        }
        else if (in == UNLOCKED && !strcmp(key, "tester"))
            u->tester = !strcmp(v, "yes");
        else if (in == UNLOCKED && !strcmp(key, "blocked"))
            u->blocked = !strcmp(v, "yes");
        else if (in == UNLOCKED && !strcmp(key, "feature"))
            u->features |= feature_bit(v);
        else if (in == MESSAGE && !strcmp(key, "id"))
            u->msg_id = (uint32_t)strtoul(v, NULL, 10);
        else if (in == MESSAGE && !strcmp(key, "title"))
            dm_textlist_line(u->msg_title, sizeof(u->msg_title), v);
        else if (in == MESSAGE && !strcmp(key, "text"))
            dm_textlist_add(u->msg, sizeof(u->msg), v, &full);
        else if (in == MESSAGE && !strcmp(key, "answer"))
            u->msg_answer = !strcmp(v, "tester");
    }
    if (!found)
        memset(u, 0, sizeof(*u));
    else if (!u->msg_title[0] || !u->msg[0])
        u->msg_id = 0; // nothing to show
    return found;
}

// ---------------------------------------------------------------------------
// the signature

#define BLOCK "[unlocked]\n"
#define SIGN "sign = "
#define DIGITS 128 // of a signature

static bool starts(const char *text, size_t len, const char *with)
{
    return len >= strlen(with) && !memcmp(text, with, strlen(with));
}

// The 64 bytes of a signature that is written as hex digits.
static bool read_sign(const char *text, size_t len, uint8_t sign[64])
{
    if (len < DIGITS)
        return false;
    for (int i = 0; i < 2; i++) // each half is as long as a key
    {
        char half[65];
        memcpy(half, text + 64 * i, 64);
        half[64] = 0;
        if (!dm_key_from_hex(half, sign + 32 * i))
            return false;
    }
    return true;
}

// Whether the signed lines name this console.
static bool names(const char *text, size_t len, const char *device, const char *serial)
{
    char code[33];
    bool found = false;
    dm_textlist l;
    dm_serial_code(serial, code);
    dm_textlist_open(&l, text, len);
    while (dm_textlist_next(&l))
    {
        if (l.value && !strcmp(l.key, "device"))
            found = !strcmp(l.value, device);
        else if (l.value && !strcmp(l.key, "serial") && serial[0] && strcmp(l.value, code))
            return false;
    }
    return found;
}

size_t dm_unlock_signed(const char *text, size_t len, const uint8_t key[32], const char *device, const char *serial)
{
    size_t at = 0; // where the line with the signature starts
    while (at < len && !starts(text + at, len - at, SIGN))
    {
        const char *end = memchr(text + at, '\n', len - at);
        at = end ? (size_t)(end - text) + 1 : len;
    }
    uint8_t sign[64];
    const size_t digits = at + strlen(SIGN);
    if (at == len || !starts(text, len, BLOCK) || !read_sign(text + digits, len - digits, sign) ||
        crypto_ed25519_check(sign, key, (const uint8_t *)text, at) != 0)
        return 0;
    return names(text, at, device, serial) ? digits + DIGITS : 0;
}

void dm_unlock_keys(const uint8_t seed[32], uint8_t secret[64], uint8_t key[32])
{
    static const char tag[] = "DSMedic sign v1";
    uint8_t h[64];
    crypto_sha512_ctx c;
    crypto_sha512_init(&c);
    crypto_sha512_update(&c, (const uint8_t *)tag, sizeof(tag) - 1);
    crypto_sha512_update(&c, seed, 32);
    crypto_sha512_final(&c, h);
    crypto_ed25519_key_pair(secret, key, h); // takes the first 32 bytes and wipes them
}

size_t dm_unlock_sign(const uint8_t secret[64], const char *text, size_t len, char *out, size_t cap)
{
    uint8_t sign[64];
    if (cap < strlen(SIGN) + DIGITS + 2)
        return 0;
    crypto_ed25519_sign(sign, secret, (const uint8_t *)text, len);
    size_t w = (size_t)sprintf(out, SIGN);
    for (int i = 0; i < 64; i++)
        w += (size_t)sprintf(out + w, "%02x", sign[i]);
    return w + (size_t)sprintf(out + w, "\n");
}
