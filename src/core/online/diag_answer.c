// DS Medic - reads the DS Medic server's answer to a report.
// SPDX-License-Identifier: MIT
#include "diag.h"

#include <ctype.h>
#include <stdio.h>
#include <string.h>

// Where the value of a key starts ("key" : value), NULL when it is missing.
static const char *answer_value(const char *body, const char *key)
{
    char k[24];
    snprintf(k, sizeof(k), "\"%s\"", key);
    const char *p = body ? strstr(body, k) : NULL;
    if (!p)
        return NULL;
    p += strlen(k);
    while (*p == ' ' || *p == '\t')
        p++;
    if (*p++ != ':')
        return NULL;
    while (*p == ' ' || *p == '\t')
        p++;
    return p;
}

bool dm_diag_answer_id(const char *body, char *out, size_t len)
{
    if (len)
        out[0] = '\0';
    const char *p = answer_value(body, "id");
    if (!p || *p++ != '"')
        return false;
    size_t n = 0;
    while (p[n] && p[n] != '"')
    {
        char c = p[n];
        if (!(isalnum((unsigned char)c) || c == '-' || c == '_') || n >= 32)
            return false;
        n++;
    }
    if (p[n] != '"' || n == 0 || n + 1 > len)
        return false;
    memcpy(out, p, n);
    out[n] = '\0';
    return true;
}

bool dm_diag_answer_error(const char *body, char *out, size_t len)
{
    if (len)
        out[0] = '\0';
    const char *p = answer_value(body, "error");
    if (!p || *p++ != '"')
        return false;
    size_t n = 0;
    for (; *p && *p != '"' && n + 1 < len; p++)
    {
        if (*p == '\\')
        {
            p++;
            if (*p != '"' && *p != '\\' && *p != '/')
                break; // the server sends no other escapes
        }
        if ((unsigned char)*p >= 0x20 && (unsigned char)*p < 0x7F)
            out[n++] = *p;
    }
    while (n && (out[n - 1] == '.' || out[n - 1] == ' '))
        n--;
    if (len)
        out[n] = '\0';
    return n > 0;
}

long dm_diag_answer_number(const char *body, const char *key)
{
    const char *p = answer_value(body, key);
    if (!p || !isdigit((unsigned char)*p))
        return -1;
    long v = 0;
    for (; isdigit((unsigned char)*p); p++)
    {
        if (v > 100000000L)
            return -1;
        v = v * 10 + (*p - '0');
    }
    return v;
}
