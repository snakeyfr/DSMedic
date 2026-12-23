// DS Medic - unlocked features (see unlock.h).
// SPDX-License-Identifier: MIT
#include "unlock.h"

#include <stdio.h>
#include <stdlib.h>

#include "monocypher-ed25519.h"

static const struct
{
    const char *id, *name, *where;
} k_features[DM_FEAT_COUNT] = {
    [DM_FEAT_UPDATES] = { "updates", "Test versions", "in Check for Updates" },
    [DM_FEAT_HISTORY] = { "history", "Health History", "in Reports" },
    [DM_FEAT_FILES] = { "files", "File Check", "in All Tests > Card" },
    [DM_FEAT_THEME] = { "theme", "Tester colours", "in Settings > Colours" },
    [DM_FEAT_GAMECARD] = { "gamecard", "Game Card Test", "in All Tests > System" },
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
static uint8_t feature_bit(const char *id, size_t n)
{
    for (int i = 0; i < DM_FEAT_COUNT; i++)
        if (strlen(k_features[i].id) == n && !memcmp(k_features[i].id, id, n))
            return (uint8_t)(1u << i);
    return 0;
}

void dm_features_text(uint8_t features, char *out, size_t len)
{
    size_t w = 0;
    if (len)
        out[0] = 0;
    for (int i = 0; i < DM_FEAT_COUNT; i++)
        if (features >> i & 1 && w < len)
            w += (size_t)snprintf(out + w, len - w, "%s%s", w ? " " : "", k_features[i].id);
}

uint8_t dm_features_read(const char *text)
{
    uint8_t got = 0;
    while (*text)
    {
        size_t n = strcspn(text, " ");
        got |= feature_bit(text, n);
        text += n;
        text += strspn(text, " ");
    }
    return got;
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

size_t dm_hello(char *out, size_t len, const char *edition, const uint8_t token[32], const char *serial)
{
    char hex[65], code[33];
    for (int i = 0; i < 32; i++)
        snprintf(hex + 2 * i, 3, "%02x", token[i]);
    bool known = serial && serial[0];
    if (known)
        dm_serial_code(serial, code);
    int n = snprintf(out, len, "version = " DM_VERSION_STR "\nedition = %s\ntoken = %s\n%s%s%s", edition, hex,
                     known ? "serial = " : "", known ? code : "", known ? "\n" : "");
    return n > 0 && (size_t)n < len ? (size_t)n : 0;
}

// ---------------------------------------------------------------------------
// what the server answers

static char *trim(char *s)
{
    while (*s == ' ' || *s == '\t')
        s++;
    size_t n = strlen(s);
    while (n && (s[n - 1] == ' ' || s[n - 1] == '\t' || s[n - 1] == '\r'))
        s[--n] = 0;
    return s;
}

// Adds one line of a text: after a space, unless a line break came before it.
// "\n" in it is a line break. Only what the DS's font can show is taken.
static void add_text(char *dst, size_t cap, const char *v)
{
    size_t w = strlen(dst);
    if (w && dst[w - 1] != '\n' && w + 1 < cap)
        dst[w++] = ' ';
    for (; *v && w + 1 < cap; v++)
    {
        if (v[0] == '\\' && v[1] == 'n')
        {
            dst[w++] = '\n';
            v++;
        }
        else if ((unsigned char)*v >= 0x20 && (unsigned char)*v < 0x7F)
            dst[w++] = *v;
    }
    dst[w] = 0;
}

bool dm_unlock_parse(dm_unlock *u, const char *text, size_t len)
{
    memset(u, 0, sizeof(*u));
    enum { NOWHERE, UNLOCKED, MESSAGE } in = NOWHERE;
    bool found = false;
    char line[256];
    for (size_t pos = 0; pos < len;)
    {
        const char *nl = memchr(text + pos, '\n', len - pos);
        size_t n = nl ? (size_t)(nl - text) - pos : len - pos;
        size_t k = DM_MIN(n, sizeof(line) - 1);
        memcpy(line, text + pos, k);
        line[k] = 0;
        pos += n + 1;
        char *l = trim(line);
        if (*l == '[')
        {
            in = !strcmp(l, "[unlocked]") ? UNLOCKED : !strcmp(l, "[message]") ? MESSAGE : NOWHERE;
            found |= in == UNLOCKED;
            continue;
        }
        char *eq = strchr(l, '=');
        if (!eq)
            continue;
        *eq = 0;
        char *key = trim(l), *v = trim(eq + 1);
        if (in == UNLOCKED && !strcmp(key, "tester"))
            u->tester = !strcmp(v, "yes");
        else if (in == UNLOCKED && !strcmp(key, "feature"))
            u->features |= feature_bit(v, strlen(v));
        else if (in == MESSAGE && !strcmp(key, "id"))
            u->msg_id = (uint32_t)strtoul(v, NULL, 10);
        else if (in == MESSAGE && !strcmp(key, "title"))
        {
            u->msg_title[0] = 0;
            add_text(u->msg_title, sizeof(u->msg_title), v);
        }
        else if (in == MESSAGE && !strcmp(key, "text"))
            add_text(u->msg, sizeof(u->msg), v);
    }
    if (!found)
        memset(u, 0, sizeof(*u));
    else if (!u->msg_title[0] || !u->msg[0])
        u->msg_id = 0; // nothing to show
    return found;
}
