// DS Medic - unlocked features (see unlock.h).
// SPDX-License-Identifier: MIT
#include "unlock.h"

#include <stdio.h>
#include <stdlib.h>

#include "monocypher-ed25519.h"
#include "textlist.h"

static const struct
{
    const char *id, *name, *where;
} k_features[DM_FEAT_COUNT] = {
    [DM_FEAT_UPDATES] = { "updates", "Tester branch", "in More > Updates" },
    [DM_FEAT_HISTORY] = { "history", "Health History", "in Reports" },
    [DM_FEAT_FILES] = { "files", "File Check", "in All Tests > Card" },
    [DM_FEAT_THEME] = { "theme", "Tester colours", "in Settings > Colours" },
    [DM_FEAT_GAMECARD] = { "gamecard", "Game Card Test", "in All Tests > System" },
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
static uint32_t feature_bit(const char *id, size_t n)
{
    for (int i = 0; i < DM_FEAT_COUNT; i++)
        if (strlen(k_features[i].id) == n && !memcmp(k_features[i].id, id, n))
            return 1u << i;
    return 0;
}

void dm_features_text(uint32_t features, char *out, size_t len)
{
    size_t w = 0;
    if (len)
        out[0] = 0;
    for (int i = 0; i < DM_FEAT_COUNT; i++)
        if (features >> i & 1 && w < len)
            w += (size_t)snprintf(out + w, len - w, "%s%s", w ? " " : "", k_features[i].id);
}

uint32_t dm_features_read(const char *text)
{
    uint32_t got = 0;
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
            u->features |= feature_bit(v, strlen(v));
        else if (in == MESSAGE && !strcmp(key, "id"))
            u->msg_id = (uint32_t)strtoul(v, NULL, 10);
        else if (in == MESSAGE && !strcmp(key, "title"))
            dm_textlist_line(u->msg_title, sizeof(u->msg_title), v);
        else if (in == MESSAGE && !strcmp(key, "text"))
            dm_textlist_add(u->msg, sizeof(u->msg), v, &full);
    }
    if (!found)
        memset(u, 0, sizeof(*u));
    else if (!u->msg_title[0] || !u->msg[0])
        u->msg_id = 0; // nothing to show
    return found;
}
