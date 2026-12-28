// DS Medic - Health History (see history.h).
// SPDX-License-Identifier: MIT
#include "history.h"

#include <stdio.h>
#include <stdlib.h>

size_t dm_hist_line(const dm_hist_entry *e, char *out, size_t len)
{
    int n = snprintf(out, len, "%s,%s,", e->when, e->check);
    if (n < 0 || (size_t)n >= len)
        return 0;
    size_t w = (size_t)n;
    for (int i = 0; i < e->n; i++)
    {
        n = snprintf(out + w, len - w, "%s%s=%s", i ? " " : "", e->part[i].id,
                     dm_status_tag((dm_status)e->part[i].status));
        if (n < 0 || (size_t)n >= len - w)
            return 0;
        w += (size_t)n;
    }
    char bad[24] = "";
    if (e->bad_blocks >= 0)
        snprintf(bad, sizeof(bad), " badblocks=%d", e->bad_blocks);
    n = snprintf(out + w, len - w, "%s\r\n", bad);
    return n < 0 || (size_t)n >= len - w ? 0 : w + (size_t)n;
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

// "PASS", "INFO", "WARN" or "FAIL" at s, with a space or the end behind it.
static dm_status read_status(const char *s)
{
    for (dm_status st = ST_PASS; st <= ST_FAIL; st++)
        if (!strncmp(s, dm_status_tag(st), 4) && (s[4] == ' ' || !s[4]))
            return st;
    return ST_NONE;
}

// The number at s, -1 when there is none.
static int read_count(const char *s)
{
    char *end;
    const long v = strtol(s, &end, 10);
    return end != s && !*end && v >= 0 && v <= 9999 ? (int)v : -1;
}

static bool read_line(const char *s, dm_hist_entry *e)
{
    memset(e, 0, sizeof(*e));
    e->bad_blocks = -1;
    if (!read_field(&s, ',', e->when, sizeof(e->when)) || !read_field(&s, ',', e->check, sizeof(e->check)))
        return false;
    while (e->n < DM_HIST_PARTS)
    {
        s += strspn(s, " ");
        if (!read_field(&s, '=', e->part[e->n].id, sizeof(e->part[0].id)))
            break;
        if (!strcmp(e->part[e->n].id, "badblocks"))
        {
            e->bad_blocks = read_count(s);
            break;
        }
        dm_status st = read_status(s);
        if (st == ST_NONE)
            break;
        e->part[e->n++].status = (uint8_t)st;
        s += 4;
    }
    return e->n > 0; // the first line of the file has no parts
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

dm_status dm_hist_part(const dm_hist_entry *e, const char *id)
{
    for (int i = 0; i < e->n; i++)
        if (!strcmp(e->part[i].id, id))
            return (dm_status)e->part[i].status;
    return ST_NONE;
}

dm_counts dm_hist_counts(const dm_hist_entry *e)
{
    dm_counts c = { 0, 0, 0 };
    for (int i = 0; i < e->n; i++)
    {
        if (e->part[i].status == ST_FAIL)
            c.bad++;
        else if (e->part[i].status == ST_WARN)
            c.look++;
        else
            c.good++;
    }
    return c;
}
