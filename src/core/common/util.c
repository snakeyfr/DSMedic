// DS Medic - small formatting helpers.
// SPDX-License-Identifier: MIT
#include <stdio.h>

#include "dm_common.h"

size_t dm_strlcpy(char *dst, const char *src, size_t size)
{
    size_t len = strlen(src);
    if (size)
    {
        size_t n = len >= size ? size - 1 : len;
        memcpy(dst, src, n);
        dst[n] = '\0';
    }
    return len;
}

void dm_fmt_size(char *out, size_t outlen, uint64_t bytes)
{
    // Integer-only formatting with one decimal place, base 1024.
    static const char *units[] = { "B", "KB", "MB", "GB", "TB" };
    unsigned u = 0;
    uint64_t scale = 1;
    while (u + 1 < DM_ARRAY_LEN(units) && bytes >= scale * 1024)
    {
        scale *= 1024;
        u++;
    }
    uint64_t whole = bytes / scale;
    uint64_t tenths = ((bytes % scale) * 10) / scale;
    if (u == 0)
        snprintf(out, outlen, "%u B", (unsigned)bytes);
    else
        snprintf(out, outlen, "%lu.%lu %s", (unsigned long)whole, (unsigned long)tenths, units[u]);
}

void dm_fmt_hex(char *out, size_t outlen, const uint8_t *d, size_t n, char sep)
{
    size_t pos = 0;
    if (outlen == 0)
        return;
    out[0] = '\0';
    for (size_t i = 0; i < n; i++)
    {
        int w;
        if (sep && i > 0)
            w = snprintf(out + pos, outlen - pos, "%c%02X", sep, d[i]);
        else
            w = snprintf(out + pos, outlen - pos, "%02X", d[i]);
        if (w < 0 || (size_t)w >= outlen - pos)
            break;
        pos += (size_t)w;
    }
}

void dm_fmt_mac(char *out, size_t outlen, const uint8_t mac[6], bool mask)
{
    if (mask)
        snprintf(out, outlen, "%02X:%02X:%02X:xx:xx:xx", mac[0], mac[1], mac[2]);
    else
        snprintf(out, outlen, "%02X:%02X:%02X:%02X:%02X:%02X", mac[0], mac[1], mac[2], mac[3], mac[4],
                 mac[5]);
}

void dm_fmt_tenths(char *out, size_t outlen, int32_t v10, bool plus)
{
    uint32_t a = v10 < 0 ? 0u - (uint32_t)v10 : (uint32_t)v10;
    snprintf(out, outlen, "%s%lu.%lu", v10 < 0 ? "-" : plus ? "+" : "", (unsigned long)(a / 10),
             (unsigned long)(a % 10));
}

void dm_utf16_to_ascii(char *out, size_t outlen, const uint8_t *utf16le, size_t nchars)
{
    size_t o = 0;
    if (outlen == 0)
        return;
    for (size_t i = 0; i < nchars && o + 1 < outlen; i++)
    {
        uint16_t c = dm_rd16le(utf16le + i * 2);
        if (c == 0)
            break;
        out[o++] = (c >= 0x20 && c < 0x7F) ? (char)c : '?';
    }
    out[o] = '\0';
}

bool dm_is_printable_ascii(const uint8_t *s, size_t n)
{
    for (size_t i = 0; i < n; i++)
    {
        if (s[i] == 0)
            return i > 0;
        if (s[i] < 0x20 || s[i] > 0x7E)
            return false;
    }
    return n > 0;
}
