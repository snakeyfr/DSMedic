// DS Medic - result model implementation.
// SPDX-License-Identifier: MIT
#include "report.h"
#include "lang.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>

void sec_init(dm_section *s, const char *id, const char *title, int weight)
{
    memset(s, 0, sizeof(*s));
    dm_strlcpy(s->id, id, sizeof(s->id));
    dm_strlcpy(s->title, title, sizeof(s->title));
    s->weight = weight;
    s->score = 100;
    s->scored = true;
}

void sec_clear(dm_section *s)
{
    sec_forget_shown(s);
    for (int i = 0; i < s->nlines; i++)
        free(s->lines[i].text);
    free(s->lines);
    s->lines = NULL;
    s->nlines = 0;
    s->cap = 0;
    s->status = ST_NONE;
    s->score = 100;
    s->scored = true;
    s->ran = false;
    s->skipped = false;
    s->n_pass = s->n_warn = s->n_fail = 0;
    s->summary[0] = '\0';
    s->run_ms = 0;
}

void sec_free(dm_section *s)
{
    sec_clear(s);
}

static char g_shown[480]; // where a line's text in the console's language is made

static char *copy(const char *s)
{
    size_t n = strlen(s) + 1;
    char *t = (char *)malloc(n);
    return t ? memcpy(t, s, n) : NULL;
}

// Adds a line. Its text in the console's language is in g_shown, if there is one.
static dm_line *add_line(dm_section *s, dm_status st, dm_linekind kind, int bar, const char *text)
{
    if (s->nlines == s->cap)
    {
        int ncap = s->cap ? s->cap * 2 : 16;
        dm_line *nl = (dm_line *)realloc(s->lines, (size_t)ncap * sizeof(dm_line));
        if (nl == NULL)
            return NULL;
        s->lines = nl;
        s->cap = ncap;
    }
    char *t = copy(text);
    if (t == NULL)
        return NULL;

    dm_line *l = &s->lines[s->nlines++];
    memset(l, 0, sizeof(*l));
    l->status = (uint8_t)st;
    l->kind = (uint8_t)kind;
    l->bar = (uint8_t)DM_CLAMP(bar, 0, 100);
    l->text = t;
    if (dm_lang_now() != DM_LANG_EN && strcmp(text, g_shown))
        l->shown = copy(g_shown);

    if (st == ST_PASS)
        s->n_pass++;
    else if (st == ST_WARN)
        s->n_warn++;
    else if (st == ST_FAIL)
        s->n_fail++;
    return l;
}

static void sec_push(dm_section *s, dm_status st, dm_linekind kind, int bar, const char *fmt, va_list ap)
{
    char buf[400];
    if (dm_lang_now() != DM_LANG_EN)
    {
        va_list again;
        va_copy(again, ap);
        vsay(g_shown, sizeof(g_shown), fmt, again);
        va_end(again);
    }
    vsay_english(buf, sizeof(buf), fmt, ap);
    add_line(s, st, kind, bar, buf);
}

void sec_add(dm_section *s, dm_status st, dm_linekind kind, const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    sec_push(s, st, kind, 0, fmt, ap);
    va_end(ap);
}

void sec_head(dm_section *s, const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    sec_push(s, ST_NONE, LN_HEAD, 0, fmt, ap);
    va_end(ap);
}

void sec_text(dm_section *s, const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    sec_push(s, ST_NONE, LN_TEXT, 0, fmt, ap);
    va_end(ap);
}

void sec_note(dm_section *s, const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    sec_push(s, ST_NONE, LN_NOTE, 0, fmt, ap);
    va_end(ap);
}

// "key: value" into buf, and in the console's language into g_shown.
static void key_value(char *buf, size_t len, const char *key, const char *fmt, va_list ap)
{
    if (dm_lang_now() != DM_LANG_EN)
    {
        int n = snprintf(g_shown, sizeof(g_shown), "%s: ", tr(key));
        va_list again;
        va_copy(again, ap);
        vsay(g_shown + n, sizeof(g_shown) - (size_t)n, fmt, again);
        va_end(again);
    }
    int n = snprintf(buf, len, "%s: ", key);
    if ((size_t)n < len)
        vsay_english(buf + n, len - (size_t)n, fmt, ap);
}

void sec_kv(dm_section *s, dm_status st, const char *key, const char *fmt, ...)
{
    // Store as "key: value" and remember where the key ends so renderers can
    // align values in a column.
    char buf[256];
    va_list ap;
    va_start(ap, fmt);
    key_value(buf, sizeof(buf), key, fmt, ap);
    va_end(ap);
    dm_line *l = add_line(s, st, LN_KV, 0, buf);
    if (l)
    {
        l->keylen = (uint8_t)DM_CLAMP((int)strlen(key), 0, 255);
        l->shown_keylen = (uint8_t)DM_CLAMP((int)strlen(tr(key)), 0, 255);
    }
}

void sec_set_kv(dm_section *s, const char *key, const char *fmt, ...)
{
    size_t klen = strlen(key);
    for (int i = 0; i < s->nlines; i++)
    {
        dm_line *l = &s->lines[i];
        if (l->kind != LN_KV || l->keylen != klen || strncmp(l->text, key, klen) != 0)
            continue;
        char buf[256];
        va_list ap;
        va_start(ap, fmt);
        key_value(buf, sizeof(buf), key, fmt, ap);
        va_end(ap);
        free(l->shown);
        l->shown = dm_lang_now() != DM_LANG_EN && strcmp(buf, g_shown) ? copy(g_shown) : NULL;
        l->shown_keylen = (uint8_t)DM_CLAMP((int)strlen(tr(key)), 0, 255);
        char *t = copy(buf);
        if (t == NULL)
        {
            memset(l->text + klen + 2, '*', strlen(l->text + klen + 2)); // no memory: the old value must not stay
            return;
        }
        free(l->text);
        l->text = t;
        return;
    }
}

void sec_bar(dm_section *s, dm_status st, int percent, const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    sec_push(s, st, LN_BAR, percent, fmt, ap);
    va_end(ap);
}

void sec_penalty(dm_section *s, int penalty)
{
    if (penalty > 0)
        s->score -= penalty;
}

void sec_unscored(dm_section *s)
{
    s->scored = false;
}

void sec_stopped(dm_section *s, const char *what)
{
    if (s->n_warn + s->n_fail == 0)
    {
        sec_clear(s);
        sec_unscored(s);
    }
    sec_skip(s, "%s", what);
}

void sec_pass(dm_section *s, const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    sec_push(s, ST_PASS, LN_TEXT, 0, fmt, ap);
    va_end(ap);
}

void sec_info(dm_section *s, const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    sec_push(s, ST_INFO, LN_TEXT, 0, fmt, ap);
    va_end(ap);
}

void sec_warn(dm_section *s, int penalty, const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    sec_push(s, ST_WARN, LN_TEXT, 0, fmt, ap);
    va_end(ap);
    sec_penalty(s, penalty);
}

void sec_fail(dm_section *s, int penalty, const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    sec_push(s, ST_FAIL, LN_TEXT, 0, fmt, ap);
    va_end(ap);
    sec_penalty(s, penalty);
}

void sec_skip(dm_section *s, const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    sec_push(s, ST_SKIP, LN_TEXT, 0, fmt, ap);
    va_end(ap);
}

void sec_finish(dm_section *s)
{
    s->ran = true;
    dm_status worst = ST_NONE;
    const dm_line *skipped = NULL; // the first "skipped" line, if nothing else has a result
    bool result = false;
    for (int i = 0; i < s->nlines; i++)
    {
        dm_status st = (dm_status)s->lines[i].status;
        if (st == ST_SKIP && !skipped)
            skipped = &s->lines[i];
        else if (st != ST_SKIP && st != ST_NONE)
            result = true;
        if (st == ST_FAIL)
            worst = ST_FAIL;
        else if (st == ST_WARN && worst != ST_FAIL)
            worst = ST_WARN;
        else if (st == ST_PASS && worst != ST_FAIL && worst != ST_WARN)
            worst = ST_PASS;
        else if ((st == ST_INFO || st == ST_SKIP) && worst == ST_NONE)
            worst = ST_INFO;
    }
    s->status = worst == ST_NONE ? ST_INFO : worst;
    s->skipped = skipped && !result;
    if (!s->scored)
    {
        s->score = -1;
    }
    else
    {
        s->score = DM_CLAMP(s->score, 0, 100);
        // A failed check can never produce an "excellent" result, and a
        // warning caps the score below a perfect 100.
        if (s->n_fail > 0 && s->score > 69)
            s->score = 69;
        if (s->n_warn > 0 && s->score > 95)
            s->score = 95;
    }
    if (s->summary[0] == '\0')
    {
        if (s->score >= 0)
            phrase(s->summary, sizeof(s->summary), "%d/100 %s", s->score, dm_verdict(s->score));
        else if (s->n_fail)
            phrase(s->summary, sizeof(s->summary), "%d {1?problem|problems}", s->n_fail);
        else if (s->n_warn)
            phrase(s->summary, sizeof(s->summary), "%d {1?warning|warnings}", s->n_warn);
        else if (s->skipped)
        {
            dm_strlcpy(s->summary, skipped->text, sizeof(s->summary)); // "Cancelled", "Not possible on this card"
            phrase_known(s->summary, dm_line_shown(skipped, NULL));
        }
        else
            dm_strlcpy(s->summary, "Done", sizeof(s->summary));
    }
    free(s->summary_shown);
    const char *t = tr(s->summary);
    s->summary_shown = strcmp(t, s->summary) ? copy(t) : NULL;
}

void sec_copy_lines(dm_section *dst, const dm_section *src)
{
    for (int i = 0; i < src->nlines; i++)
    {
        const dm_line *l = &src->lines[i];
        int keylen;
        dm_strlcpy(g_shown, dm_line_shown(l, &keylen), sizeof(g_shown));
        dm_line *n = add_line(dst, (dm_status)l->status, (dm_linekind)l->kind, l->bar, l->text);
        if (n)
        {
            n->keylen = l->keylen;
            n->shown_keylen = (uint8_t)keylen;
        }
    }
}

const char *dm_line_shown(const dm_line *l, int *keylen)
{
    if (keylen)
        *keylen = l->shown ? l->shown_keylen : l->keylen;
    return l->shown ? l->shown : l->kind == LN_KV ? l->text : tr(l->text);
}

const char *sec_summary_shown(const dm_section *s)
{
    return s->summary_shown ? s->summary_shown : tr(s->summary);
}

void sec_forget_shown(dm_section *s)
{
    for (int i = 0; i < s->nlines; i++)
    {
        free(s->lines[i].shown);
        s->lines[i].shown = NULL;
    }
    free(s->summary_shown);
    s->summary_shown = NULL;
}

const char *dm_status_tag(dm_status st)
{
    switch (st)
    {
        case ST_PASS:
            return "PASS";
        case ST_INFO:
            return "INFO";
        case ST_WARN:
            return "WARN";
        case ST_FAIL:
            return "FAIL";
        case ST_SKIP:
            return "SKIP";
        default:
            return "    ";
    }
}

const char *dm_verdict(int score)
{
    if (score < 0)
        return "N/A";
    if (score >= 90)
        return "EXCELLENT";
    if (score >= 75)
        return "GOOD";
    if (score >= 50)
        return "FAIR";
    return "POOR";
}

const char *dm_verdict_hint(int score)
{
    if (score < 0)
        return "Not enough data to score";
    if (score >= 90)
        return "EXCELLENT - your system is in great shape";
    if (score >= 75)
        return "GOOD - minor things worth a look";
    if (score >= 50)
        return "FAIR - keep an eye on it";
    return "POOR - action recommended";
}

int dm_overall_score(dm_section *const *secs, int n, int *worst_fail_count)
{
    long sum = 0, wsum = 0;
    int fails = 0;
    for (int i = 0; i < n; i++)
    {
        const dm_section *s = secs[i];
        if (s == NULL || !s->ran)
            continue;
        fails += s->n_fail;
        if (s->score < 0 || s->weight <= 0)
            continue;
        sum += (long)s->score * s->weight;
        wsum += s->weight;
    }
    if (worst_fail_count)
        *worst_fail_count = fails;
    if (wsum == 0)
        return -1;
    int score = (int)((sum + wsum / 2) / wsum);
    if (fails > 0 && score > 74)
        score = 74; // any hard failure keeps the console out of GOOD/EXCELLENT
    return score;
}
