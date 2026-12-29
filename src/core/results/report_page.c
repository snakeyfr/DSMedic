// DS Medic - the report as a web page (DSMedic_Report.html): the same results
// as in the text file, easier to read on a phone or a PC. It is one file
// without scripts, and it loads nothing from anywhere.
// SPDX-License-Identifier: MIT
#include "reportfile.h"

#include <string.h>

// The colours are the app's "Ocean" (src/app/ui/look.c), light or dark like the browser.
static const char k_style[] =
    ":root{color-scheme:light dark;--bg:#ecf3fa;--panel:#fff;--line:#b2c8e0;--text:#12223c;--dim:#384c68;"
    "--bar:#122e58;--pass:#0c742c;--warn:#925200;--fail:#bc2018;--info:#08647c;--skip:#586474}\n"
    "@media(prefers-color-scheme:dark){:root{--bg:#0b1626;--panel:#13233a;--line:#2b4464;--text:#e6eefa;"
    "--dim:#a9bcd6;--pass:#6fd58d;--warn:#f0b45c;--fail:#ff9187;--info:#74cde4;--skip:#a4b0c4}}\n"
    "body{margin:0;background:var(--bg);color:var(--text);font:16px/1.5 system-ui,sans-serif}\n"
    "header{background:var(--bar);color:#fff;padding:20px max(16px,calc(50% - 410px))}\n"
    "header h1{margin:0;font-size:1.4em}\n"
    "header p{margin:4px 0 0}\n"
    "main{max-width:820px;margin:auto;padding:8px 16px 32px}\n"
    "section{background:var(--panel);border:1px solid var(--line);border-radius:12px;padding:12px 16px;margin:16px 0}\n"
    "h2{margin:0 0 8px;font-size:1.15em}\n"
    "h3{margin:16px 0 4px;font-size:1em}\n"
    "table{border-collapse:collapse;width:100%}\n"
    "td{padding:4px 12px 4px 0;vertical-align:top;border-top:1px solid var(--line);overflow-wrap:anywhere}\n"
    "td:first-child{width:3.5em}\n"
    ".note{color:var(--dim)}\n"
    "b.PASS{color:var(--pass)}b.WARN{color:var(--warn)}b.FAIL{color:var(--fail)}b.INFO{color:var(--info)}"
    "b.SKIP{color:var(--skip)}\n";

// The text of a line may hold anything, also what a file on the card is called: nothing in it may count as HTML.
static void put_text(FILE *f, const char *s, size_t n)
{
    for (; n && *s; s++, n--)
        if (*s == '&')
            fputs("&amp;", f);
        else if (*s == '<')
            fputs("&lt;", f);
        else if (*s == '>')
            fputs("&gt;", f);
        else if (*s == '"')
            fputs("&quot;", f);
        else
            fputc(*s, f);
}

static void put(FILE *f, const char *before, const char *s, const char *after)
{
    fputs(before, f);
    put_text(f, s ? s : "-", (size_t)-1);
    fputs(after, f);
}

static void put_status(FILE *f, dm_status st)
{
    if (st == ST_NONE)
        return;
    fprintf(f, "<b class=\"%s\">%s</b>", dm_status_tag(st), dm_status_tag(st));
}

static void put_line(FILE *f, const dm_line *l)
{
    fputs("<tr><td>", f);
    put_status(f, (dm_status)l->status);
    if (l->kind == LN_KV)
    {
        const char *value = l->text + l->keylen;
        value += strspn(value, ": ");
        fputs("<td>", f);
        put_text(f, l->text, l->keylen);
        put(f, "<td>", value, "\n");
        return;
    }
    fprintf(f, "<td colspan=\"2\"%s>", l->kind == LN_NOTE ? " class=\"note\"" : "");
    if (l->kind == LN_BAR)
        fprintf(f, "<progress max=\"100\" value=\"%d\"></progress> %d%% ", l->bar, l->bar);
    put(f, "", l->text, "\n");
}

static void put_section(FILE *f, const dm_section *s, int number)
{
    fprintf(f, "<section id=\"s%d\">\n", number);
    put(f, "<h2>", s->title, " ");
    put_status(f, s->status);
    fputs("</h2>\n", f);
    bool table = false;
    for (int i = 0; i < s->nlines; i++)
    {
        const bool head = s->lines[i].kind == LN_HEAD;
        if (head == table) // a heading ends the table, and the line after one starts the next
        {
            fputs(table ? "</table>\n" : "<table>\n", f);
            table = !table;
        }
        if (head)
            put(f, "<h3>", s->lines[i].text, "</h3>\n");
        else
            put_line(f, &s->lines[i]);
    }
    fputs(table ? "</table>\n</section>\n" : "</section>\n", f);
}

static void put_summary(FILE *f, dm_section *const *secs, int n)
{
    const dm_counts c = dm_count_results(secs, n);
    fputs("<section>\n<h2>Summary</h2>\n", f);
    if (c.good + c.look + c.bad)
        fprintf(f, "<p>%d with a problem, %d to check, %d fine</p>\n", c.bad, c.look, c.good);
    else
        fputs("<p>No check was run.</p>\n", f);
    fputs("<table>\n", f);
    for (int i = 0; i < n; i++)
    {
        if (!secs[i]->ran)
            continue;
        fputs("<tr><td>", f);
        put_status(f, secs[i]->status);
        fprintf(f, "<td><a href=\"#s%d\">", i);
        put(f, "", secs[i]->title, "</a>");
        put(f, "<td>", secs[i]->summary, "\n");
    }
    fputs("</table>\n</section>\n", f);
}

bool dm_report_write_page(FILE *f, const dm_report_meta *m, dm_section *const *secs, int n)
{
    fputs("<!DOCTYPE html>\n<html lang=\"en\">\n<meta charset=\"utf-8\">\n"
          "<meta name=\"viewport\" content=\"width=device-width\">\n"
          "<meta http-equiv=\"Content-Security-Policy\" content=\"default-src 'none'; style-src 'unsafe-inline'\">\n"
          "<title>DS Medic report</title>\n<style>\n",
          f);
    fputs(k_style, f);
    fputs("</style>\n<header>\n<h1>DS Medic report</h1>\n", f);
    put(f, "<p>", m->console, "");
    if (m->mode)
        put(f, ", ", m->mode, "");
    put(f, "</p>\n<p>", m->datetime, " (console clock)</p>\n");
    put(f, "<p>DS Medic " DM_VERSION_FULL ", ", m->edition, "</p>\n");
    if (m->privacy)
        fputs("<p>Serial numbers, MAC/IP addresses, names and SSIDs are hidden.</p>\n", f);
    fputs("</header>\n<main>\n", f);
    put_summary(f, secs, n);
    for (int i = 0; i < n; i++)
        if (secs[i]->ran)
            put_section(f, secs[i], i);
    fputs("</main>\n</html>\n", f);
    return !ferror(f);
}
