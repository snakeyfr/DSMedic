// DS Medic - Send Feedback (see feedback.h).
// SPDX-License-Identifier: MIT
#include "feedback.h"

#include <stdarg.h>
#include <stdio.h>

#include "diag.h"
#include "report.h"

static const char *const k_keys[DM_FB_KINDS] = { "problem", "idea", "confusing", "praise" };
static const char *const k_names[DM_FB_KINDS] = { "Problem", "Idea", "Confusing", "Praise" };

const char *dm_fb_kind_key(int kind)
{
    return kind >= 0 && kind < DM_FB_KINDS ? k_keys[kind] : "other";
}

const char *dm_fb_kind_name(int kind)
{
    return kind >= 0 && kind < DM_FB_KINDS ? k_names[kind] : "Feedback";
}

static const char *nz(const char *s)
{
    return s && s[0] ? s : NULL;
}

static bool rated(const dm_feedback *f)
{
    return f->rating >= 1 && f->rating <= 5;
}

size_t dm_fb_clean(const char *in, char *out, size_t len)
{
    if (!len)
        return 0;
    size_t max = len - 1 < DM_FB_TEXT_MAX ? len - 1 : DM_FB_TEXT_MAX;
    size_t o = 0;
    bool gap = false;
    for (const char *p = in ? in : ""; *p && o < max; p++)
    {
        unsigned char c = (unsigned char)*p;
        if (c == ' ' || c == '\t' || c == '\n' || c == '\r')
        {
            gap = o > 0;
            continue;
        }
        if (c < 0x21 || c > 0x7E)
            continue; // other control characters, and what is not ASCII
        if (gap)
        {
            if (o + 2 > max)
                break; // no room for a word after the space
            out[o++] = ' ';
            gap = false;
        }
        out[o++] = (char)c;
    }
    out[o] = 0;
    return o;
}

// ---------------------------------------------------------------------------
// JSON

size_t dm_fb_json(const dm_feedback *f, char *out, size_t cap)
{
    dm_json j;
    dm_json_init(&j, out, cap);
    dm_json_obj(&j, NULL);
    dm_json_str(&j, "schema", DM_FB_SCHEMA);
    dm_json_obj(&j, "app");
    dm_json_str(&j, "name", DM_APP_NAME);
    dm_json_str(&j, "version", nz(f->app_version));
    dm_json_str(&j, "edition", nz(f->edition));
    dm_json_end_obj(&j);

    dm_json_obj(&j, "feedback");
    dm_json_str(&j, "kind", dm_fb_kind_key(f->kind));
    if (rated(f))
        dm_json_int(&j, "rating", f->rating);
    else
        dm_json_str(&j, "rating", NULL);
    dm_json_str(&j, "text", f->text ? f->text : "");
    dm_json_end_obj(&j);

    dm_json_obj(&j, "device");
    dm_json_str(&j, "model", nz(f->model));
    dm_json_str(&j, "system_version", nz(f->system_version));
    dm_json_str(&j, "mode", nz(f->mode));
    dm_json_str(&j, "flashcart", nz(f->flashcart));
    dm_json_end_obj(&j);

    if (f->results && f->nresults > 0)
    {
        dm_json_arr(&j, "results");
        for (int i = 0; i < f->nresults; i++)
        {
            const dm_fb_result *r = &f->results[i];
            dm_json_obj(&j, NULL);
            dm_json_str(&j, "id", nz(r->id));
            dm_json_str(&j, "status", dm_status_tag((dm_status)r->status));
            if (r->score >= 0)
                dm_json_int(&j, "score", r->score);
            else
                dm_json_str(&j, "score", NULL);
            dm_json_end_obj(&j);
        }
        dm_json_end_arr(&j);
    }
    else
        dm_json_str(&j, "results", NULL); // left out by the user, or no test ran
    dm_json_end_obj(&j);
    return j.overflow ? 0 : j.len;
}

// ---------------------------------------------------------------------------
// plain text

typedef struct
{
    char *buf;
    size_t cap, len;
    bool over;
} tbuf;

static void tput(tbuf *t, const char *fmt, ...) DM_PRINTF(2, 3);
static void tput(tbuf *t, const char *fmt, ...)
{
    if (t->over)
        return;
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(t->buf + t->len, t->cap - t->len, fmt, ap);
    va_end(ap);
    if (n < 0 || (size_t)n >= t->cap - t->len)
    {
        t->over = true;
        t->buf[t->len] = 0;
        return;
    }
    t->len += (size_t)n;
}

// "Nintendo DSi, System Menu 1.4.5U, DSi mode"
static void console_line(const dm_feedback *f, char *out, size_t len)
{
    const char *sv = nz(f->system_version), *mode = nz(f->mode);
    snprintf(out, len, "%s%s%s%s%s%s", nz(f->model) ? f->model : "Unknown console", sv ? ", System Menu " : "",
             sv ? sv : "", mode ? ", " : "", mode ? mode : "", mode ? " mode" : "");
}

size_t dm_fb_text(const dm_feedback *f, const char *when, const char *project_url, char *out, size_t cap)
{
    if (!cap)
        return 0;
    tbuf t = { out, cap, 0, false };
    out[0] = 0;
    char con[160];
    console_line(f, con, sizeof(con));
    tput(&t, "DS Medic feedback\n");
    if (nz(when))
        tput(&t, "Written: %s\n", when);
    tput(&t, "Kind: %s\n", dm_fb_kind_name(f->kind));
    if (rated(f))
        tput(&t, "Rating: %d of 5\n", f->rating);
    else
        tput(&t, "Rating: not given\n");
    tput(&t, "\n%s\n\n", nz(f->text) ? f->text : "(no message)");
    tput(&t, "DS Medic %s, %s edition\n", nz(f->app_version) ? f->app_version : "?",
         nz(f->edition) ? f->edition : "?");
    tput(&t, "Console: %s\n", con);
    if (nz(f->flashcart))
        tput(&t, "Flashcart: %s\n", f->flashcart);
    if (f->results && f->nresults > 0)
    {
        tput(&t, "\nTest results:\n");
        for (int i = 0; i < f->nresults; i++)
        {
            const dm_fb_result *r = &f->results[i];
            if (r->score >= 0)
                tput(&t, "  %-12s %s %d\n", nz(r->id) ? r->id : "?", dm_status_tag((dm_status)r->status), r->score);
            else
                tput(&t, "  %-12s %s\n", nz(r->id) ? r->id : "?", dm_status_tag((dm_status)r->status));
        }
    }
    else
        tput(&t, "Test results: not included\n");
    if (nz(project_url))
        tput(&t, "\nTo send it, open %s/issues/new on a computer or phone and paste this text.\n", project_url);
    return t.over ? 0 : t.len;
}

// ---------------------------------------------------------------------------
// GitHub issue link

typedef struct
{
    char *buf;
    size_t cap, len, max;
    bool over;
} ubuf;

static void uch(ubuf *u, char c)
{
    if (u->len + 1 >= u->cap || u->len + 1 > u->max)
    {
        u->over = true;
        return;
    }
    u->buf[u->len++] = c;
}

static void uraw(ubuf *u, const char *s, size_t n)
{
    for (size_t i = 0; i < n && s[i]; i++)
        uch(u, s[i]);
}

// Query-string encoding: '+' for a space, %XX for what is not a letter,
// digit or one of - _ . ~ (a line break is %0A).
static void uenc(ubuf *u, const char *s, size_t n)
{
    static const char hx[] = "0123456789ABCDEF";
    for (size_t i = 0; i < n && s[i] && !u->over; i++)
    {
        unsigned char c = (unsigned char)s[i];
        if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '_' ||
            c == '.' || c == '~')
            uch(u, (char)c);
        else if (c == ' ')
            uch(u, '+');
        else
        {
            uch(u, '%');
            uch(u, hx[c >> 4]);
            uch(u, hx[c & 15]);
        }
    }
}

static void uencs(ubuf *u, const char *s)
{
    uenc(u, s, (size_t)-1);
}

// The lines under the message: rating, version, console and a summary of
// the tests. problems: also name the tests that warned or failed.
static void issue_meta(const dm_feedback *f, bool problems, char *out, size_t len)
{
    tbuf t = { out, len, 0, false };
    out[0] = 0;
    char con[160];
    console_line(f, con, sizeof(con));
    if (rated(f))
        tput(&t, "Rating: %d/5\n", f->rating);
    tput(&t, "DS Medic %s (%s)\n%s", nz(f->app_version) ? f->app_version : "?", nz(f->edition) ? f->edition : "?",
         con);
    if (nz(f->flashcart))
        tput(&t, "\nFlashcart: %s", f->flashcart);
    if (!f->results || f->nresults <= 0)
        return;
    int pass = 0, warn = 0, fail = 0;
    for (int i = 0; i < f->nresults; i++)
    {
        int st = f->results[i].status;
        pass += st == ST_PASS;
        warn += st == ST_WARN;
        fail += st == ST_FAIL;
    }
    tput(&t, "\nTests: %d run, %d passed, %d warned, %d failed", f->nresults, pass, warn, fail);
    if (!problems || !(warn + fail))
        return;
    tput(&t, "\nProblems:");
    bool first = true;
    for (int i = 0; i < f->nresults; i++)
    {
        const dm_fb_result *r = &f->results[i];
        if (r->status != ST_WARN && r->status != ST_FAIL)
            continue;
        tput(&t, "%s %s (%s)", first ? "" : ",", nz(r->id) ? r->id : "?", dm_status_tag((dm_status)r->status));
        first = false;
    }
}

// The link with the first tlen characters of the message ("..." after them
// when dots). 0 when it is longer than max_len.
static size_t issue_build(const dm_feedback *f, const char *base, size_t tlen, bool dots, bool problems,
                          size_t max_len, char *out, size_t cap)
{
    ubuf u = { out, cap, 0, max_len, cap == 0 };
    size_t bl = strlen(base);
    while (bl && base[bl - 1] == '/')
        bl--;
    uraw(&u, base, bl);
    uraw(&u, "/issues/new?title=", (size_t)-1);
    char title[80];
    snprintf(title, sizeof(title), "Feedback: %s (DS Medic %s)", dm_fb_kind_name(f->kind),
             nz(f->app_version) ? f->app_version : "?");
    uencs(&u, title);
    uraw(&u, "&body=", (size_t)-1);
    if (nz(f->text))
    {
        uenc(&u, f->text, tlen);
        if (dots)
            uencs(&u, "...");
    }
    else
        uencs(&u, "(no message)");
    uencs(&u, "\n\n---\n");
    char meta[480];
    issue_meta(f, problems, meta, sizeof(meta));
    uencs(&u, meta);
    if (u.over)
    {
        if (cap)
            out[0] = 0;
        return 0;
    }
    out[u.len] = 0;
    return u.len;
}

size_t dm_fb_issue_url(const dm_feedback *f, const char *project_url, size_t max_len, char *out, size_t cap,
                       bool *cut)
{
    if (cut)
        *cut = false;
    if (!nz(project_url))
        return 0;
    size_t full = f->text ? strlen(f->text) : 0;
    size_t n = issue_build(f, project_url, full, false, true, max_len, out, cap);
    if (!n)
        n = issue_build(f, project_url, full, false, false, max_len, out, cap);
    if (n || !full)
        return n;

    // The longest start of the message that fits with "..." after it.
    if (!issue_build(f, project_url, 0, true, false, max_len, out, cap))
        return 0;
    size_t lo = 0, hi = full; // lo fits, hi does not
    while (hi - lo > 1)
    {
        size_t mid = lo + (hi - lo) / 2;
        if (issue_build(f, project_url, mid, true, false, max_len, out, cap))
            lo = mid;
        else
            hi = mid;
    }
    // end after a whole word when one ends near the cut
    size_t w = lo;
    while (w > 0 && f->text[w] != ' ')
        w--;
    if (w > 0 && w >= lo / 2)
        lo = w;
    while (lo > 0 && f->text[lo - 1] == ' ')
        lo--;
    if (cut)
        *cut = true;
    return issue_build(f, project_url, lo, true, false, max_len, out, cap);
}
