// DS Medic - settings file and INI editor.
// SPDX-License-Identifier: MIT
#include "settings.h"
#include "unlock.h"
#include "update.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

void dm_settings_defaults(dm_settings *s)
{
    memset(s, 0, sizeof(*s));
    s->diag_consent = DM_CONSENT_UNSET;
    s->ask_after_tests = s->ask_updates = s->ask_thorough = true;
    s->unlock = DM_CONSENT_UNSET;
    dm_strlcpy(s->theme, "ocean", sizeof(s->theme));
    dm_strlcpy(s->language, "console", sizeof(s->language));
}

static bool parse_bool(const char *v, bool *out)
{
    if (!strcmp(v, "on") || !strcmp(v, "1") || !strcmp(v, "yes") || !strcmp(v, "true"))
        *out = true;
    else if (!strcmp(v, "off") || !strcmp(v, "0") || !strcmp(v, "no") || !strcmp(v, "false"))
        *out = false;
    else
        return false;
    return true;
}

static int hexval(char c)
{
    if (c >= '0' && c <= '9')
        return c - '0';
    if (c >= 'a' && c <= 'f')
        return c - 'a' + 10;
    if (c >= 'A' && c <= 'F')
        return c - 'A' + 10;
    return -1;
}

static bool printable_value(const char *v)
{
    for (const char *p = v; *p; p++)
        if ((unsigned char)*p < 0x20 || (unsigned char)*p > 0x7E)
            return false;
    return true;
}

// Trims spaces and tabs in place; returns the start.
static char *trim(char *s)
{
    while (*s == ' ' || *s == '\t')
        s++;
    size_t n = strlen(s);
    while (n && (s[n - 1] == ' ' || s[n - 1] == '\t' || s[n - 1] == '\r'))
        s[--n] = '\0';
    return s;
}

void dm_settings_parse(dm_settings *s, const char *text)
{
    const char *p = text;
    while (p && *p)
    {
        const char *e = strchr(p, '\n');
        size_t len = e ? (size_t)(e - p) : strlen(p);
        char line[200];
        if (len < sizeof(line))
        {
            memcpy(line, p, len);
            line[len] = '\0';
            char *l = trim(line);
            char *eq = strchr(l, '=');
            if (l[0] != ';' && l[0] != '#' && eq)
            {
                *eq = '\0';
                char *k = trim(l), *v = trim(eq + 1);
                bool b;
                if (!strcmp(k, "diagnostics") && parse_bool(v, &b))
                    s->diag_consent = b ? DM_CONSENT_IN : DM_CONSENT_OUT;
                else if (!strcmp(k, "ask_after_tests") && parse_bool(v, &b))
                    s->ask_after_tests = b;
                else if (!strcmp(k, "ask_updates") && parse_bool(v, &b))
                    s->ask_updates = b;
                else if (!strcmp(k, "thorough") && parse_bool(v, &b))
                    s->thorough = b;
                else if (!strcmp(k, "ask_thorough") && parse_bool(v, &b))
                    s->ask_thorough = b;
                else if (!strcmp(k, "dsi_mode_notice") && parse_bool(v, &b))
                    s->no_build_notice = !b;
                else if (!strcmp(k, "experimental") && parse_bool(v, &b))
                    s->experimental = b;
                else if (!strcmp(k, "server") && strlen(v) < sizeof(s->server) && printable_value(v))
                    dm_strlcpy(s->server, v, sizeof(s->server));
                else if (!strcmp(k, "server_key")) // a wrong one is reported when it is used, never skipped
                    dm_strlcpy(s->server_key, strlen(v) < sizeof(s->server_key) && printable_value(v) ? v : "?",
                               sizeof(s->server_key));
                else if (!strcmp(k, "told_server") && parse_bool(v, &b))
                    s->told_server = b;
                else if (!strcmp(k, "theme") && strlen(v) < sizeof(s->theme) && printable_value(v))
                    dm_strlcpy(s->theme, v, sizeof(s->theme));
                else if (!strcmp(k, "language") && strlen(v) < sizeof(s->language) && printable_value(v))
                    dm_strlcpy(s->language, v, sizeof(s->language));
                else if (!strcmp(k, "last_version") && strlen(v) < sizeof(s->last_version) && printable_value(v))
                    dm_strlcpy(s->last_version, v, sizeof(s->last_version));
                else if (!strcmp(k, "uploads"))
                    s->uploads = (uint32_t)strtoul(v, NULL, 10);
                else if (!strcmp(k, "reports"))
                    s->reports = (uint32_t)strtoul(v, NULL, 10);
                else if (!strcmp(k, "updates"))
                    s->branch = dm_branch_read(v);
                else if (!strcmp(k, "unlocked_features") && parse_bool(v, &b))
                    s->unlock = b ? DM_CONSENT_IN : DM_CONSENT_OUT;
                else if (!strcmp(k, "blocked") && parse_bool(v, &b))
                    s->blocked = b;
                else if (!strcmp(k, "unlocked"))
                    s->had_unlocked = v[0] != 0;
                else if (!strcmp(k, "last_message"))
                    s->last_message = (uint32_t)strtoul(v, NULL, 10);
                else if (!strcmp(k, "device_secret") && strlen(v) == 32)
                {
                    uint8_t sec[16];
                    bool ok = true;
                    for (int i = 0; i < 16 && ok; i++)
                    {
                        const int hi = hexval(v[i * 2]), lo = hexval(v[i * 2 + 1]);
                        ok = hi >= 0 && lo >= 0;
                        if (ok)
                            sec[i] = (uint8_t)(hi << 4 | lo);
                    }
                    if (ok)
                    {
                        memcpy(s->secret, sec, 16);
                        s->have_secret = true;
                    }
                }
            }
        }
        p = e ? e + 1 : NULL;
    }
}

static const char *consent_word(int c)
{
    return c == DM_CONSENT_IN ? "on" : c == DM_CONSENT_OUT ? "off" : "unset";
}

size_t dm_settings_format(const dm_settings *s, char *out, size_t len)
{
    char sec[33] = "";
    if (s->have_secret)
        for (int i = 0; i < 16; i++)
            snprintf(sec + i * 2, 3, "%02x", s->secret[i]);
    int n = snprintf(out, len,
                     "; DS Medic settings\r\n"
                     "; diagnostics: on = OK, off = opted out\r\n"
                     "diagnostics=%s\r\n"
                     "ask_after_tests=%s\r\n"
                     "ask_updates=%s\r\n"
                     "thorough=%s\r\n"
                     "ask_thorough=%s\r\n"
                     "theme=%s\r\n"
                     "language=%s\r\n"
                     "last_version=%s\r\n"
                     "uploads=%lu\r\n"
                     "reports=%lu\r\n"
                     "told_server=%s\r\n"
                     "updates=%s\r\n"
                     "unlocked_features=%s\r\n"
                     "last_message=%lu\r\n"
                     "%s%s%s"
                     "%s%s%s"
                     "%s%s%s"
                     "%s%s%s",
                     consent_word(s->diag_consent), s->ask_after_tests ? "on" : "off",
                     s->ask_updates ? "on" : "off", s->thorough ? "on" : "off", s->ask_thorough ? "on" : "off",
                     s->theme, s->language,
                     s->last_version, (unsigned long)s->uploads, (unsigned long)s->reports,
                     s->told_server ? "yes" : "no", dm_branch_id((dm_branch)s->branch), consent_word(s->unlock),
                     (unsigned long)s->last_message, s->no_build_notice ? "dsi_mode_notice=off\r\n" : "",
                     s->experimental ? "experimental=on\r\n" : "", s->blocked ? "blocked=yes\r\n" : "",
                     s->have_secret ? "device_secret=" : "", sec, s->have_secret ? "\r\n" : "",
                     s->server[0] ? "server=" : "", s->server, s->server[0] ? "\r\n" : "",
                     s->server_key[0] ? "server_key=" : "", s->server_key, s->server_key[0] ? "\r\n" : "");
    if (n < 0 || (size_t)n >= len)
        return 0;
    return (size_t)n;
}

// ---------------------------------------------------------------------------
// INI editing

typedef struct
{
    const char *start; // first byte of the line
    const char *end;   // end of the content (before \r\n / \n)
    const char *next;  // first byte of the next line (or the final NUL)
} ini_line;

static bool next_line(const char **p, ini_line *l)
{
    if (!**p)
        return false;
    l->start = *p;
    const char *e = strchr(*p, '\n');
    l->next = e ? e + 1 : *p + strlen(*p);
    l->end = e ? e : l->next;
    if (l->end > l->start && l->end[-1] == '\r')
        l->end--;
    *p = l->next;
    return true;
}

static const char *skip_ws(const char *a, const char *b)
{
    while (a < b && (*a == ' ' || *a == '\t'))
        a++;
    return a;
}

static const char *rskip_ws(const char *a, const char *b)
{
    while (b > a && (b[-1] == ' ' || b[-1] == '\t'))
        b--;
    return b;
}

static bool span_eq(const char *a, const char *b, const char *s)
{
    size_t n = strlen(s);
    if ((size_t)(b - a) != n)
        return false;
    for (size_t i = 0; i < n; i++)
        if (tolower((unsigned char)a[i]) != tolower((unsigned char)s[i]))
            return false;
    return true;
}

// Section header: returns true and the name span.
static bool is_section(const ini_line *l, const char **na, const char **nb)
{
    const char *a = skip_ws(l->start, l->end), *b = rskip_ws(a, l->end);
    if (b - a < 2 || *a != '[' || b[-1] != ']')
        return false;
    *na = skip_ws(a + 1, b - 1);
    *nb = rskip_ws(*na, b - 1);
    return true;
}

// Key line: returns true, the key span and where the value starts/ends.
static bool is_key(const ini_line *l, const char *key, const char **va, const char **vb)
{
    const char *a = skip_ws(l->start, l->end);
    if (a == l->end || *a == ';' || *a == '#' || *a == '[')
        return false;
    const char *eq = memchr(a, '=', (size_t)(l->end - a));
    if (!eq)
        return false;
    if (!span_eq(a, rskip_ws(a, eq), key))
        return false;
    *va = skip_ws(eq + 1, l->end);
    *vb = rskip_ws(*va, l->end);
    return true;
}

int dm_ini_get(const char *text, const char *section, const char *key, char *out, size_t outlen)
{
    const char *p = text;
    ini_line l;
    bool in = false;
    while (next_line(&p, &l))
    {
        const char *na, *nb, *va, *vb;
        if (is_section(&l, &na, &nb))
        {
            in = span_eq(na, nb, section);
            continue;
        }
        if (in && is_key(&l, key, &va, &vb))
        {
            size_t n = (size_t)(vb - va);
            if (outlen)
            {
                size_t c = DM_MIN(n, outlen - 1);
                memcpy(out, va, c);
                out[c] = '\0';
            }
            return (int)n;
        }
    }
    if (outlen)
        out[0] = '\0';
    return -1;
}

typedef struct
{
    char *o;
    size_t cap, len;
    bool overflow;
} obuf;

static void put(obuf *b, const char *s, size_t n)
{
    if (b->overflow || b->len + n + 1 > b->cap)
    {
        b->overflow = true;
        return;
    }
    memcpy(b->o + b->len, s, n);
    b->len += n;
    b->o[b->len] = '\0';
}

static void puts_(obuf *b, const char *s)
{
    put(b, s, strlen(s));
}

// Makes sure that the line written last has ended.
static void end_line(obuf *b, const char *nl)
{
    if (!b->overflow && b->len && b->o[b->len - 1] == '\n')
        return;
    puts_(b, !b->overflow && b->len && b->o[b->len - 1] == '\r' ? "\n" : nl);
}

size_t dm_ini_set(const char *text, const char *section, const char *key, const char *value, char *out,
                  size_t outlen)
{
    obuf b = { out, outlen, 0, outlen == 0 };
    if (outlen)
        out[0] = '\0';
    // the file's line ending and key style
    const char *nl = strstr(text, "\r\n") ? "\r\n" : "\n";
    const char *sep = strstr(text, " = ") ? " = " : "=";

    const char *p = text;
    ini_line l;
    bool in = false, done = false, seen_section = false;
    while (next_line(&p, &l))
    {
        const char *na, *nb, *va, *vb;
        if (is_section(&l, &na, &nb))
        {
            in = span_eq(na, nb, section);
            if (in)
                seen_section = true;
        }
        else if (in && !done && is_key(&l, key, &va, &vb))
        {
            put(&b, l.start, (size_t)(va - l.start));
            puts_(&b, value);
            put(&b, vb, (size_t)(l.next - vb));
            done = true;
            continue;
        }
        put(&b, l.start, (size_t)(l.next - l.start));
        if (in && !done)
        {
            // The key is missing: add it as the section's last line, just
            // before the next section (or the end of the file).
            const char *q = l.next;
            ini_line nx;
            const char *na2, *nb2;
            bool section_ends = !*q;
            if (!section_ends)
            {
                const char *qq = q;
                next_line(&qq, &nx);
                section_ends = is_section(&nx, &na2, &nb2);
            }
            if (section_ends)
            {
                end_line(&b, nl); // it may be the file's last line, without a line break
                puts_(&b, key);
                puts_(&b, sep);
                puts_(&b, value);
                puts_(&b, nl);
                done = true;
            }
        }
    }
    if (!done && !seen_section)
    {
        if (b.len)
            end_line(&b, nl);
        puts_(&b, "[");
        puts_(&b, section);
        puts_(&b, "]");
        puts_(&b, nl);
        puts_(&b, key);
        puts_(&b, sep);
        puts_(&b, value);
        puts_(&b, nl);
        done = true;
    }
    if (b.overflow || !done)
        return 0;
    return b.len;
}

// ---------------------------------------------------------------------------
// TWiLight Menu++ autorun

bool dm_twlm_path_ok(const char *p)
{
    size_t n = p ? strlen(p) : 0;
    if (n < 9 || n > 200 || strncmp(p, "sd:/", 4) != 0 || strcasecmp(p + n - 4, ".nds") != 0)
        return false;
    for (size_t i = 0; i < n; i++)
        if ((unsigned char)p[i] < 0x20 || p[i] == ';' || p[i] == '[' || p[i] == ']' || p[i] == '\\')
            return false; // nothing that would break the ini line
    return true;
}

size_t dm_twlm_autorun(const char *ini, const char *rom_path, char *out, size_t outlen)
{
    if (!dm_twlm_path_ok(rom_path) || outlen == 0)
        return 0;
    static const char *const keys[4] = { "AUTORUNGAME", "PREVIOUS_USED_DEVICE", "ROM_PATH", "LAUNCH_TYPE" };
    const char *vals[4] = { "1", "0", rom_path, "2" };
    char *tmp = malloc(outlen);
    if (!tmp)
        return 0;
    size_t n = 0;
    bool ok = dm_strlcpy(tmp, ini, outlen) < outlen;
    for (int i = 0; i < 4 && ok; i++)
    {
        n = dm_ini_set(tmp, "SRLOADER", keys[i], vals[i], out, outlen);
        ok = n > 0;
        if (ok)
            memcpy(tmp, out, n + 1);
    }
    free(tmp);
    return ok && dm_twlm_autorun_on(out, rom_path) ? n : 0;
}

bool dm_twlm_autorun_on(const char *ini, const char *rom_path)
{
    char v[208];
    if (dm_ini_get(ini, "SRLOADER", "AUTORUNGAME", v, sizeof(v)) < 0 || atoi(v) != 1)
        return false;
    if (dm_ini_get(ini, "SRLOADER", "LAUNCH_TYPE", v, sizeof(v)) < 0 || atoi(v) != 2)
        return false;
    if (dm_ini_get(ini, "SRLOADER", "PREVIOUS_USED_DEVICE", v, sizeof(v)) >= 0 && atoi(v) != 0)
        return false;
    return dm_ini_get(ini, "SRLOADER", "ROM_PATH", v, sizeof(v)) >= 0 && !strcmp(v, rom_path);
}
