// DS Medic - /sys/cert.sys on a DSi's NAND (see dsi_certs.h).
// SPDX-License-Identifier: MIT
#include "dsi_certs.h"

#include <string.h>

// How long a signature or a key is, and how many zeros follow it.
typedef struct
{
    uint32_t type;
    uint16_t len, zeros;
} part;

static const part k_signature[] = { { 0x00010000, 0x200, 0x3C },   // RSA, 4096 bits
                                    { 0x00010001, 0x100, 0x3C },   // RSA, 2048 bits
                                    { 0x00010002, 0x3C, 0x40 } };  // elliptic curve
static const part k_key[] = { { 0, 0x204, 0x38 }, { 1, 0x104, 0x34 }, { 2, 0x3C, 0x3C } }; // the same; RSA with its exponent

static const part *find_part(const part *list, int n, uint32_t type)
{
    for (int i = 0; i < n; i++)
        if (list[i].type == type)
            return &list[i];
    return NULL;
}

static bool zeros(const uint8_t *p, uint32_t n)
{
    while (n && !p[n - 1])
        n--;
    return !n;
}

// A name: letters and digits, then nothing but zeros up to 40h bytes.
static bool name_ok(const uint8_t *p)
{
    uint32_t n = 0;
    while (n < 0x40 && p[n] > 0x20 && p[n] < 0x7F)
        n++;
    return n && n < 0x40 && zeros(p + n, 0x40 - n);
}

// The certificate at c. Returns its length, 0 when there is none.
static uint32_t read_one(const uint8_t *c, uint32_t left, char name[12], bool *whole)
{
    const part *sig = left < 4 ? NULL : find_part(k_signature, DM_ARRAY_LEN(k_signature), dm_rd32be(c));
    const uint32_t issuer = sig ? 4u + sig->len + sig->zeros : 0; // where it says who signed it
    if (!sig || left < issuer + 0x88)
        return 0;
    const part *key = find_part(k_key, DM_ARRAY_LEN(k_key), dm_rd32be(c + issuer + 0x40));
    if (!key || left < issuer + 0x88 + key->len + key->zeros)
        return 0;
    const uint8_t *owner = c + issuer + 0x44, *key_end = c + issuer + 0x88 + key->len;
    *whole = zeros(c + 4 + sig->len, sig->zeros) && name_ok(c + issuer) && name_ok(owner) &&
             zeros(key_end, key->zeros) && (key->type == 2 || dm_rd32be(key_end - 4) == 0x00010001);
    dm_strlcpy(name, *whole ? (const char *)owner : "?", 12);
    return issuer + 0x88 + key->len + key->zeros;
}

void dm_certs_read(const uint8_t *file, uint32_t size, dm_certs *out)
{
    memset(out, 0, sizeof(*out));
    bool ca = false, cp = false, xs = false, good = true;
    uint32_t at = 0, n;
    char name[12];
    bool whole;
    while (at < size && (n = read_one(file + at, size - at, name, &whole)) != 0)
    {
        ca |= !strcmp(name, "CA00000001");
        cp |= !strcmp(name, "CP00000007");
        xs |= !strcmp(name, "XS00000006"); // for tickets. Every DSi has it, but its menu starts without
        good &= whole;
        if (out->count < DM_CERTS_MAX)
            memcpy(out->name[out->count++], name, sizeof(name));
        at += n;
    }
    out->menu = ca && cp;
    out->all = ca && cp && xs && good && at == size;
}
