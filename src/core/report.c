// DS Medic - result model implementation.
// SPDX-License-Identifier: MIT
#include "report.h"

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

static void sec_push(dm_section *s, dm_status st, dm_linekind kind, int keylen, int bar, const char *fmt,
                     va_list ap)
{
    char buf[400];
    vsnprintf(buf, sizeof(buf), fmt, ap);

    if (s->nlines == s->cap)
    {
        int ncap = s->cap ? s->cap * 2 : 16;
        dm_line *nl = (dm_line *)realloc(s->lines, (size_t)ncap * sizeof(dm_line));
        if (nl == NULL)
            return;
        s->lines = nl;
        s->cap = ncap;
    }
    size_t len = strlen(buf);
    char *t = (char *)malloc(len + 1);
    if (t == NULL)
        return;
    memcpy(t, buf, len + 1);

    dm_line *l = &s->lines[s->nlines++];
    l->status = (uint8_t)st;
    l->kind = (uint8_t)kind;
    l->keylen = (uint8_t)DM_CLAMP(keylen, 0, 255);
    l->bar = (uint8_t)DM_CLAMP(bar, 0, 100);
    l->text = t;

    if (st == ST_PASS)
        s->n_pass++;
    else if (st == ST_WARN)
        s->n_warn++;
    else if (st == ST_FAIL)
        s->n_fail++;
}

void sec_add(dm_section *s, dm_status st, dm_linekind kind, const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    sec_push(s, st, kind, 0, 0, fmt, ap);
    va_end(ap);
}

void sec_head(dm_section *s, const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    sec_push(s, ST_NONE, LN_HEAD, 0, 0, fmt, ap);
    va_end(ap);
}

void sec_text(dm_section *s, const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    sec_push(s, ST_NONE, LN_TEXT, 0, 0, fmt, ap);
    va_end(ap);
}

void sec_note(dm_section *s, const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    sec_push(s, ST_NONE, LN_NOTE, 0, 0, fmt, ap);
    va_end(ap);
}

void sec_kv(dm_section *s, dm_status st, const char *key, const char *fmt, ...)
{
    char vbuf[224];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(vbuf, sizeof(vbuf), fmt, ap);
    va_end(ap);
    int klen = (int)strlen(key);
    // Store as "key: value" and remember where the key ends so renderers can
    // align values in a column.
    char buf[256];
    snprintf(buf, sizeof(buf), "%s: %s", key, vbuf);
    sec_add(s, st, LN_KV, "%s", buf);
    if (s->nlines > 0)
        s->lines[s->nlines - 1].keylen = (uint8_t)DM_CLAMP(klen, 0, 255);
}

void sec_set_kv(dm_section *s, const char *key, const char *fmt, ...)
{
    size_t klen = strlen(key);
    for (int i = 0; i < s->nlines; i++)
    {
        dm_line *l = &s->lines[i];
        if (l->kind != LN_KV || l->keylen != klen || strncmp(l->text, key, klen) != 0)
            continue;
        char vbuf[224];
        va_list ap;
        va_start(ap, fmt);
        vsnprintf(vbuf, sizeof(vbuf), fmt, ap);
        va_end(ap);
        size_t len = klen + 2 + strlen(vbuf) + 1;
        char *t = (char *)malloc(len);
        if (t == NULL)
        {
            memset(l->text + klen + 2, '*', strlen(l->text + klen + 2)); // no memory: the old value must not stay
            return;
        }
        snprintf(t, len, "%s: %s", key, vbuf);
        free(l->text);
        l->text = t;
        return;
    }
}

void sec_bar(dm_section *s, dm_status st, int percent, const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    sec_push(s, st, LN_BAR, 0, percent, fmt, ap);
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
    sec_push(s, ST_PASS, LN_TEXT, 0, 0, fmt, ap);
    va_end(ap);
}

void sec_info(dm_section *s, const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    sec_push(s, ST_INFO, LN_TEXT, 0, 0, fmt, ap);
    va_end(ap);
}

void sec_warn(dm_section *s, int penalty, const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    sec_push(s, ST_WARN, LN_TEXT, 0, 0, fmt, ap);
    va_end(ap);
    sec_penalty(s, penalty);
}

void sec_fail(dm_section *s, int penalty, const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    sec_push(s, ST_FAIL, LN_TEXT, 0, 0, fmt, ap);
    va_end(ap);
    sec_penalty(s, penalty);
}

void sec_skip(dm_section *s, const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    sec_push(s, ST_SKIP, LN_TEXT, 0, 0, fmt, ap);
    va_end(ap);
}

void sec_finish(dm_section *s)
{
    s->ran = true;
    dm_status worst = ST_NONE;
    const char *skipped = NULL; // the first "skipped" line, if nothing else has a result
    bool result = false;
    for (int i = 0; i < s->nlines; i++)
    {
        dm_status st = (dm_status)s->lines[i].status;
        if (st == ST_SKIP && !skipped)
            skipped = s->lines[i].text;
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
            snprintf(s->summary, sizeof(s->summary), "%d/100 %s", s->score, dm_verdict(s->score));
        else if (s->n_fail)
            snprintf(s->summary, sizeof(s->summary), "%d problem(s)", s->n_fail);
        else if (s->n_warn)
            snprintf(s->summary, sizeof(s->summary), "%d warning(s)", s->n_warn);
        else if (s->skipped)
            dm_strlcpy(s->summary, skipped, sizeof(s->summary)); // "Cancelled", "Not possible on this card"
        else
            snprintf(s->summary, sizeof(s->summary), "Done");
    }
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
