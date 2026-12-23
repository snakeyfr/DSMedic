// DS Medic - writes JSON, the text form that reports and feedback are sent in.
// SPDX-License-Identifier: MIT
#include "diag.h"

#include <stdio.h>
#include <string.h>

void dm_json_init(dm_json *j, char *buf, size_t cap)
{
    j->buf = buf;
    j->cap = cap;
    j->len = 0;
    j->overflow = cap == 0;
    j->need_comma = false;
    if (cap)
        buf[0] = '\0';
}

static void jput(dm_json *j, const char *s, size_t n)
{
    if (j->overflow || j->len + n + 1 > j->cap)
    {
        j->overflow = true;
        return;
    }
    memcpy(j->buf + j->len, s, n);
    j->len += n;
    j->buf[j->len] = '\0';
}

static void jputs(dm_json *j, const char *s)
{
    jput(j, s, strlen(s));
}

// The font's special glyphs (0x80..) as Unicode.
static const uint16_t k_glyph_uni[12] = { 0x2713, 0x2717, 0x2191, 0x2193, 0x2190, 0x2192,
                                          0x2022, 0x00B0, 0x2665, 0x25B6, 0x26A0, 0x2139 };

static void jstring(dm_json *j, const char *s)
{
    jputs(j, "\"");
    for (const unsigned char *p = (const unsigned char *)s; *p; p++)
    {
        char e[8];
        if (*p == '"' || *p == '\\')
        {
            e[0] = '\\';
            e[1] = (char)*p;
            jput(j, e, 2);
        }
        else if (*p == '\n')
            jputs(j, "\\n");
        else if (*p == '\t')
            jputs(j, "\\t");
        else if (*p < 0x20 || *p == 0x7F)
        {
            snprintf(e, sizeof(e), "\\u%04x", *p);
            jputs(j, e);
        }
        else if (*p >= 0x80)
        {
            unsigned g = *p - 0x80u;
            snprintf(e, sizeof(e), "\\u%04x", g < 12 ? k_glyph_uni[g] : 0x003F);
            jputs(j, e);
        }
        else
            jput(j, (const char *)p, 1);
    }
    jputs(j, "\"");
}

static void jkey(dm_json *j, const char *key)
{
    if (j->need_comma)
        jputs(j, ",");
    if (key)
    {
        jstring(j, key);
        jputs(j, ":");
    }
    j->need_comma = true;
}

void dm_json_obj(dm_json *j, const char *key)
{
    jkey(j, key);
    jputs(j, "{");
    j->need_comma = false;
}

void dm_json_end_obj(dm_json *j)
{
    jputs(j, "}");
    j->need_comma = true;
}

void dm_json_arr(dm_json *j, const char *key)
{
    jkey(j, key);
    jputs(j, "[");
    j->need_comma = false;
}

void dm_json_end_arr(dm_json *j)
{
    jputs(j, "]");
    j->need_comma = true;
}

void dm_json_str(dm_json *j, const char *key, const char *v)
{
    jkey(j, key);
    if (v)
        jstring(j, v);
    else
        jputs(j, "null");
}

void dm_json_int(dm_json *j, const char *key, long long v)
{
    char b[24];
    snprintf(b, sizeof(b), "%lld", v);
    jkey(j, key);
    jputs(j, b);
}

void dm_json_bool(dm_json *j, const char *key, bool v)
{
    jkey(j, key);
    jputs(j, v ? "true" : "false");
}
