// DS Medic - the tools list (tools.txt), install paths, and downloads that are
// checked before they replace anything.
// SPDX-License-Identifier: MIT
#include "tools.h"

#include <stdio.h>
#include <stdlib.h>

// ---------------------------------------------------------------------------
// small helpers

static char lower(char c)
{
    return (c >= 'A' && c <= 'Z') ? (char)(c - 'A' + 'a') : c;
}

// Case-insensitive search for n (length nl) in h.
static bool ci_has(const char *h, const char *n, size_t nl)
{
    if (!nl)
        return false;
    for (; *h; h++)
    {
        size_t i = 0;
        while (i < nl && h[i] && lower(h[i]) == lower(n[i]))
            i++;
        if (i == nl)
            return true;
    }
    return false;
}

static bool ci_prefix(const char *s, const char *p)
{
    while (*p)
    {
        if (lower(*s) != lower(*p))
            return false;
        s++;
        p++;
    }
    return true;
}

static bool plain_char(char c)
{
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '.' || c == '_' ||
           c == '-' || c == '+' || c == '/';
}

// Every '/'-separated part is a plain name that does not start with a dot.
static bool parts_ok(const char *p)
{
    if (!*p)
        return false;
    const char *part = p;
    for (const char *c = p;; c++)
    {
        if (*c && !plain_char(*c))
            return false;
        if (*c == '/' || *c == '\0')
        {
            size_t n = (size_t)(c - part);
            if (n == 0 || part[0] == '.')
                return false;
            if (!*c)
                break;
            part = c + 1;
        }
    }
    return true;
}

bool dm_tool_file_ok(const char *file)
{
    size_t n = strlen(file);
    return n > 0 && n < sizeof(((dm_tool *)0)->file) && file[0] != '/' && parts_ok(file);
}

bool dm_tool_path_ok(const char *p)
{
    // DS Medic's own data, and the folders hiyaCFW keeps its SD NAND in.
    static const char *const k_off_limits[] = { "dsmedic", "sys",     "title",  "ticket", "shared1",
                                                "shared2", "import",  "tmp",    "progress" };
    size_t n = strlen(p);
    if (n < 2 || n >= sizeof(((dm_tool *)0)->install) || p[0] != '/' || !parts_ok(p + 1))
        return false;
    for (size_t i = 0; i < DM_ARRAY_LEN(k_off_limits); i++)
    {
        size_t l = strlen(k_off_limits[i]);
        if (ci_prefix(p + 1, k_off_limits[i]) && (p[1 + l] == '/' || p[1 + l] == '\0'))
            return false;
    }
    return true;
}

bool dm_tool_url_ok(const char *url)
{
    if (strncmp(url, "https://", 8) || !url[8] || url[8] == '/' || strlen(url) >= sizeof(((dm_tool *)0)->url))
        return false;
    for (const char *c = url; *c; c++)
        if ((unsigned char)*c <= 0x20 || (unsigned char)*c >= 0x7F || strchr("\"<>\\^`{|}", *c))
            return false;
    return true;
}

void dm_tool_size(char *out, size_t len, uint32_t bytes)
{
    if (bytes >= 1024u * 1024u)
    {
        // to the nearest tenth
        uint32_t tenths = (uint32_t)(((uint64_t)bytes * 10u + 512u * 1024u) / (1024u * 1024u));
        snprintf(out, len, "%lu.%lu MB", (unsigned long)(tenths / 10u), (unsigned long)(tenths % 10u));
    }
    else
        snprintf(out, len, "%lu KB", (unsigned long)((bytes + 1023u) / 1024u));
}

// ---------------------------------------------------------------------------
// tools.txt

static int hexval(char c)
{
    if (c >= '0' && c <= '9')
        return c - '0';
    c = lower(c);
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

// ---------------------------------------------------------------------------
// where a tool can go

dm_tool_verdict dm_tool_check(const dm_tool *t, const dm_tool_env *env, char *why, size_t len)
{
    why[0] = 0;
    const char *model = env->model && env->model[0] ? env->model : "this console";
    switch (t->console)
    {
        case DM_TC_DSI:
            if (env->is_3ds)
            {
                snprintf(why, len, "%s is for the DSi and DSi XL only and must never be used on a 3DS.", t->name);
                return DM_TOOL_NOT_ON_3DS;
            }
            if (!env->dsi_family)
            {
                snprintf(why, len, "%s is for the DSi and DSi XL only. This console is a %s.", t->name, model);
                return DM_TOOL_WRONG_CONSOLE;
            }
            break;
        case DM_TC_DSI_FAMILY:
            if (!env->dsi_family)
            {
                snprintf(why, len, "%s is for the DSi and 3DS family only. This console is a %s.", t->name, model);
                return DM_TOOL_WRONG_CONSOLE;
            }
            break;
        case DM_TC_DS:
            if (env->dsi_family)
            {
                snprintf(why, len, "%s is for the DS and DS Lite only. This console is a %s.", t->name, model);
                return DM_TOOL_WRONG_CONSOLE;
            }
            break;
        default:
            break;
    }
    bool link = t->url[0] != 0; // nothing for DS Medic to put on this card
    if (!env->has_storage && !link)
    {
        snprintf(why, len, "DS Medic has no card it can write to right now.");
        return DM_TOOL_NO_STORAGE;
    }
    const char *here = env->storage_name && env->storage_name[0] ? env->storage_name : "another card";
    if (t->where == DM_TW_SD && !env->on_dsi_sd)
    {
        if (link)
            snprintf(why, len, "%s goes on the DSi's own SD card, and DS Medic is running from %s.", t->name, here);
        else if (env->dsi_family && !env->is_3ds)
            snprintf(why, len,
                     "%s goes on the DSi's own SD card, which DS Medic can't reach while running from %s.\n\nUse a "
                     "supported card: the DSi's SD card, with DS Medic's TWiLight Menu++ build. Or save it on this "
                     "card and copy it over with a PC.",
                     t->name, here);
        else
            snprintf(why, len,
                     "%s goes on a DSi's SD card. A %s has no SD card slot: save it on this card and copy it to the "
                     "DSi's SD card with a PC.",
                     t->name, model);
        return DM_TOOL_NEEDS_DSI_SD;
    }
    char cards[48] = "";
    if (t->card[0])
    {
        // "DSpico|Ace3DS" -> "DSpico or Ace3DS"
        size_t w = 0;
        for (const char *c = t->card; *c && w + 4 < sizeof(cards); c++)
        {
            if (*c == '|')
            {
                while (w && cards[w - 1] == ' ')
                    w--;
                w += (size_t)snprintf(cards + w, sizeof(cards) - w, " or ");
                while (c[1] == ' ')
                    c++;
            }
            else
                cards[w++] = *c;
        }
        cards[w < sizeof(cards) ? w : sizeof(cards) - 1] = 0;
    }
    if (t->where == DM_TW_CARD && env->on_dsi_sd)
    {
        if (link)
            snprintf(why, len, "%s goes on a flashcart's microSD card%s%s%s, not on the DSi's SD card.", t->name,
                     cards[0] ? " (" : "", cards, cards[0] ? ")" : "");
        else
            snprintf(why, len,
                     "%s goes on a flashcart's microSD card, not the DSi's SD card.\n\nUse a supported card: %s%s, "
                     "with DS Medic's %s build. Or save it on this card and copy it over with a PC.",
                     t->name, cards[0] ? "a " : "a flashcart", cards, strstr(cards, "DSpico") ? "DSpico" : "Flashcart");
        return DM_TOOL_NEEDS_CARD;
    }
    if (t->card[0] && !env->on_dsi_sd)
    {
        bool match = false;
        const char *p = t->card;
        while (*p && !match)
        {
            const char *bar = strchr(p, '|');
            const char *a = p, *b = bar ? bar : p + strlen(p);
            while (a < b && *a == ' ')
                a++;
            while (b > a && b[-1] == ' ')
                b--;
            match = b > a && env->storage_name && ci_has(env->storage_name, a, (size_t)(b - a));
            if (!bar)
                break;
            p = bar + 1;
        }
        if (!match)
        {
            if (link)
                snprintf(why, len, "%s is for a %s only, and DS Medic is running from %s.", t->name, cards, here);
            else
                snprintf(why, len,
                         "%s is for a %s only, and DS Medic is running from %s.\n\nUse a supported card: a %s. Or save "
                         "it on this card and copy it over with a PC.",
                         t->name, cards, here, cards);
            return DM_TOOL_NEEDS_CARD;
        }
    }
    return DM_TOOL_OK;
}

bool dm_tool_fixes_line(const dm_tool *t, const char *line)
{
    if (t->install[0] && strstr(line, t->install))
        return true;
    const char *p = t->fixes;
    while (*p)
    {
        const char *bar = strchr(p, '|');
        const char *e = bar ? bar : p + strlen(p);
        const char *a = p, *b = e;
        while (a < b && (*a == ' ' || *a == '\t'))
            a++;
        while (b > a && (b[-1] == ' ' || b[-1] == '\t'))
            b--;
        if (b > a && ci_has(line, a, (size_t)(b - a)))
            return true;
        if (!bar)
            break;
        p = bar + 1;
    }
    return false;
}

// ---------------------------------------------------------------------------
// downloads

void dm_dl_init(dm_dl *d, uint32_t limit, dm_http_body_fn write, void *ctx)
{
    memset(d, 0, sizeof(*d));
    dm_http_in_init(&d->http);
    d->limit = limit;
    d->write = write;
    d->ctx = ctx;
    dm_sha1_init(&d->sha);
}

// What the head of the answer says is wrong.
static bool head_ok(dm_dl *d)
{
    int st = d->http.status;
    if (st == 404)
        d->error = "The server does not have it (error 404)";
    else if (st == 429)
        d->error = "Too many downloads from your connection for now. Try again in a few minutes";
    else if (dm_http_on_the_way(st))
        d->error = dm_http_on_the_way(st);
    else if (st == 502 || st == 503)
        d->error = "The server cannot give it out right now. Try again later";
    else if (st != 200)
        d->error = "The server answered with an error";
    else if (d->http.content_length > (long)d->limit)
        d->error = "The file is bigger than the list says";
    return !d->error;
}

static bool dl_body(void *ctx, const void *data, uint32_t len)
{
    dm_dl *d = ctx;
    if (!head_ok(d))
        return false;
    if (len > d->limit - d->http.body)
    {
        d->error = "The file is bigger than the list says";
        return false;
    }
    dm_sha1_update(&d->sha, data, len);
    return !d->write || d->write(d->ctx, data, len);
}

bool dm_dl_feed(dm_dl *d, const void *data, uint32_t len)
{
    if (d->error)
        return false;
    bool more = dm_http_in_feed(&d->http, data, len, dl_body, d);
    if (!d->error)
        d->error = d->http.error; // NULL when it is complete
    return more;
}

bool dm_dl_finish(dm_dl *d, uint8_t sha1[20])
{
    dm_sha1_final(&d->sha, sha1);
    if (!d->error && d->http.head_done && !d->http.error)
        head_ok(d);
    if (!d->error && !dm_http_in_finish(&d->http))
        d->error = d->http.error;
    return !d->error;
}
