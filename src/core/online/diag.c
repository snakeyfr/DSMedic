// DS Medic - makes the report that Send Device Diagnostics sends, and the
// short one for a QR code. diag.h says what is in it.
// SPDX-License-Identifier: MIT
#include "diag.h"
#include "hash.h"

#include <stdio.h>
#include <string.h>

void dm_diag_old_id(const uint8_t secret[16], const uint8_t mac[6], uint8_t console_type, char out[20])
{
    static const char tag[] = "DSMedic device id v1";
    dm_sha1_ctx c;
    dm_sha1_init(&c);
    dm_sha1_update(&c, tag, sizeof(tag) - 1);
    dm_sha1_update(&c, secret, 16);
    dm_sha1_update(&c, mac, 6);
    dm_sha1_update(&c, &console_type, 1);
    uint8_t h[20];
    dm_sha1_final(&c, h);
    snprintf(out, 20, "%02X%02X-%02X%02X-%02X%02X-%02X%02X", h[0], h[1], h[2], h[3], h[4], h[5], h[6], h[7]);
}

// ---------------------------------------------------------------------------
// payload

static bool result_line(const dm_line *l)
{
    return l->status == ST_PASS || l->status == ST_INFO || l->status == ST_WARN || l->status == ST_FAIL ||
           l->status == ST_SKIP;
}

static bool problem_line(const dm_line *l)
{
    return l->status == ST_WARN || l->status == ST_FAIL;
}

static const char *nz(const char *s)
{
    return (s && s[0]) ? s : NULL;
}

static void put_app(dm_json *j, const dm_diag_input *in)
{
    dm_json_obj(j, "app");
    dm_json_str(j, "name", DM_APP_NAME);
    dm_json_str(j, "version", in->app_version);
    dm_json_str(j, "edition", in->edition);
    dm_json_end_obj(j);
}

static void put_upload(dm_json *j, const dm_diag_input *in)
{
    char session[24];
    snprintf(session, sizeof(session), "%08lX", (unsigned long)in->session);
    dm_json_obj(j, "upload");
    dm_json_str(j, "trigger", in->trigger);
    dm_json_str(j, "session", session);
    dm_json_int(j, "seq", in->seq);
    dm_json_int(j, "uptime_s", in->uptime_s);
    dm_json_str(j, "console_time", nz(in->console_time));
    dm_json_end_obj(j);
}

static void put_device(dm_json *j, const dm_diag_input *in)
{
    char type[24];
    snprintf(type, sizeof(type), "%02X", in->console_type & 0xFF);
    dm_json_obj(j, "device");
    dm_json_str(j, "id", nz(in->device_id));
    dm_json_str(j, "serial", nz(in->serial));
    dm_json_str(j, "model", nz(in->model));
    dm_json_str(j, "model_no", nz(in->model_no));
    dm_json_str(j, "board", nz(in->board));
    dm_json_str(j, "board_sure", nz(in->board_sure));
    dm_json_str(j, "mode", nz(in->mode));
    dm_json_bool(j, "basic", in->basic);
    dm_json_str(j, "unit", nz(in->unit));
    dm_json_str(j, "emulator", nz(in->emulator));
    dm_json_str(j, "region", nz(in->region));
    dm_json_str(j, "language", nz(in->language));
    dm_json_str(j, "system_version", nz(in->system_version));
    dm_json_str(j, "firmware", nz(in->firmware));
    dm_json_str(j, "console_type", in->console_type >= 0 ? type : NULL);
    dm_json_int(j, "ram_mb", in->ram_mb);
    dm_json_str(j, "storage", nz(in->storage));
    dm_json_str(j, "flashcart", nz(in->flashcart));
    dm_json_str(j, "battery", nz(in->battery));
    if (in->charging >= 0)
        dm_json_bool(j, "charging", in->charging != 0);
    else
        dm_json_str(j, "charging", NULL);
    dm_json_int(j, "heap_free_kb", in->heap_free_kb);
    dm_json_int(j, "fifo_errors", in->fifo_errors);
    dm_json_end_obj(j);
}

static void put_overall(dm_json *j, const dm_diag_input *in)
{
    dm_counts c = dm_count_results(in->secs, in->nsecs);
    dm_json_obj(j, "overall");
    dm_json_int(j, "fails", c.bad);
    dm_json_int(j, "warns", c.look);
    dm_json_int(j, "good", c.good);
    dm_json_end_obj(j);
}

// A line of the report. Everything private is taken out of its text first.
static void put_line(dm_json *j, const dm_diag_input *in, const char *tag, const char *text)
{
    char t[200];
    dm_scrub(in->secrets, text, t, sizeof(t));
    dm_json_arr(j, NULL);
    dm_json_str(j, NULL, tag);
    dm_json_str(j, NULL, t);
    dm_json_end_arr(j);
}

// The lines of one result, and how many were left out. When the report has to be shorter, problems come first
// (level 1), or alone (level 2).
static int put_lines(dm_json *j, const dm_diag_input *in, const dm_section *s, int level)
{
    const int most = level == 0 ? 40 : level == 1 ? 12 : 6;
    int used = 0, cut = 0;
    for (int pass = 0; pass < (level == 0 ? 1 : 2); pass++)
        for (int i = 0; i < s->nlines; i++)
        {
            const dm_line *l = &s->lines[i];
            if (!result_line(l))
                continue;
            bool problem = problem_line(l);
            if (level > 0 && (pass == 0) != problem)
                continue;
            if (used >= most || (level == 2 && !problem))
            {
                cut++;
                continue;
            }
            put_line(j, in, dm_status_tag((dm_status)l->status), l->text);
            used++;
        }
    return cut;
}

static void put_result(dm_json *j, const dm_diag_input *in, const dm_section *s, int level)
{
    char summary[200];
    dm_scrub(in->secrets, s->summary, summary, sizeof(summary));
    dm_json_obj(j, NULL);
    dm_json_str(j, "id", s->id);
    dm_json_str(j, "title", s->title);
    dm_json_str(j, "status", dm_status_tag(s->status));
    dm_json_int(j, "ms", s->run_ms);
    dm_json_int(j, "pass", s->n_pass);
    dm_json_int(j, "warn", s->n_warn);
    dm_json_int(j, "fail", s->n_fail);
    dm_json_str(j, "summary", summary);
    dm_json_arr(j, "lines");
    int cut = put_lines(j, in, s, level);
    dm_json_end_arr(j);
    dm_json_int(j, "cut", cut);
    dm_json_end_obj(j);
}

static void put_repairs(dm_json *j, const dm_diag_input *in, int most)
{
    const dm_section *r = in->repairs;
    int used = 0;
    dm_json_arr(j, "repairs");
    for (int i = 0; r && r->ran && i < r->nlines && used < most; i++)
    {
        const dm_line *l = &r->lines[i];
        if (l->status == ST_NONE && l->kind != LN_TEXT)
            continue;
        put_line(j, in, l->status == ST_NONE ? "" : dm_status_tag((dm_status)l->status), l->text);
        used++;
    }
    dm_json_end_arr(j);
}

static void put_errors(dm_json *j, const dm_diag_input *in, int most)
{
    dm_json_arr(j, "errors");
    for (int i = 0; i < in->nerrors && i < most; i++)
    {
        char t[200];
        dm_scrub(in->secrets, in->errors[i], t, sizeof(t));
        dm_json_str(j, NULL, t);
    }
    dm_json_end_arr(j);
}

// level 0: every result line (40 per section); 1: problems first, 12 per
// section; 2: problems only, 6 per section, fewer errors.
static size_t build(const dm_diag_input *in, char *out, size_t cap, int level)
{
    dm_json j;
    dm_json_init(&j, out, cap);
    dm_json_obj(&j, NULL);
    dm_json_str(&j, "schema", DM_DIAG_SCHEMA);
    put_app(&j, in);
    put_upload(&j, in);
    put_device(&j, in);
    put_overall(&j, in);

    dm_json_arr(&j, "results");
    for (int i = 0; i < in->nsecs; i++)
        if (in->secs[i] && in->secs[i]->ran)
            put_result(&j, in, in->secs[i], level);
    dm_json_end_arr(&j);

    put_repairs(&j, in, level == 2 ? 10 : 40);
    put_errors(&j, in, level == 2 ? 8 : 32);
    dm_json_end_obj(&j);
    return j.overflow ? 0 : j.len;
}

size_t dm_diag_payload(const dm_diag_input *in, char *out, size_t cap)
{
    for (int level = 0; level < 3; level++)
    {
        size_t n = build(in, out, cap, level);
        if (n)
            return n;
    }
    if (cap)
        out[0] = '\0';
    return 0;
}

int dm_diag_count_lines(const dm_diag_input *in, int *problems)
{
    int lines = 0, probs = 0;
    for (int i = 0; i < in->nsecs; i++)
    {
        const dm_section *s = in->secs[i];
        if (!s || !s->ran)
            continue;
        for (int li = 0; li < s->nlines; li++)
        {
            if (!result_line(&s->lines[li]))
                continue;
            lines++;
            if (problem_line(&s->lines[li]))
                probs++;
        }
    }
    if (problems)
        *problems = probs;
    return lines;
}

static char status_letter(dm_status st)
{
    switch (st)
    {
        case ST_PASS:
            return 'P';
        case ST_WARN:
            return 'W';
        case ST_FAIL:
            return 'F';
        case ST_SKIP:
            return 'S';
        default:
            return 'I';
    }
}

// Appends one whole line (control characters and glyphs become spaces).
static bool sum_line(char *out, size_t cap, size_t *o, char *line)
{
    size_t n = strlen(line);
    for (size_t i = 0; i < n; i++)
        if ((unsigned char)line[i] < 0x20 || (unsigned char)line[i] >= 0x7F)
            line[i] = (i + 1 == n && line[i] == '\n') ? '\n' : ' ';
    if (*o + n + 1 > cap)
        return false;
    memcpy(out + *o, line, n);
    *o += n;
    out[*o] = '\0';
    return true;
}

size_t dm_diag_summary(const dm_diag_input *in, char *out, size_t cap)
{
    if (!cap)
        return 0;
    out[0] = '\0';
    size_t o = 0;
    char line[256], t[200];
    snprintf(line, sizeof(line), "DS Medic %s %s\n", in->app_version ? in->app_version : "",
             in->edition ? in->edition : "");
    if (!sum_line(out, cap, &o, line))
        return o;
    snprintf(line, sizeof(line), "%s, %s mode%s%s\n", in->model ? in->model : "?", in->mode ? in->mode : "?",
             nz(in->system_version) ? ", " : "", nz(in->system_version) ? in->system_version : "");
    if (!sum_line(out, cap, &o, line))
        return o;
    if (nz(in->serial))
    {
        snprintf(line, sizeof(line), "Serial %s\n", in->serial);
        if (!sum_line(out, cap, &o, line))
            return o;
    }
    if (nz(in->board))
    {
        snprintf(line, sizeof(line), "Board %s (%s)\n", in->board, in->board_sure ? in->board_sure : "?");
        if (!sum_line(out, cap, &o, line))
            return o;
    }
    if (nz(in->device_id))
    {
        snprintf(line, sizeof(line), "ID %s\n", in->device_id);
        if (!sum_line(out, cap, &o, line))
            return o;
    }
    dm_counts c = dm_count_results(in->secs, in->nsecs);
    if (c.good + c.look + c.bad)
    {
        snprintf(line, sizeof(line), "%d with a problem, %d to check, %d fine\n", c.bad, c.look, c.good);
        if (!sum_line(out, cap, &o, line))
            return o;
    }
    size_t l = 0;
    line[0] = '\0';
    for (int i = 0; i < in->nsecs; i++)
    {
        const dm_section *s = in->secs[i];
        if (!s || !s->ran)
            continue;
        char item[40];
        snprintf(item, sizeof(item), "%s%s %c", l ? " " : "", s->id, status_letter(s->status));
        if (l + strlen(item) + 2 > sizeof(line))
            break;
        strcat(line, item);
        l += strlen(item);
    }
    if (l)
    {
        strcat(line, "\n");
        if (!sum_line(out, cap, &o, line))
            return o;
    }
    for (int i = 0; i < in->nsecs; i++)
    {
        const dm_section *s = in->secs[i];
        if (!s || !s->ran)
            continue;
        for (int li = 0; li < s->nlines; li++)
        {
            const dm_line *ln = &s->lines[li];
            if (!problem_line(ln))
                continue;
            dm_scrub(in->secrets, ln->text, t, sizeof(t));
            snprintf(line, sizeof(line), "%c %s: %s\n", ln->status == ST_FAIL ? '!' : '-', s->id, t);
            if (!sum_line(out, cap, &o, line))
                return o;
        }
    }
    return o;
}
