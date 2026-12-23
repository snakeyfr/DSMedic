// DS Medic - plain-text diagnostic report.
// SPDX-License-Identifier: MIT
#include "reportfile.h"

#include <string.h>

#define REPORT_WIDTH 78

static const char *RULE = "==============================================================================";
static const char *THIN = "------------------------------------------------------------------------------";

void dm_report_line(const dm_line *l, char *out, size_t len)
{
    const char *t = l->text;
    switch (l->kind)
    {
        case LN_HEAD:
            snprintf(out, len, "  -- %s --", t);
            break;
        case LN_NOTE:
            snprintf(out, len, "         %s", t);
            break;
        case LN_BAR:
        {
            char bar[21];
            int fill = l->bar / 5;
            for (int i = 0; i < 20; i++)
                bar[i] = i < fill ? '#' : '.';
            bar[20] = '\0';
            if (l->status != ST_NONE)
                snprintf(out, len, "  [%s] [%s] %3d%% %s", dm_status_tag((dm_status)l->status), bar, l->bar, t);
            else
                snprintf(out, len, "         [%s] %3d%% %s", bar, l->bar, t);
            break;
        }
        case LN_KV:
        {
            int klen = l->keylen;
            char key[64];
            int n = klen < (int)sizeof(key) - 1 ? klen : (int)sizeof(key) - 1;
            memcpy(key, t, (size_t)n);
            key[n] = '\0';
            const char *val = t + klen;
            if (*val == ':')
                val++;
            while (*val == ' ')
                val++;
            char dots[32];
            int pad = 18 - n;
            if (pad < 1)
                pad = 1;
            for (int i = 0; i < pad && i < 31; i++)
                dots[i] = '.';
            dots[pad < 31 ? pad : 31] = '\0';
            if (l->status != ST_NONE)
                snprintf(out, len, "  [%s] %s %s %s", dm_status_tag((dm_status)l->status), key, dots, val);
            else
                snprintf(out, len, "         %s %s %s", key, dots, val);
            break;
        }
        default:
            if (l->status != ST_NONE)
                snprintf(out, len, "  [%s] %s", dm_status_tag((dm_status)l->status), t);
            else
                snprintf(out, len, "         %s", t);
    }
}

static void put_wrapped(FILE *f, const char *s)
{
    size_t len = strlen(s);
    if (len <= REPORT_WIDTH)
    {
        fprintf(f, "%s\n", s);
        return;
    }
    // continuation lines are indented under the text
    size_t indent = 0;
    while (indent < len && s[indent] == ' ')
        indent++;
    if (strncmp(s + indent, "[", 1) == 0 && len > indent + 7)
        indent += 7;
    if (indent > 30)
        indent = 9;
    size_t pos = 0;
    bool first = true;
    while (pos < len)
    {
        size_t room = REPORT_WIDTH - (first ? 0 : indent);
        size_t n = len - pos;
        if (n > room)
        {
            n = room;
            size_t back = n;
            while (back > room / 2 && s[pos + back] != ' ')
                back--;
            if (back > room / 2)
                n = back;
        }
        if (!first)
            fprintf(f, "%*s", (int)indent, "");
        fprintf(f, "%.*s\n", (int)n, s + pos);
        pos += n;
        while (pos < len && s[pos] == ' ')
            pos++;
        first = false;
    }
}

bool dm_report_write(FILE *f, const dm_report_meta *m, dm_section *const *secs, int n)
{
    char buf[320];
    int fails = 0;
    int overall = dm_overall_score(secs, n, &fails);
    fprintf(f, "%s\n", RULE);
    fprintf(f, "                  DS Medic Diagnostic Report v%s\n", DM_VERSION_STR);
    fprintf(f, "%s\n", RULE);
    fprintf(f, "Build     : %s\n", m->edition ? m->edition : "-");
    fprintf(f, "Console   : %s%s%s%s\n", m->console ? m->console : "-", m->mode ? " (" : "", m->mode ? m->mode : "",
            m->mode ? ")" : "");
    fprintf(f, "Generated : %s (console clock)\n", m->datetime ? m->datetime : "unknown");
    if (m->boot)
        fprintf(f, "Run from  : %s\n", m->boot);
    fprintf(f, "\nPost this file when asking for help on forums or Reddit.\n");
    if (m->privacy)
        fprintf(f, "Serial numbers, MAC/IP addresses, names and SSIDs are hidden.\n");
    if (m->cached)
        fprintf(f, "Some sections were reused from earlier in this session (cached).\n");
    fprintf(f, "\n%s\n", THIN);
    if (overall >= 0)
        fprintf(f, "OVERALL HEALTH: %d/100 - %s\n", overall, dm_verdict(overall));
    else
        fprintf(f, "OVERALL HEALTH: not rated (no scored checks ran)\n");
    if (overall >= 0)
        fprintf(f, "%s\n", dm_verdict_hint(overall));
    fprintf(f, "%s\n\nSummary:\n", THIN);
    for (int i = 0; i < n; i++)
    {
        const dm_section *s = secs[i];
        char dots[40];
        int pad = 30 - (int)strlen(s->title);
        if (pad < 2)
            pad = 2;
        for (int k = 0; k < pad && k < 39; k++)
            dots[k] = '.';
        dots[pad < 39 ? pad : 39] = '\0';
        if (!s->ran)
            fprintf(f, "  %s %s not run\n", s->title, dots);
        else if (s->score >= 0)
            fprintf(f, "  %s %s %3d/100 %-9s [%s]\n", s->title, dots, s->score, dm_verdict(s->score),
                    dm_status_tag(s->status));
        else
            fprintf(f, "  %s %s info     %-9s [%s]\n", s->title, dots, "", dm_status_tag(s->status));
    }
    for (int i = 0; i < n; i++)
    {
        const dm_section *s = secs[i];
        if (!s->ran)
            continue;
        fprintf(f, "\n%s\n", RULE);
        if (s->score >= 0)
            fprintf(f, "[%s]  Score: %d/100 (%s)  Status: %s", s->title, s->score, dm_verdict(s->score),
                    dm_status_tag(s->status));
        else
            fprintf(f, "[%s]  Status: %s", s->title, dm_status_tag(s->status));
        if (s->run_ms)
            fprintf(f, "  (%lu ms)", (unsigned long)s->run_ms);
        fprintf(f, "\n%s\n", RULE);
        for (int k = 0; k < s->nlines; k++)
        {
            dm_report_line(&s->lines[k], buf, sizeof(buf));
            put_wrapped(f, buf);
        }
    }
    fprintf(f, "\n%s\n", RULE);
    fprintf(f, "END OF DS MEDIC DIAGNOSTIC REPORT\n");
    fprintf(f, "%s\n", RULE);
    return !ferror(f);
}
