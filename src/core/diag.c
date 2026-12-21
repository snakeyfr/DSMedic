// DS Medic - diagnostics upload: scrubber, device ID, JSON payload, HTTP.
// SPDX-License-Identifier: MIT
#include "diag.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <strings.h>

#include "hash.h"

// ---------------------------------------------------------------------------
// server address

static bool host_char(char c)
{
    return isalnum((unsigned char)c) || c == '.' || c == '-';
}

int dm_url_parse(const char *url, dm_url *u)
{
    memset(u, 0, sizeof(*u));
    if (!url)
        return DM_URL_EMPTY;
    while (*url == ' ' || *url == '\t')
        url++;
    if (!*url)
        return DM_URL_EMPTY;
    if (!strncasecmp(url, "https://", 8))
        return DM_URL_HTTPS;
    if (strncasecmp(url, "http://", 7) != 0)
        return DM_URL_BAD;
    const char *p = url + 7;
    size_t hn = 0;
    while (p[hn] && host_char(p[hn]))
        hn++;
    if (hn == 0 || hn >= sizeof(u->host))
        return DM_URL_BAD;
    memcpy(u->host, p, hn);
    u->host[hn] = '\0';
    p += hn;
    u->port = 80;
    if (*p == ':')
    {
        p++;
        long port = 0;
        int digits = 0;
        while (isdigit((unsigned char)*p) && digits < 6)
        {
            port = port * 10 + (*p++ - '0');
            digits++;
        }
        if (digits == 0 || port < 1 || port > 65535)
            return DM_URL_BAD;
        u->port = (uint16_t)port;
    }
    if (*p && *p != '/')
        return DM_URL_BAD;
    const char *path = *p ? p : "/";
    size_t pn = strlen(path);
    while (pn && (path[pn - 1] == ' ' || path[pn - 1] == '\t' || path[pn - 1] == '\r' || path[pn - 1] == '\n'))
        pn--;
    if (pn == 0)
        path = "/", pn = 1;
    if (pn >= sizeof(u->path))
        return DM_URL_BAD;
    for (size_t i = 0; i < pn; i++)
        if ((unsigned char)path[i] <= 0x20 || (unsigned char)path[i] >= 0x7F)
            return DM_URL_BAD;
    memcpy(u->path, path, pn);
    u->path[pn] = '\0';
    return DM_URL_OK;
}

int dm_url_join(const char *base, const char *name, dm_url *u)
{
    int rc = dm_url_parse(base, u);
    if (rc != DM_URL_OK)
        return rc;
    char *q = strchr(u->path, '?');
    if (q)
        *q = '\0'; // a query on the base address is dropped
    size_t n = strlen(u->path);
    bool slash = n > 0 && u->path[n - 1] == '/';
    if (n + (slash ? 0 : 1) + strlen(name) >= sizeof(u->path))
        return DM_URL_BAD;
    if (!slash)
        strcat(u->path, "/");
    strcat(u->path, name);
    return DM_URL_OK;
}

// ---------------------------------------------------------------------------
// scrubber

void dm_secrets_init(dm_secrets *k)
{
    memset(k, 0, sizeof(*k));
}

static void secret_put(dm_secrets *k, const char *s, size_t n)
{
    if (n < 3 || n >= sizeof(k->s[0]) || k->n >= DM_SECRETS_MAX)
        return;
    for (int i = 0; i < k->n; i++)
        if (strlen(k->s[i]) == n && !strncasecmp(k->s[i], s, n))
            return;
    memcpy(k->s[k->n], s, n);
    k->s[k->n][n] = '\0';
    k->n++;
}

void dm_secrets_add(dm_secrets *k, const char *s)
{
    if (!s)
        return;
    // trim spaces: a name shown on screen is usually trimmed too
    while (*s == ' ')
        s++;
    size_t n = strlen(s);
    while (n && s[n - 1] == ' ')
        n--;
    if (n >= sizeof(k->s[0]))
        n = sizeof(k->s[0]) - 1;
    secret_put(k, s, n);
    if (n > 16)
        secret_put(k, s, 16);
}

static bool is_alnum(char c)
{
    return isalnum((unsigned char)c) != 0;
}

static bool is_hex(char c)
{
    return isxdigit((unsigned char)c) != 0;
}

#define SCRUB_MAX 512

// Marks [a, b) as hidden unless protected.
static void mark(bool *hide, const bool *prot, size_t a, size_t b)
{
    for (size_t i = a; i < b; i++)
        if (prot[i])
            return;
    for (size_t i = a; i < b; i++)
        hide[i] = true;
}

static size_t match_mac(const char *t, size_t i, size_t n)
{
    // xx:xx:xx:xx:xx:xx or xx-xx-...
    if (i > 0 && (is_alnum(t[i - 1]) || t[i - 1] == ':' || t[i - 1] == '-'))
        return 0;
    if (i + 17 > n)
        return 0;
    char sep = t[i + 2];
    if (sep != ':' && sep != '-')
        return 0;
    for (int g = 0; g < 6; g++)
    {
        size_t p = i + (size_t)g * 3;
        if (!is_hex(t[p]) || !is_hex(t[p + 1]))
            return 0;
        if (g < 5 && t[p + 2] != sep)
            return 0;
    }
    if (i + 17 < n && (is_alnum(t[i + 17]) || t[i + 17] == sep))
        return 0;
    return 17;
}

static size_t match_ipv4(const char *t, size_t i, size_t n)
{
    if (i > 0 && (isdigit((unsigned char)t[i - 1]) || t[i - 1] == '.' || isalpha((unsigned char)t[i - 1])))
        return 0;
    size_t p = i;
    for (int g = 0; g < 4; g++)
    {
        int d = 0;
        while (p < n && isdigit((unsigned char)t[p]) && d < 4)
            p++, d++;
        if (d == 0 || d > 3)
            return 0;
        if (g < 3)
        {
            if (p >= n || t[p] != '.')
                return 0;
            p++;
        }
    }
    if (p < n && (is_alnum(t[p]) || (t[p] == '.' && p + 1 < n && isdigit((unsigned char)t[p + 1]))))
        return 0;
    return p - i;
}

static size_t match_hexrun(const char *t, size_t i, size_t n)
{
    if (i > 0 && is_alnum(t[i - 1]))
        return 0;
    size_t p = i;
    while (p < n && is_hex(t[p]))
        p++;
    if (p - i < 12 || (p < n && is_alnum(t[p])))
        return 0;
    return p - i;
}

static size_t match_serial(const char *t, size_t i, size_t n)
{
    // 1-3 capital letters and 8-11 digits: DSi / 3DS serial numbers
    if (i > 0 && is_alnum(t[i - 1]))
        return 0;
    size_t p = i;
    while (p < n && p - i < 3 && t[p] >= 'A' && t[p] <= 'Z')
        p++;
    size_t letters = p - i;
    if (letters == 0)
        return 0;
    size_t d0 = p;
    while (p < n && isdigit((unsigned char)t[p]))
        p++;
    size_t digits = p - d0;
    if (digits < 8 || digits > 11 || (p < n && is_alnum(t[p])))
        return 0;
    return p - i;
}

void dm_scrub(const dm_secrets *k, const char *in, char *out, size_t outlen)
{
    if (!outlen)
        return;
    out[0] = '\0';
    if (!in)
        return;
    size_t n = strlen(in);
    if (n > SCRUB_MAX - 1)
        n = SCRUB_MAX - 1;
    bool hide[SCRUB_MAX], prot[SCRUB_MAX];
    memset(hide, 0, n);
    memset(prot, 0, n);
    // the app's own name is never private, even if a nickname matches it
    static const char app[] = "DS Medic";
    for (size_t i = 0; i + sizeof(app) - 1 <= n; i++)
        if (!strncmp(in + i, app, sizeof(app) - 1))
            for (size_t j = 0; j < sizeof(app) - 1; j++)
                prot[i + j] = true;
    if (k)
    {
        for (int s = 0; s < k->n; s++)
        {
            size_t sl = strlen(k->s[s]);
            for (size_t i = 0; i + sl <= n; i++)
            {
                if (strncasecmp(in + i, k->s[s], sl) != 0)
                    continue;
                // whole words only (a secret's own edges may be punctuation)
                bool left = i == 0 || !is_alnum(in[i - 1]) || !is_alnum(k->s[s][0]);
                bool right = i + sl == n || !is_alnum(in[i + sl]) || !is_alnum(k->s[s][sl - 1]);
                if (left && right)
                    mark(hide, prot, i, i + sl);
            }
        }
    }
    for (size_t i = 0; i < n; i++)
    {
        size_t m;
        if ((m = match_mac(in, i, n)) || (m = match_ipv4(in, i, n)) || (m = match_hexrun(in, i, n)) ||
            (m = match_serial(in, i, n)))
            mark(hide, prot, i, i + m);
    }
    size_t o = 0;
    for (size_t i = 0; i < n && o + 1 < outlen;)
    {
        if (hide[i])
        {
            static const char h[] = "(hidden)";
            for (size_t j = 0; j < sizeof(h) - 1 && o + 1 < outlen; j++)
                out[o++] = h[j];
            while (i < n && hide[i])
                i++;
            continue;
        }
        out[o++] = in[i++];
    }
    out[o] = '\0';
}

// ---------------------------------------------------------------------------
// device ID

void dm_diag_device_id(const uint8_t secret[16], const uint8_t mac[6], uint8_t console_type, char out[20])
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
// JSON

void dm_json_init(dm_json *j, char *buf, size_t cap)
{
    j->buf = buf;
    j->cap = cap;
    j->len = 0;
    j->overflow = cap == 0;
    j->need_comma = false;
    if (cap)
        buf[0] = '\0';
}

static void jput(dm_json *j, const char *s, size_t n)
{
    if (j->overflow || j->len + n + 1 > j->cap)
    {
        j->overflow = true;
        return;
    }
    memcpy(j->buf + j->len, s, n);
    j->len += n;
    j->buf[j->len] = '\0';
}

static void jputs(dm_json *j, const char *s)
{
    jput(j, s, strlen(s));
}

// The font's special glyphs (0x80..) as Unicode.
static const uint16_t k_glyph_uni[12] = { 0x2713, 0x2717, 0x2191, 0x2193, 0x2190, 0x2192,
                                          0x2022, 0x00B0, 0x2665, 0x25B6, 0x26A0, 0x2139 };

static void jstring(dm_json *j, const char *s)
{
    jputs(j, "\"");
    for (const unsigned char *p = (const unsigned char *)s; *p; p++)
    {
        char e[8];
        if (*p == '"' || *p == '\\')
        {
            e[0] = '\\';
            e[1] = (char)*p;
            jput(j, e, 2);
        }
        else if (*p == '\n')
            jputs(j, "\\n");
        else if (*p == '\t')
            jputs(j, "\\t");
        else if (*p < 0x20 || *p == 0x7F)
        {
            snprintf(e, sizeof(e), "\\u%04x", *p);
            jputs(j, e);
        }
        else if (*p >= 0x80)
        {
            unsigned g = *p - 0x80u;
            snprintf(e, sizeof(e), "\\u%04x", g < 12 ? k_glyph_uni[g] : 0x003F);
            jputs(j, e);
        }
        else
            jput(j, (const char *)p, 1);
    }
    jputs(j, "\"");
}

static void jkey(dm_json *j, const char *key)
{
    if (j->need_comma)
        jputs(j, ",");
    if (key)
    {
        jstring(j, key);
        jputs(j, ":");
    }
    j->need_comma = true;
}

void dm_json_obj(dm_json *j, const char *key)
{
    jkey(j, key);
    jputs(j, "{");
    j->need_comma = false;
}

void dm_json_end_obj(dm_json *j)
{
    jputs(j, "}");
    j->need_comma = true;
}

void dm_json_arr(dm_json *j, const char *key)
{
    jkey(j, key);
    jputs(j, "[");
    j->need_comma = false;
}

void dm_json_end_arr(dm_json *j)
{
    jputs(j, "]");
    j->need_comma = true;
}

void dm_json_str(dm_json *j, const char *key, const char *v)
{
    jkey(j, key);
    if (v)
        jstring(j, v);
    else
        jputs(j, "null");
}

void dm_json_int(dm_json *j, const char *key, long long v)
{
    char b[24];
    snprintf(b, sizeof(b), "%lld", v);
    jkey(j, key);
    jputs(j, b);
}

void dm_json_bool(dm_json *j, const char *key, bool v)
{
    jkey(j, key);
    jputs(j, v ? "true" : "false");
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

// level 0: every result line (40 per section); 1: problems first, 12 per
// section; 2: problems only, 6 per section, fewer errors.
static size_t build(const dm_diag_input *in, char *out, size_t cap, int level)
{
    dm_json j;
    dm_json_init(&j, out, cap);
    char t[200];
    dm_json_obj(&j, NULL);
    dm_json_str(&j, "schema", DM_DIAG_SCHEMA);
    dm_json_obj(&j, "app");
    dm_json_str(&j, "name", DM_APP_NAME);
    dm_json_str(&j, "version", in->app_version);
    dm_json_str(&j, "edition", in->edition);
    dm_json_end_obj(&j);

    dm_json_obj(&j, "upload");
    dm_json_str(&j, "trigger", in->trigger);
    snprintf(t, sizeof(t), "%08lX", (unsigned long)in->session);
    dm_json_str(&j, "session", t);
    dm_json_int(&j, "seq", in->seq);
    dm_json_int(&j, "uptime_s", in->uptime_s);
    dm_json_str(&j, "console_time", nz(in->console_time));
    dm_json_end_obj(&j);

    dm_json_obj(&j, "device");
    dm_json_str(&j, "id", nz(in->device_id));
    dm_json_str(&j, "serial", nz(in->serial));
    dm_json_str(&j, "model", nz(in->model));
    dm_json_str(&j, "model_no", nz(in->model_no));
    dm_json_str(&j, "board", nz(in->board));
    dm_json_str(&j, "board_sure", nz(in->board_sure));
    dm_json_str(&j, "mode", nz(in->mode));
    dm_json_bool(&j, "basic", in->basic);
    dm_json_str(&j, "unit", nz(in->unit));
    dm_json_str(&j, "emulator", nz(in->emulator));
    dm_json_str(&j, "region", nz(in->region));
    dm_json_str(&j, "language", nz(in->language));
    dm_json_str(&j, "system_version", nz(in->system_version));
    dm_json_str(&j, "firmware", nz(in->firmware));
    if (in->console_type >= 0)
    {
        snprintf(t, sizeof(t), "%02X", in->console_type & 0xFF);
        dm_json_str(&j, "console_type", t);
    }
    else
        dm_json_str(&j, "console_type", NULL);
    dm_json_int(&j, "ram_mb", in->ram_mb);
    dm_json_str(&j, "storage", nz(in->storage));
    dm_json_str(&j, "flashcart", nz(in->flashcart));
    if (in->battery_pct >= 0)
        dm_json_int(&j, "battery_pct", in->battery_pct);
    else
        dm_json_str(&j, "battery_pct", NULL);
    if (in->charging >= 0)
        dm_json_bool(&j, "charging", in->charging != 0);
    else
        dm_json_str(&j, "charging", NULL);
    dm_json_int(&j, "heap_free_kb", in->heap_free_kb);
    dm_json_int(&j, "fifo_errors", in->fifo_errors);
    dm_json_end_obj(&j);

    dm_json_obj(&j, "overall");
    if (in->overall >= 0)
    {
        dm_json_int(&j, "score", in->overall);
        dm_json_str(&j, "verdict", dm_verdict(in->overall));
    }
    else
    {
        dm_json_str(&j, "score", NULL);
        dm_json_str(&j, "verdict", NULL);
    }
    dm_json_int(&j, "fails", in->fails);
    dm_json_end_obj(&j);

    int per_sec = level == 0 ? 40 : level == 1 ? 12 : 6;
    dm_json_arr(&j, "results");
    for (int i = 0; i < in->nsecs; i++)
    {
        const dm_section *s = in->secs[i];
        if (!s || !s->ran)
            continue;
        dm_json_obj(&j, NULL);
        dm_json_str(&j, "id", s->id);
        dm_json_str(&j, "title", s->title);
        dm_json_str(&j, "status", dm_status_tag(s->status));
        if (s->scored && s->score >= 0)
            dm_json_int(&j, "score", s->score);
        else
            dm_json_str(&j, "score", NULL);
        dm_json_int(&j, "ms", s->run_ms);
        dm_json_int(&j, "pass", s->n_pass);
        dm_json_int(&j, "warn", s->n_warn);
        dm_json_int(&j, "fail", s->n_fail);
        dm_scrub(in->secrets, s->summary, t, sizeof(t));
        dm_json_str(&j, "summary", t);
        dm_json_arr(&j, "lines");
        int used = 0, cut = 0;
        // problems first when the payload has to be shortened
        for (int pass = 0; pass < (level == 0 ? 1 : 2); pass++)
        {
            for (int li = 0; li < s->nlines; li++)
            {
                const dm_line *l = &s->lines[li];
                if (!result_line(l))
                    continue;
                bool prob = problem_line(l);
                if (level > 0 && (pass == 0) != prob)
                    continue;
                if (level == 2 && !prob)
                {
                    cut++;
                    continue;
                }
                if (used >= per_sec)
                {
                    cut++;
                    continue;
                }
                dm_json_arr(&j, NULL);
                dm_json_str(&j, NULL, dm_status_tag((dm_status)l->status));
                dm_scrub(in->secrets, l->text, t, sizeof(t));
                dm_json_str(&j, NULL, t);
                dm_json_end_arr(&j);
                used++;
            }
        }
        dm_json_end_arr(&j);
        dm_json_int(&j, "cut", cut);
        dm_json_end_obj(&j);
    }
    dm_json_end_arr(&j);

    dm_json_arr(&j, "repairs");
    if (in->repairs && in->repairs->ran)
    {
        int used = 0;
        for (int li = 0; li < in->repairs->nlines && used < (level == 2 ? 10 : 40); li++)
        {
            const dm_line *l = &in->repairs->lines[li];
            if (l->status == ST_NONE && l->kind != LN_TEXT)
                continue;
            dm_json_arr(&j, NULL);
            dm_json_str(&j, NULL, l->status == ST_NONE ? "" : dm_status_tag((dm_status)l->status));
            dm_scrub(in->secrets, l->text, t, sizeof(t));
            dm_json_str(&j, NULL, t);
            dm_json_end_arr(&j);
            used++;
        }
    }
    dm_json_end_arr(&j);

    dm_json_arr(&j, "errors");
    int maxerr = level == 2 ? 8 : 32;
    for (int i = 0; i < in->nerrors && i < maxerr; i++)
    {
        dm_scrub(in->secrets, in->errors[i], t, sizeof(t));
        dm_json_str(&j, NULL, t);
    }
    dm_json_end_arr(&j);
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
    if (in->overall >= 0)
    {
        snprintf(line, sizeof(line), "Health %d %s, %d failed\n", in->overall, dm_verdict(in->overall), in->fails);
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
        if (s->scored && s->score >= 0)
            snprintf(item, sizeof(item), "%s%s %c%d", l ? " " : "", s->id, status_letter(s->status), s->score);
        else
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

// ---------------------------------------------------------------------------
// HTTP

size_t dm_http_post_head(const dm_url *u, size_t body_len, const char *user_agent, char *out, size_t len)
{
    char host[80];
    if (u->port != 80)
        snprintf(host, sizeof(host), "%s:%u", u->host, (unsigned)u->port);
    else
        snprintf(host, sizeof(host), "%s", u->host);
    int n = snprintf(out, len,
                     "POST %s HTTP/1.0\r\nHost: %s\r\nUser-Agent: %s\r\nContent-Type: application/json\r\n"
                     "Content-Length: %lu\r\nConnection: close\r\n\r\n",
                     u->path, host, user_agent, (unsigned long)body_len);
    if (n < 0 || (size_t)n >= len)
        return 0;
    return (size_t)n;
}

size_t dm_http_get_head(const dm_url *u, const char *user_agent, char *out, size_t len)
{
    char host[80];
    if (u->port == 80)
        snprintf(host, sizeof(host), "%s", u->host);
    else
        snprintf(host, sizeof(host), "%s:%u", u->host, (unsigned)u->port);
    int n = snprintf(out, len,
                     "GET %s HTTP/1.0\r\nHost: %s\r\nUser-Agent: %s\r\nAccept: */*\r\nConnection: close\r\n\r\n",
                     u->path, host, user_agent);
    if (n < 0 || (size_t)n >= len)
        return 0;
    return (size_t)n;
}

const char *dm_http_body(const char *resp)
{
    const char *b = resp ? strstr(resp, "\r\n\r\n") : NULL;
    return b ? b + 4 : "";
}

long dm_http_content_length(const char *resp)
{
    static const char key[] = "\r\ncontent-length:";
    const char *end = resp ? strstr(resp, "\r\n\r\n") : NULL;
    if (!end)
        return -1;
    for (const char *p = resp; p < end; p++)
    {
        size_t i = 0;
        while (key[i] && p[i] && (p[i] | (p[i] >= 'A' && p[i] <= 'Z' ? 0x20 : 0)) == key[i])
            i++;
        if (key[i])
            continue;
        p += i;
        while (*p == ' ' || *p == '\t')
            p++;
        if (*p < '0' || *p > '9')
            return -1;
        long v = 0;
        for (; *p >= '0' && *p <= '9'; p++)
        {
            if (v > 100000000L)
                return -1;
            v = v * 10 + (*p - '0');
        }
        return v;
    }
    return -1;
}

bool dm_diag_answer_id(const char *body, char *out, size_t len)
{
    if (len)
        out[0] = '\0';
    if (!body)
        return false;
    const char *p = strstr(body, "\"id\"");
    if (!p)
        return false;
    p += 4;
    while (*p == ' ' || *p == '\t')
        p++;
    if (*p++ != ':')
        return false;
    while (*p == ' ' || *p == '\t')
        p++;
    if (*p++ != '"')
        return false;
    size_t n = 0;
    while (p[n] && p[n] != '"')
    {
        char c = p[n];
        if (!(isalnum((unsigned char)c) || c == '-' || c == '_') || n >= 32)
            return false;
        n++;
    }
    if (p[n] != '"' || n == 0 || n + 1 > len)
        return false;
    memcpy(out, p, n);
    out[n] = '\0';
    return true;
}
