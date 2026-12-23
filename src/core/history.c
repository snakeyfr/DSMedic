// DS Medic - Health History (see history.h).
// SPDX-License-Identifier: MIT
#include "history.h"

#include <stdio.h>
#include <stdlib.h>

size_t dm_hist_line(const dm_hist_entry *e, char *out, size_t len)
{
    int n = snprintf(out, len, "%s,%s,%u,", e->when, e->check, e->score);
    if (n < 0 || (size_t)n >= len)
        return 0;
    size_t w = (size_t)n;
    for (int i = 0; i < e->n; i++)
    {
        n = snprintf(out + w, len - w, "%s%s=%u", i ? " " : "", e->part[i].id, e->part[i].score);
        if (n < 0 || (size_t)n >= len - w)
            return 0;
        w += (size_t)n;
    }
    if (w + 3 > len)
        return 0;
    memcpy(out + w, "\r\n", 3);
    return w + 2;
}

// A score at s that ends at one of the characters in stop. -1: it is none.
static int read_score(const char *s, const char *stop, const char **end)
{
    char *e;
    long v = *s >= '0' && *s <= '9' ? strtol(s, &e, 10) : -1;
    if (v < 0 || v > 100 || (*e && !strchr(stop, *e)))
        return -1;
    *end = e;
    return (int)v;
}

// Copies what stands before stop. False when that is nothing, too long, or
// not text that DS Medic could have written.
static bool read_field(const char **s, char stop, char *out, size_t len)
{
    const char *e = strchr(*s, stop);
    size_t n = e ? (size_t)(e - *s) : 0;
    if (!n || n >= len)
        return false;
    for (size_t i = 0; i < n; i++)
        if ((*s)[i] < 0x20 || (*s)[i] > 0x7E)
            return false;
    memcpy(out, *s, n);
    out[n] = 0;
    *s = e + 1;
    return true;
}

static bool read_line(const char *s, dm_hist_entry *e)
{
    memset(e, 0, sizeof(*e));
    const char *end;
    if (!read_field(&s, ',', e->when, sizeof(e->when)) || !read_field(&s, ',', e->check, sizeof(e->check)))
        return false;
    int v = read_score(s, ",", &end);
    if (v < 0) // the first line, or something else
        return false;
    e->score = (uint8_t)v;
    if (*end == ',')
        end++;
    while (*end && e->n < DM_HIST_PARTS)
    {
        s = end + strspn(end, " ");
        if (!*s || !read_field(&s, '=', e->part[e->n].id, sizeof(e->part[0].id)))
            break;
        v = read_score(s, " ", &end);
        if (v < 0)
            break;
        e->part[e->n++].score = (uint8_t)v;
    }
    return true;
}

int dm_hist_parse(const char *text, size_t len, dm_hist_entry *out, int max)
{
    int n = 0;
    char line[400];
    for (size_t pos = 0; pos < len;)
    {
        const char *nl = memchr(text + pos, '\n', len - pos);
        size_t l = nl ? (size_t)(nl - text) - pos : len - pos;
        size_t k = DM_MIN(l, sizeof(line) - 1);
        memcpy(line, text + pos, k);
        while (k && (line[k - 1] == '\r' || line[k - 1] == ' '))
            k--;
        line[k] = 0;
        pos += l + 1;
        dm_hist_entry e;
        if (!read_line(line, &e))
            continue;
        if (n == max) // full: the oldest one goes
            memmove(out, out + 1, (size_t)--n * sizeof(*out));
        out[n++] = e;
    }
    return n;
}

int dm_hist_part(const dm_hist_entry *e, const char *id)
{
    for (int i = 0; i < e->n; i++)
        if (!strcmp(e->part[i].id, id))
            return e->part[i].score;
    return -1;
}
