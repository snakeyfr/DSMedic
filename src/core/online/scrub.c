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

#define SCRUB_MAX 512

// Marks [a, b) as hidden unless protected.
static void mark(bool *hide, const bool *prot, size_t a, size_t b)
{
    for (size_t i = a; i < b; i++)
        if (prot[i])
            return;
    for (size_t i = a; i < b; i++)
        hide[i] = true;
}

static size_t match_mac(const char *t, size_t i, size_t n)
{
    // xx:xx:xx:xx:xx:xx or xx-xx-...
    if (i > 0 && (is_alnum(t[i - 1]) || t[i - 1] == ':' || t[i - 1] == '-'))
        return 0;
    if (i + 17 > n)
        return 0;
    char sep = t[i + 2];
    if (sep != ':' && sep != '-')
        return 0;
    for (int g = 0; g < 6; g++)
    {
        size_t p = i + (size_t)g * 3;
        if (!is_hex(t[p]) || !is_hex(t[p + 1]))
            return 0;
        if (g < 5 && t[p + 2] != sep)
            return 0;
    }
    if (i + 17 < n && (is_alnum(t[i + 17]) || t[i + 17] == sep))
        return 0;
    return 17;
}

static size_t match_ipv4(const char *t, size_t i, size_t n)
{
    if (i > 0 && (isdigit((unsigned char)t[i - 1]) || t[i - 1] == '.' || isalpha((unsigned char)t[i - 1])))
        return 0;
    size_t p = i;
    for (int g = 0; g < 4; g++)
    {
        int d = 0;
        while (p < n && isdigit((unsigned char)t[p]) && d < 4)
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
    if (p < n && (is_alnum(t[p]) || (t[p] == '.' && p + 1 < n && isdigit((unsigned char)t[p + 1]))))
        return 0;
    return p - i;
}

static size_t match_hexrun(const char *t, size_t i, size_t n)
{
    if (i > 0 && is_alnum(t[i - 1]))
        return 0;
    size_t p = i;
    while (p < n && is_hex(t[p]))
        p++;
    if (p - i < 12 || (p < n && is_alnum(t[p])))
        return 0;
    return p - i;
}

static size_t match_serial(const char *t, size_t i, size_t n)
{
    // 1-3 capital letters and 8-11 digits: DSi / 3DS serial numbers
    if (i > 0 && is_alnum(t[i - 1]))
        return 0;
    size_t p = i;
    while (p < n && p - i < 3 && t[p] >= 'A' && t[p] <= 'Z')
        p++;
    size_t letters = p - i;
    if (letters == 0)
        return 0;
    size_t d0 = p;
    while (p < n && isdigit((unsigned char)t[p]))
        p++;
    size_t digits = p - d0;
    if (digits < 8 || digits > 11 || (p < n && is_alnum(t[p])))
        return 0;
    return p - i;
}

void dm_scrub(const dm_secrets *k, const char *in, char *out, size_t outlen)
{
    if (!outlen)
        return;
    out[0] = '\0';
    if (!in)
        return;
    size_t n = strlen(in);
    if (n > SCRUB_MAX - 1)
        n = SCRUB_MAX - 1;
    bool hide[SCRUB_MAX], prot[SCRUB_MAX];
    memset(hide, 0, n);
    memset(prot, 0, n);
    // the app's own name is never private, even if a nickname matches it
    static const char app[] = "DS Medic";
    for (size_t i = 0; i + sizeof(app) - 1 <= n; i++)
        if (!strncmp(in + i, app, sizeof(app) - 1))
            for (size_t j = 0; j < sizeof(app) - 1; j++)
                prot[i + j] = true;
    if (k)
    {
        for (int s = 0; s < k->n; s++)
        {
            size_t sl = strlen(k->s[s]);
            for (size_t i = 0; i + sl <= n; i++)
            {
                if (strncasecmp(in + i, k->s[s], sl) != 0)
                    continue;
                // whole words only (a secret's own edges may be punctuation)
                bool left = i == 0 || !is_alnum(in[i - 1]) || !is_alnum(k->s[s][0]);
                bool right = i + sl == n || !is_alnum(in[i + sl]) || !is_alnum(k->s[s][sl - 1]);
                if (left && right)
                    mark(hide, prot, i, i + sl);
            }
        }
    }
    for (size_t i = 0; i < n; i++)
    {
        size_t m;
        if ((m = match_mac(in, i, n)) || (m = match_ipv4(in, i, n)) || (m = match_hexrun(in, i, n)) ||
            (m = match_serial(in, i, n)))
            mark(hide, prot, i, i + m);
    }
    size_t o = 0;
    for (size_t i = 0; i < n && o + 1 < outlen;)
    {
        if (hide[i])
        {
            static const char h[] = "(hidden)";
            for (size_t j = 0; j < sizeof(h) - 1 && o + 1 < outlen; j++)
                out[o++] = h[j];
            while (i < n && hide[i])
                i++;
            continue;
        }
        out[o++] = in[i++];
    }
    out[o] = '\0';
}
