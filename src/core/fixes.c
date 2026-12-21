// DS Medic - fixes list parser and matcher (format in fixes.h).
// SPDX-License-Identifier: MIT
#include "fixes.h"

#include <stdbool.h>
#include <string.h>

#include "dm_common.h"

static int lower(int c)
{
    return c >= 'A' && c <= 'Z' ? c + 32 : c;
}

static bool same_word(const char *a, size_t alen, const char *word)
{
    size_t n = strlen(word);
    if (alen != n)
        return false;
    for (size_t i = 0; i < n; i++)
        if (lower((unsigned char)a[i]) != lower((unsigned char)word[i]))
            return false;
    return true;
}

static void trim(const char **a, const char **b)
{
    while (*a < *b && (**a == ' ' || **a == '\t'))
        (*a)++;
    while (*b > *a && ((*b)[-1] == ' ' || (*b)[-1] == '\t' || (*b)[-1] == '\r'))
        (*b)--;
}

// Characters the DS font can show: ASCII, with common UTF-8 punctuation
// turned into ASCII and anything else into '?'. "\n" becomes a line break.
static size_t put_char(char *dst, size_t w, size_t cap, char c)
{
    if (w + 1 < cap)
        dst[w++] = c;
    return w;
}

static size_t clean_append(char *dst, size_t w, size_t cap, const char *s, const char *e, bool *clipped)
{
    while (s < e)
    {
        if (w + 1 >= cap)
        {
            *clipped = true; // no room left
            break;
        }
        unsigned char c = (unsigned char)*s;
        if (c == '\\' && s + 1 < e && s[1] == 'n')
        {
            while (w > 0 && dst[w - 1] == ' ')
                w--; // no space before a line break
            w = put_char(dst, w, cap, '\n');
            s += 2;
        }
        else if (c < 0x80)
        {
            w = put_char(dst, w, cap, c < 0x20 || c == 0x7F ? ' ' : (char)c);
            s++;
        }
        else
        {
            // one UTF-8 sequence
            int len = c >= 0xF0 ? 4 : c >= 0xE0 ? 3 : c >= 0xC0 ? 2 : 1;
            uint32_t cp = 0;
            if (len > 1 && s + len <= e)
            {
                cp = c & (0x7F >> len);
                for (int i = 1; i < len; i++)
                    cp = (cp << 6) | ((unsigned char)s[i] & 0x3F);
            }
            const char *rep = "?";
            if (cp == 0x2018 || cp == 0x2019)
                rep = "'";
            else if (cp == 0x201C || cp == 0x201D)
                rep = "\"";
            else if (cp == 0x2013 || cp == 0x2014)
                rep = "-";
            else if (cp == 0x2026)
                rep = "...";
            else if (cp == 0xA0)
                rep = " ";
            for (; *rep; rep++)
                w = put_char(dst, w, cap, *rep);
            s += len > 1 && s + len <= e ? len : 1;
        }
    }
    dst[w] = 0;
    return w;
}

// Copies a value; too long ends in "..." at a word break. true = it was cut.
static bool set_value(char *dst, size_t cap, const char *s, const char *e, bool append)
{
    size_t w = append ? strlen(dst) : 0;
    if (append && w > 0 && dst[w - 1] != '\n' && s < e)
        w = put_char(dst, w, cap, ' ');
    bool clipped = false;
    w = clean_append(dst, w, cap, s, e, &clipped);
    if (clipped && cap > 8)
    {
        size_t cut = w > cap - 4 ? cap - 4 : w;
        size_t keep = cut;
        while (keep > cut / 2 && dst[keep] != ' ' && dst[keep] != '\n')
            keep--;
        if (keep > cut / 2)
            cut = keep;
        while (cut > 0 && (dst[cut - 1] == ' ' || dst[cut - 1] == '\n'))
            cut--;
        memcpy(dst + cut, "...", 4);
    }
    return clipped;
}

static uint8_t parse_status(const char *s, const char *e)
{
    uint8_t m = 0;
    while (s < e)
    {
        while (s < e && (*s == ' ' || *s == ',' || *s == '|' || *s == '\t'))
            s++;
        const char *t = s;
        while (s < e && *s != ' ' && *s != ',' && *s != '|' && *s != '\t')
            s++;
        size_t n = (size_t)(s - t);
        if (!n)
            continue;
        if (same_word(t, n, "pass"))
            m |= 1u << ST_PASS;
        else if (same_word(t, n, "info"))
            m |= 1u << ST_INFO;
        else if (same_word(t, n, "warn"))
            m |= 1u << ST_WARN;
        else if (same_word(t, n, "fail"))
            m |= 1u << ST_FAIL;
        else if (same_word(t, n, "any") || same_word(t, n, "*"))
            m |= (1u << ST_PASS) | (1u << ST_INFO) | (1u << ST_WARN) | (1u << ST_FAIL);
    }
    return m;
}

enum
{
    BLK_NONE,
    BLK_FIXES,
    BLK_FIX,
    BLK_OTHER
};

static void fix_reset(dm_fix *f)
{
    memset(f, 0, sizeof(*f));
    strcpy(f->section, "*");
    f->status_mask = (1u << ST_WARN) | (1u << ST_FAIL);
}

static int fix_commit(dm_fixes *fx, const dm_fix *f, int blk)
{
    if (blk != BLK_FIX || !f->title[0] || !f->text[0] || fx->n >= DM_FIX_MAX)
        return 0;
    fx->f[fx->n++] = *f;
    return 1;
}

int dm_fixes_parse(dm_fixes *fx, const char *text, size_t len)
{
    if (!fx || !text)
        return 0;
    if (fx->n < 0 || fx->n > DM_FIX_MAX)
        fx->n = 0;
    const char *p = text, *end = text + len;
    // a UTF-8 byte order mark
    if (len >= 3 && (unsigned char)p[0] == 0xEF && (unsigned char)p[1] == 0xBB && (unsigned char)p[2] == 0xBF)
        p += 3;
    dm_fix cur;
    fix_reset(&cur);
    int blk = BLK_NONE, added = 0;
    bool text_set = false, text_full = false;
    char updated[16] = "";
    while (p < end && *p)
    {
        const char *ls = p;
        while (p < end && *p && *p != '\n')
            p++;
        const char *le = p;
        if (p < end && *p == '\n')
            p++;
        trim(&ls, &le);
        if (ls == le || *ls == ';' || *ls == '#')
            continue;
        if (*ls == '[')
        {
            added += fix_commit(fx, &cur, blk);
            fix_reset(&cur);
            text_set = text_full = false;
            const char *a = ls + 1, *b = le;
            if (b > a && b[-1] == ']')
                b--;
            trim(&a, &b);
            size_t n = (size_t)(b - a);
            blk = same_word(a, n, "fix") ? BLK_FIX : same_word(a, n, "fixes") ? BLK_FIXES : BLK_OTHER;
            continue;
        }
        const char *eq = memchr(ls, '=', (size_t)(le - ls));
        if (!eq)
            continue;
        const char *ka = ls, *kb = eq, *va = eq + 1, *vb = le;
        trim(&ka, &kb);
        trim(&va, &vb);
        size_t kn = (size_t)(kb - ka);
        if (blk == BLK_FIXES && same_word(ka, kn, "updated"))
        {
            bool clipped = false;
            clean_append(updated, 0, sizeof(updated), va, vb, &clipped);
        }
        if (blk != BLK_FIX)
            continue;
        if (same_word(ka, kn, "section"))
        {
            size_t n = (size_t)(vb - va);
            if (n == 0 || same_word(va, n, "any"))
                strcpy(cur.section, "*");
            else
            {
                n = n < sizeof(cur.section) - 1 ? n : sizeof(cur.section) - 1;
                for (size_t i = 0; i < n; i++)
                    cur.section[i] = (char)lower((unsigned char)va[i]);
                cur.section[n] = 0;
            }
        }
        else if (same_word(ka, kn, "status"))
        {
            uint8_t m = parse_status(va, vb);
            if (m)
                cur.status_mask = m;
        }
        else if (same_word(ka, kn, "contains"))
            set_value(cur.contains, sizeof(cur.contains), va, vb, false);
        else if (same_word(ka, kn, "title"))
            set_value(cur.title, sizeof(cur.title), va, vb, false);
        else if (same_word(ka, kn, "text") && !text_full)
        {
            text_full = set_value(cur.text, sizeof(cur.text), va, vb, text_set);
            text_set = true;
        }
    }
    added += fix_commit(fx, &cur, blk);
    if (added && !fx->updated[0] && updated[0])
        dm_strlcpy(fx->updated, updated, sizeof(fx->updated));
    return added;
}

// Case-insensitive search for needle[0..nlen) in hay.
static bool has_text(const char *hay, const char *needle, size_t nlen)
{
    for (; *hay; hay++)
    {
        size_t i = 0;
        while (i < nlen && hay[i] && lower((unsigned char)hay[i]) == lower((unsigned char)needle[i]))
            i++;
        if (i == nlen)
            return true;
    }
    return false;
}

static bool match_contains(const char *contains, const char *line)
{
    const char *p = contains;
    for (;;)
    {
        const char *bar = strchr(p, '|');
        const char *a = p, *b = bar ? bar : p + strlen(p);
        trim(&a, &b);
        if (b > a && has_text(line, a, (size_t)(b - a)))
            return true;
        if (!bar)
            return false;
        p = bar + 1;
    }
}

const dm_fix *dm_fixes_find(const dm_fixes *fx, const char *section, dm_status st, const char *line)
{
    if (!fx || (unsigned)st > ST_FAIL)
        return NULL;
    if (!line)
        line = "";
    const dm_fix *best = NULL;
    int best_score = -1;
    for (int i = 0; i < fx->n && i < DM_FIX_MAX; i++)
    {
        const dm_fix *f = &fx->f[i];
        if (!(f->status_mask & (1u << st)))
            continue;
        bool any = strcmp(f->section, "*") == 0;
        if (!any && (!section || strcmp(f->section, section) != 0))
            continue;
        if (f->contains[0] && !match_contains(f->contains, line))
            continue;
        int score = (f->contains[0] ? 2 : 0) + (any ? 0 : 1);
        if (score > best_score)
        {
            best = f;
            best_score = score;
        }
    }
    return best;
}
