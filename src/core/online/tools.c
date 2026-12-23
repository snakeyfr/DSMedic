// DS Medic - reads the server's list of tools (tools.txt). tools.h has the
// format.
// SPDX-License-Identifier: MIT
#include "tools.h"
#include "hash.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int hexval(char c)
{
    if (c >= '0' && c <= '9')
        return c - '0';
    c = dm_lower(c);
    if (c >= 'a' && c <= 'f')
        return c - 'a' + 10;
    return -1;
}

bool dm_sha1_from_hex(const char *v, uint8_t out[20])
{
    if (strlen(v) != 40)
        return false;
    for (int i = 0; i < 20; i++)
    {
        int h = hexval(v[2 * i]), l = hexval(v[2 * i + 1]);
        if (h < 0 || l < 0)
            return false;
        out[i] = (uint8_t)(h << 4 | l);
    }
    return true;
}

static bool id_ok(const char *s)
{
    if (!*s)
        return false;
    for (; *s; s++)
        if (!((*s >= 'a' && *s <= 'z') || (*s >= 'A' && *s <= 'Z') || (*s >= '0' && *s <= '9') || *s == '-' ||
              *s == '_'))
            return false;
    return true;
}

static void append(char *dst, size_t cap, const char *v)
{
    size_t n = strlen(dst);
    if (n && n + 1 < cap)
    {
        dst[n++] = ' ';
        dst[n] = 0;
    }
    dm_strlcpy(dst + n, v, cap - n);
}

typedef struct
{
    dm_tool t;
    bool link; // a [link] block
    bool has_size, has_sha1;
    int nand; // -1: not given
    char err[80];
} tool_draft;

static void draft_error(tool_draft *d, const char *what)
{
    if (!d->err[0])
        snprintf(d->err, sizeof(d->err), "%s: %s", d->t.id[0] ? d->t.id : d->link ? "a link" : "a tool", what);
}

static void draft_key(tool_draft *d, const char *k, const char *v)
{
    dm_tool *t = &d->t;
    if (!strcmp(k, "id"))
    {
        if (!id_ok(v) || strlen(v) >= sizeof(t->id))
            draft_error(d, "bad id");
        dm_strlcpy(t->id, v, sizeof(t->id));
    }
    else if (!strcmp(k, "name"))
        dm_strlcpy(t->name, v, sizeof(t->name));
    else if (!strcmp(k, "version"))
        dm_strlcpy(t->version, v, sizeof(t->version));
    else if (!strcmp(k, "url"))
    {
        if (!d->link)
            return; // only links have one
        if (!dm_tool_url_ok(v))
            draft_error(d, "bad url");
        dm_strlcpy(t->url, v, sizeof(t->url));
    }
    else if (!strcmp(k, "file"))
    {
        if (!dm_tool_file_ok(v))
            draft_error(d, "bad file name");
        dm_strlcpy(t->file, v, sizeof(t->file));
    }
    else if (!strcmp(k, "install"))
    {
        if (!dm_tool_path_ok(v))
            draft_error(d, "install path not allowed");
        dm_strlcpy(t->install, v, sizeof(t->install));
    }
    else if (!strcmp(k, "size"))
    {
        char *end;
        unsigned long n = strtoul(v, &end, 10);
        if (*end || !*v || n == 0 || n > DM_TOOL_MAX_SIZE)
            draft_error(d, "bad size");
        t->size = (uint32_t)n;
        d->has_size = true;
    }
    else if (!strcmp(k, "sha1"))
    {
        if (!dm_sha1_from_hex(v, t->sha1))
            draft_error(d, "bad sha1");
        else
            d->has_sha1 = true;
    }
    else if (!strcmp(k, "where"))
    {
        if (!strcmp(v, "any"))
            t->where = DM_TW_ANY;
        else if (!strcmp(v, "sd"))
            t->where = DM_TW_SD;
        else if (!strcmp(v, "card"))
            t->where = DM_TW_CARD;
        else
            draft_error(d, "where must be any, sd or card");
    }
    else if (!strcmp(k, "console"))
    {
        if (!strcmp(v, "any"))
            t->console = DM_TC_ANY;
        else if (!strcmp(v, "dsi"))
            t->console = DM_TC_DSI;
        else if (!strcmp(v, "dsi-family"))
            t->console = DM_TC_DSI_FAMILY;
        else if (!strcmp(v, "ds"))
            t->console = DM_TC_DS;
        else
            draft_error(d, "console must be any, dsi, dsi-family or ds");
    }
    else if (!strcmp(k, "kind"))
    {
        if (!strcmp(v, "installer"))
            t->installer = true;
        else if (strcmp(v, "file") != 0)
            draft_error(d, "kind must be file or installer");
    }
    else if (!strcmp(k, "fixes"))
        dm_strlcpy(t->fixes, v, sizeof(t->fixes));
    else if (!strcmp(k, "nand"))
    {
        if (!strcmp(v, "yes"))
            d->nand = 1;
        else if (!strcmp(v, "no"))
            d->nand = 0;
        else
            draft_error(d, "nand must be yes or no");
    }
    else if (!strcmp(k, "card"))
    {
        dm_strlcpy(t->card, v, sizeof(t->card));
        t->where = DM_TW_CARD;
    }
    else if (!strcmp(k, "about"))
        append(t->about, sizeof(t->about), v);
    else if (!strcmp(k, "note"))
        append(t->note, sizeof(t->note), v);
    // unknown keys are ignored: newer lists may add some
}

static void draft_end(dm_tools *out, tool_draft *d, bool *open)
{
    if (!*open)
        return;
    *open = false;
    if (!d->err[0])
    {
        if (!d->t.id[0])
            draft_error(d, "no id");
        else if (!d->t.name[0])
            draft_error(d, "no name");
        else if (d->link)
        {
            if (!d->t.url[0])
                draft_error(d, "no url");
        }
        else if (!d->t.file[0])
            draft_error(d, "no file");
        else if (!d->t.install[0])
            draft_error(d, "no install path");
        else if (!d->has_size)
            draft_error(d, "no size");
        else if (!d->has_sha1)
            draft_error(d, "no sha1");
    }
    if (d->t.card[0])
        d->t.where = DM_TW_CARD; // whatever order the keys came in
    // unless the list says, an installer for the DSi is taken to write the NAND
    d->t.writes_nand = d->nand >= 0 ? d->nand == 1 : (d->t.installer && d->t.console == DM_TC_DSI);
    if (d->err[0] || out->n >= DM_TOOLS_MAX)
    {
        if (!out->first_error[0])
            dm_strlcpy(out->first_error, d->err[0] ? d->err : "too many tools", sizeof(out->first_error));
        out->skipped++;
        return;
    }
    out->t[out->n++] = d->t;
}

static char *trim(char *s)
{
    while (*s == ' ' || *s == '\t')
        s++;
    size_t n = strlen(s);
    while (n && (s[n - 1] == ' ' || s[n - 1] == '\t' || s[n - 1] == '\r'))
        s[--n] = 0;
    return s;
}

int dm_tools_parse(dm_tools *out, const char *text, size_t len)
{
    memset(out, 0, sizeof(*out));
    static tool_draft d;
    bool open = false, in_head = false;
    size_t pos = 0;
    char line[256];
    while (pos < len)
    {
        size_t e = pos;
        while (e < len && text[e] != '\n')
            e++;
        size_t n = e - pos;
        if (n >= sizeof(line))
            n = sizeof(line) - 1;
        memcpy(line, text + pos, n);
        line[n] = 0;
        pos = e + 1;
        char *l = trim(line);
        if (!*l || *l == ';' || *l == '#')
            continue;
        if (*l == '[')
        {
            draft_end(out, &d, &open);
            in_head = !strcmp(l, "[tools]");
            bool link = !strcmp(l, "[link]");
            if (link || !strcmp(l, "[tool]"))
            {
                memset(&d, 0, sizeof(d));
                d.link = link;
                d.nand = -1;
                open = true;
            }
            continue;
        }
        char *eq = strchr(l, '=');
        if (!eq)
            continue;
        *eq = 0;
        char *k = trim(l), *v = trim(eq + 1);
        if (open)
            draft_key(&d, k, v);
        else if (in_head && !strcmp(k, "updated"))
            dm_strlcpy(out->updated, v, sizeof(out->updated));
    }
    draft_end(out, &d, &open);
    return out->n;
}
