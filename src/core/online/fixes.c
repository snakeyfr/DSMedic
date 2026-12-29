// DS Medic - fixes list parser and matcher (format in fixes.h).
// SPDX-License-Identifier: MIT
#include "fixes.h"

#include <stdbool.h>
#include <string.h>

#include "dm_common.h"
#include "textlist.h"

static bool same_word(const char *a, size_t alen, const char *word)
{
    size_t i = 0;
    while (i < alen && word[i] && dm_lower(a[i]) == dm_lower(word[i]))
        i++;
    return i == alen && !word[i];
}

static uint8_t parse_status(const char *s)
{
    static const char gaps[] = " ,|\t";
    static const struct
    {
        const char *word;
        uint8_t mask;
    } k_words[] = {
        { "pass", 1u << ST_PASS }, { "info", 1u << ST_INFO },
        { "warn", 1u << ST_WARN }, { "fail", 1u << ST_FAIL },
        { "any", 1u << ST_PASS | 1u << ST_INFO | 1u << ST_WARN | 1u << ST_FAIL },
        { "*", 1u << ST_PASS | 1u << ST_INFO | 1u << ST_WARN | 1u << ST_FAIL },
    };
    uint8_t m = 0;
    for (s += strspn(s, gaps); *s; s += strspn(s, gaps))
    {
        size_t n = strcspn(s, gaps);
        for (size_t i = 0; i < sizeof(k_words) / sizeof(k_words[0]); i++)
            if (same_word(s, n, k_words[i].word))
                m |= k_words[i].mask;
        s += n;
    }
    return m;
}

enum
{
    BLK_NONE,
    BLK_FIXES,
    BLK_FIX,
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

// One line of a [fix] block. full: its text is as long as it can get.
static void fix_key(dm_fix *f, const char *key, const char *v, bool *full)
{
    if (!strcmp(key, "section"))
    {
        dm_strlcpy(f->section, *v && !same_word(v, strlen(v), "any") ? v : "*", sizeof(f->section));
        for (char *c = f->section; *c; c++)
            *c = dm_lower(*c);
    }
    else if (!strcmp(key, "status"))
    {
        uint8_t m = parse_status(v);
        if (m)
            f->status_mask = m;
    }
    else if (!strcmp(key, "contains"))
        dm_textlist_line(f->contains, sizeof(f->contains), v);
    else if (!strcmp(key, "title"))
        dm_textlist_line(f->title, sizeof(f->title), v);
    else if (!strcmp(key, "text"))
        dm_textlist_add(f->text, sizeof(f->text), v, full);
}

int dm_fixes_parse(dm_fixes *fx, const char *text, size_t len)
{
    if (!fx || !text)
        return 0;
    if (fx->n < 0 || fx->n > DM_FIX_MAX)
        fx->n = 0;
    dm_textlist l;
    dm_textlist_open(&l, text, len);
    dm_fix cur;
    fix_reset(&cur);
    int blk = BLK_NONE, added = 0;
    bool full = false;
    char updated[16] = "";
    while (dm_textlist_next(&l))
    {
        if (!l.value) // a new block
        {
            added += fix_commit(fx, &cur, blk);
            fix_reset(&cur);
            full = false;
            blk = !strcmp(l.key, "fix") ? BLK_FIX : !strcmp(l.key, "fixes") ? BLK_FIXES : BLK_NONE;
        }
        else if (blk == BLK_FIX)
            fix_key(&cur, l.key, l.value, &full);
        else if (blk == BLK_FIXES && !strcmp(l.key, "updated"))
            dm_textlist_line(updated, sizeof(updated), l.value);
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
        while (i < nlen && hay[i] && dm_lower(hay[i]) == dm_lower(needle[i]))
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
        const char *a = p + strspn(p, " \t"), *b = bar ? bar : p + strlen(p);
        while (b > a && (b[-1] == ' ' || b[-1] == '\t'))
            b--;
        if (b > a && has_text(line, a, (size_t)(b - a)))
            return true;
        if (!bar)
            return false;
        p = bar + 1;
    }
}

// Up to version 1.5, three tests shared the section "extra". The list on the server is also for those versions.
static bool same_section(const char *in_list, const char *section)
{
    if (!strcmp(in_list, "extra"))
        return !strcmp(section, "extra") || !strcmp(section, "drift") || !strcmp(section, "loop") ||
               !strcmp(section, "hinge");
    return !strcmp(in_list, section);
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
        if (!any && (!section || !same_section(f->section, section)))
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
