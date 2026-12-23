// DS Medic - Check for Updates: update.txt and version numbers.
// SPDX-License-Identifier: MIT
#include "update.h"

#include <stdio.h>
#include <stdlib.h>

#include "tools.h"

// ---------------------------------------------------------------------------
// version numbers

// Reads up to 4 numbers between dots. false: not a version number.
static bool version_parts(const char *v, uint32_t p[4])
{
    memset(p, 0, 4 * sizeof(uint32_t));
    int n = 0;
    const char *s = v;
    for (;;)
    {
        int digits = 0;
        uint32_t x = 0;
        while (*s >= '0' && *s <= '9')
        {
            if (++digits > 4)
                return false;
            x = x * 10 + (uint32_t)(*s++ - '0');
        }
        if (!digits || n == 4)
            return false;
        p[n++] = x;
        if (!*s)
            return true;
        if (*s++ != '.')
            return false;
    }
}

bool dm_version_ok(const char *v)
{
    uint32_t p[4];
    return v && version_parts(v, p);
}

int dm_version_cmp(const char *a, const char *b)
{
    uint32_t pa[4], pb[4];
    bool oa = a && version_parts(a, pa), ob = b && version_parts(b, pb);
    if (!oa || !ob)
        return oa - ob; // a valid number is newer than none
    for (int i = 0; i < 4; i++)
        if (pa[i] != pb[i])
            return pa[i] < pb[i] ? -1 : 1;
    return 0;
}

// ---------------------------------------------------------------------------
// update.txt

static char *trim(char *s)
{
    while (*s == ' ' || *s == '\t')
        s++;
    size_t n = strlen(s);
    while (n && (s[n - 1] == ' ' || s[n - 1] == '\t' || s[n - 1] == '\r'))
        s[--n] = 0;
    return s;
}

// Copies text that is shown on the console: printable ASCII only.
static void copy_shown(char *dst, size_t cap, const char *v)
{
    size_t n = 0;
    for (; *v && n + 1 < cap; v++)
        if ((unsigned char)*v >= 0x20 && (unsigned char)*v < 0x7F)
            dst[n++] = *v;
    dst[n] = 0;
}

typedef struct
{
    dm_update_file f;
    bool open, has_size, has_sha1;
    char err[80];
} file_draft;

static void file_error(file_draft *d, const char *what)
{
    if (!d->err[0])
        dm_strlcpy(d->err, what, sizeof(d->err));
}

static void file_key(file_draft *d, const char *k, const char *v)
{
    if (!strcmp(k, "edition"))
    {
        if (!strcmp(v, "twl") || !strcmp(v, "dspico") || !strcmp(v, "flashcart"))
            dm_strlcpy(d->f.edition, v, sizeof(d->f.edition));
        else
            file_error(d, "a [file] block names an edition other than twl, dspico or flashcart");
    }
    else if (!strcmp(k, "file"))
    {
        if (strlen(v) < sizeof(d->f.file) && dm_tool_file_ok(v))
            dm_strlcpy(d->f.file, v, sizeof(d->f.file));
        else
            file_error(d, "a [file] block has a file name that is not allowed");
    }
    else if (!strcmp(k, "size"))
    {
        char *end;
        unsigned long n = strtoul(v, &end, 10);
        if (*v >= '0' && *v <= '9' && !*end && n > 0 && n <= DM_UPDATE_MAX_SIZE)
        {
            d->f.size = (uint32_t)n;
            d->has_size = true;
        }
        else
            file_error(d, "a [file] block has a size that is not allowed");
    }
    else if (!strcmp(k, "sha1"))
    {
        if (dm_sha1_from_hex(v, d->f.sha1))
            d->has_sha1 = true;
        else
            file_error(d, "a [file] block has a SHA-1 that is not 40 hex digits");
    }
}

static void file_end(dm_update *u, file_draft *d)
{
    if (!d->open)
        return;
    d->open = false;
    if (!d->err[0] && !d->f.edition[0])
        file_error(d, "a [file] block has no edition");
    if (!d->err[0] && !d->f.file[0])
        file_error(d, "a [file] block has no file");
    if (!d->err[0] && !d->has_size)
        file_error(d, "a [file] block has no size");
    if (!d->err[0] && !d->has_sha1)
        file_error(d, "a [file] block has no sha1");
    if (d->err[0])
    {
        if (!u->error[0])
            dm_strlcpy(u->error, d->err, sizeof(u->error));
        return;
    }
    if (u->nfiles < DM_UPDATE_FILES && !dm_update_file_for(u, d->f.edition))
        u->files[u->nfiles++] = d->f;
}

bool dm_update_parse(dm_update *u, const char *text, size_t len)
{
    memset(u, 0, sizeof(*u));
    file_draft d;
    memset(&d, 0, sizeof(d));
    bool head = false, bad_version = false;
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
            file_end(u, &d);
            head = !strcmp(l, "[update]");
            if (!strcmp(l, "[file]"))
            {
                memset(&d, 0, sizeof(d));
                d.open = true;
            }
            continue;
        }
        char *eq = strchr(l, '=');
        if (!eq)
            continue;
        *eq = 0;
        char *k = trim(l), *v = trim(eq + 1);
        if (d.open)
            file_key(&d, k, v);
        else if (head && !strcmp(k, "version"))
        {
            if (strlen(v) < sizeof(u->version) && dm_version_ok(v))
                dm_strlcpy(u->version, v, sizeof(u->version));
            else
                bad_version = true;
        }
        else if (head && !strcmp(k, "date"))
            copy_shown(u->date, sizeof(u->date), v);
        else if (head && !strcmp(k, "test"))
            u->test = !strcmp(v, "yes");
        else if (head && !strcmp(k, "notes") && *v && u->nnotes < DM_UPDATE_NOTES)
            copy_shown(u->notes[u->nnotes++], sizeof(u->notes[0]), v);
    }
    file_end(u, &d);
    if (!u->version[0])
    {
        dm_strlcpy(u->error, bad_version ? "its version is not a version number" : "it has no version",
                   sizeof(u->error));
        return false;
    }
    if (!u->nfiles)
    {
        if (!u->error[0])
            dm_strlcpy(u->error, "it lists no files", sizeof(u->error));
        return false;
    }
    return true;
}

const dm_update_file *dm_update_file_for(const dm_update *u, const char *edition)
{
    for (int i = 0; i < u->nfiles; i++)
        if (!strcmp(u->files[i].edition, edition))
            return &u->files[i];
    return NULL;
}
