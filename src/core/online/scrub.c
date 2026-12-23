// DS Medic - takes everything private out of a text before it is sent.
// SPDX-License-Identifier: MIT
#include "diag.h"

#include <ctype.h>
#include <string.h>
#include <strings.h>

void dm_secrets_init(dm_secrets *k)
{
    memset(k, 0, sizeof(*k));
}

static void secret_put(dm_secrets *k, const char *s, size_t n)
{
    if (n < 3 || n >= sizeof(k->s[0]) || k->n >= DM_SECRETS_MAX)
        return;
    for (int i = 0; i < k->n; i++)
        if (strlen(k->s[i]) == n && !strncasecmp(k->s[i], s, n))
            return;
    memcpy(k->s[k->n], s, n);
    k->s[k->n][n] = '\0';
    k->n++;
}

void dm_secrets_add(dm_secrets *k, const char *s)
{
    if (!s)
        return;
    // trim spaces: a name shown on screen is usually trimmed too
    while (*s == ' ')
        s++;
    size_t n = strlen(s);
    while (n && s[n - 1] == ' ')
        n--;
    if (n >= sizeof(k->s[0]))
        n = sizeof(k->s[0]) - 1;
    secret_put(k, s, n);
    if (n > 16)
        secret_put(k, s, 16);
}

static bool is_alnum(char c)
{
    return isalnum((unsigned char)c) != 0;
}

static bool is_hex(char c)
{
    return isxdigit((unsigned char)c) != 0;
}

static bool is_digit(char c)
{
    return isdigit((unsigned char)c) != 0;
}

#define SCRUB_MAX 512
#define HIDDEN '\x01' // stands for each hidden character while dm_scrub() works

// A match_...() function returns how many characters from i on are private.
// Whatever stands next to them does not matter: rather too much than too little.

static size_t match_mac(const char *t, size_t i, size_t n)
{
    // xx:xx:xx:xx:xx:xx or xx-xx-..., or a longer row of them
    char sep = i + 2 < n ? t[i + 2] : 0;
    if (sep != ':' && sep != '-')
        return 0;
    size_t p = i, end = i;
    int pairs = 0;
    while (p + 2 <= n && is_hex(t[p]) && is_hex(t[p + 1]))
    {
        pairs++;
        end = p + 2;
        if (end >= n || t[end] != sep)
            break;
        p = end + 1;
    }
    return pairs < 6 ? 0 : end - i;
}

static size_t match_hexrun(const char *t, size_t i, size_t n)
{
    size_t p = i;
    while (p < n && is_hex(t[p]))
        p++;
    return p - i < 12 ? 0 : p - i;
}

static size_t match_serial(const char *t, size_t i, size_t n)
{
    // a capital letter and at least 8 digits: DSi / 3DS serial numbers. The letters before it belong to them too.
    size_t p = i;
    while (p < n && p - i < 3 && t[p] >= 'A' && t[p] <= 'Z')
        p++;
    size_t letters = p - i;
    while (p < n && is_digit(t[p]))
        p++;
    return letters && p - i - letters >= 8 ? p - i : 0;
}

static size_t match_ipv4(const char *t, size_t i, size_t n)
{
    // "v2.3.0.108" is a version, and more than four numbers with dots between them are no address either
    if (i > 0 && (is_digit(t[i - 1]) || (dm_lower(t[i - 1]) == 'v' && (i == 1 || !is_alnum(t[i - 2])))))
        return 0;
    if (i > 1 && t[i - 1] == '.' && is_digit(t[i - 2]))
        return 0;
    size_t p = i;
    for (int g = 0; g < 4; g++)
    {
        int d = 0;
        while (p < n && is_digit(t[p]) && d < 4)
            p++, d++;
        if (d == 0 || d > 3)
            return 0;
        if (g < 3)
        {
            if (p >= n || t[p] != '.')
                return 0;
            p++;
        }
    }
    if (p < n && t[p] == '.' && p + 1 < n && is_digit(t[p + 1]))
        return 0;
    return p - i;
}

// Hides [a, b), unless a part of it has to stay.
static void hide(char *t, const bool *keep, size_t a, size_t b)
{
    for (size_t i = a; i < b; i++)
        if (keep[i])
            return;
    memset(t + a, HIDDEN, b - a);
}

void dm_scrub(const dm_secrets *k, const char *in, char *out, size_t outlen)
{
    if (!outlen)
        return;
    out[0] = '\0';
    if (!in)
        return;
    char t[SCRUB_MAX];
    bool keep[SCRUB_MAX] = { false };
    dm_strlcpy(t, in, sizeof(t));
    const size_t n = strlen(t);
    // the app's own name is never private, even if a nickname matches it
    static const char app[] = "DS Medic";
    for (const char *p = t; (p = strstr(p, app)) != NULL; p++)
        memset(keep + (p - t), true, sizeof(app) - 1);

    // Whatever looks like an address, an ID or a serial number. Each kind has a round of its own, because
    // what stood next to a longer number can be an address once that number is hidden.
    static size_t (*const k_match[])(const char *t, size_t i, size_t n) = { match_mac, match_hexrun, match_serial,
                                                                             match_ipv4 };
    for (size_t kind = 0; kind < sizeof(k_match) / sizeof(k_match[0]); kind++)
        for (size_t i = 0; i < n; i++)
        {
            size_t m = k_match[kind](t, i, n);
            if (m)
                hide(t, keep, i, i + m);
        }

    // The names and numbers of this console, as whole words only (a name's own edges may be punctuation).
    for (int s = 0; k && s < k->n; s++)
    {
        const char *name = k->s[s];
        size_t len = strlen(name);
        for (size_t i = 0; i + len <= n; i++)
        {
            if (strncasecmp(t + i, name, len) != 0)
                continue;
            bool left = i == 0 || !is_alnum(t[i - 1]) || !is_alnum(name[0]);
            bool right = i + len == n || !is_alnum(t[i + len]) || !is_alnum(name[len - 1]);
            if (left && right)
                hide(t, keep, i, i + len);
        }
    }

    size_t o = 0;
    for (size_t i = 0; i < n && o + 1 < outlen; i++)
    {
        if (t[i] != HIDDEN)
            out[o++] = t[i];
        else if (i == 0 || t[i - 1] != HIDDEN)
            o += dm_strlcpy(out + o, "(hidden)", outlen - o);
        if (o >= outlen)
            o = outlen - 1;
    }
    out[o] = '\0';
}
