// DS Medic - shows a result, or any other page to read: its lines on the top
// screen, and on the bottom one how it went, what was the worst, and buttons.
// Several pages (System Info) get a button each instead.
// SPDX-License-Identifier: MIT
#include "app.h"
#include "lang.h"
#include "plain.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define VCOLS 41
#define VROWS 17
#define VROW_H 10
#define VTOP 20

typedef struct
{
    uint8_t kind;   // dm_linekind
    uint8_t status; // shown only on the first row of a line
    uint8_t first;
    uint8_t bar;
    uint8_t keylen; // KV: key length on this row (first row only)
    uint8_t col;    // start column
    char text[64];
} vrow;

static vrow *g_rows;
static int g_nrows, g_caprows;

// There is no memory for another row: the page ends here, and says why.
static void end_rows(void)
{
    if (!g_nrows)
        return;
    vrow *last = &g_rows[g_nrows - 1];
    *last = (vrow){ .kind = LN_TEXT, .status = ST_WARN, .first = true, .col = 2 };
    dm_strlcpy(last->text, tr("Not enough memory"), sizeof(last->text));
}

// Returns the new row, or NULL when there is no memory for it.
static vrow *push_row(uint8_t kind, uint8_t status, bool first, uint8_t col, const char *text, int keylen, int bar)
{
    if (g_nrows == g_caprows)
    {
        int nc = g_caprows ? g_caprows * 2 : 64;
        vrow *n = realloc(g_rows, (size_t)nc * sizeof(vrow));
        if (!n)
        {
            end_rows();
            return NULL;
        }
        g_rows = n;
        g_caprows = nc;
    }
    vrow *r = &g_rows[g_nrows++];
    r->kind = kind;
    r->status = status;
    r->first = first;
    r->col = col;
    r->keylen = (uint8_t)keylen;
    r->bar = (uint8_t)bar;
    dm_strlcpy(r->text, text, sizeof(r->text));
    return r;
}

static void wrap_into(uint8_t kind, uint8_t status, uint8_t col, uint8_t cont_col, const char *text)
{
    char lines[24][64];
    int width = VCOLS - col;
    int n = ui_wrap(text, width, lines, 24);
    if (n == 0)
    {
        push_row(kind, status, true, col, "", 0, 0);
        return;
    }
    push_row(kind, status, true, col, lines[0], 0, 0);
    if (n > 1)
    {
        // re-wrap the remainder at the continuation width
        const char *rest = text;
        size_t used = strlen(lines[0]);
        rest += used;
        while (*rest == ' ')
            rest++;
        n = ui_wrap(rest, VCOLS - cont_col, lines, 24);
        for (int i = 0; i < n; i++)
            push_row(kind, status, false, cont_col, lines[i], 0, 0);
    }
}

// A page to read (About, the changelog) has only headings and texts.
static bool only_text(const dm_section *s)
{
    for (int i = 0; i < s->nlines; i++)
        if (s->lines[i].status > ST_INFO || (s->lines[i].kind != LN_HEAD && s->lines[i].kind != LN_TEXT))
            return false;
    return true;
}

static void layout(const dm_section *s)
{
    g_nrows = 0;
    if (!s->ran)
    {
        push_row(LN_NOTE, ST_NONE, true, 0, tr("Not run yet."), 0, 0);
        push_row(LN_NOTE, ST_NONE, true, 0, tr("Press X (or tap Run) to start it."), 0, 0);
        return;
    }
    bool airy = only_text(s);
    for (int i = 0; i < s->nlines; i++)
    {
        const dm_line *l = &s->lines[i];
        bool has = l->status != ST_NONE;
        if (airy && i && l->kind == LN_HEAD)
            push_row(LN_TEXT, ST_NONE, true, 0, "", 0, 0);
        int kl;
        const char *text = dm_line_shown(l, &kl);
        switch (l->kind)
        {
            case LN_HEAD:
                push_row(LN_HEAD, ST_NONE, true, 0, text, 0, 0);
                break;
            case LN_NOTE:
                wrap_into(LN_NOTE, ST_NONE, 4, 4, text);
                break;
            case LN_BAR:
                wrap_into(LN_TEXT, l->status, has ? 2 : 0, has ? 2 : 0, text);
                push_row(LN_BAR, ST_NONE, false, has ? 2 : 0, "", 0, l->bar);
                break;
            case LN_KV:
            {
                const char *val = text + kl;
                if (*val == ':')
                    val++;
                while (*val == ' ')
                    val++;
                char key[48];
                int n = kl < 47 ? kl : 47;
                memcpy(key, text, (size_t)n);
                key[n] = 0;
                int c0 = has ? 2 : 0;
                int vcol = c0 + DM_KV_COL - 1;
                if (c0 + n + 1 >= vcol)
                    vcol = c0 + n + 2;
                if (vcol > 30)
                    vcol = 30;
                char lines[16][64];
                int nl = ui_wrap(val, VCOLS - vcol, lines, 16);
                char first[64];
                snprintf(first, sizeof(first), "%.*s", 47, key);
                vrow *r = push_row(LN_KV, l->status, true, (uint8_t)c0, first, n, 0);
                if (!r)
                    break;
                r->bar = (uint8_t)vcol; // value column for KV rows
                // value rows: first value row shares the key row
                if (nl > 0)
                {
                    char tmp[64];
                    dm_strlcpy(tmp, lines[0], sizeof(tmp));
                    // store "key\0value" by appending after key using bar = vcol
                    size_t klen = strlen(r->text);
                    if (klen + 1 + strlen(tmp) < sizeof(r->text))
                    {
                        r->text[klen] = '\x01';
                        dm_strlcpy(r->text + klen + 1, tmp, sizeof(r->text) - klen - 1);
                    }
                    for (int k = 1; k < nl; k++)
                        push_row(LN_TEXT, ST_NONE, false, (uint8_t)vcol, lines[k], 0, 0);
                }
                break;
            }
            default:
                wrap_into(LN_TEXT, l->status, has ? 2 : 0, has ? 2 : 0, text);
                break;
        }
    }
}

static void draw_rows(int scroll)
{
    ui_rect(SCR_TOP, 0, VTOP - 1, SCR_W, SCR_H - VTOP + 1, C_BG);
    for (int i = 0; i < VROWS; i++)
    {
        int idx = scroll + i;
        if (idx >= g_nrows)
            break;
        const vrow *r = &g_rows[idx];
        int y = VTOP + i * VROW_H;
        int x = 3 + r->col * 6;
        if (r->first && r->status != ST_NONE)
            ui_text(SCR_TOP, &font_small, 3, y, ui_status_color((dm_status)r->status),
                    ui_status_glyph((dm_status)r->status));
        switch (r->kind)
        {
            case LN_HEAD:
                ui_rect(SCR_TOP, 0, y, SCR_W - 5, VROW_H - 1, C_PANEL);
                ui_rect(SCR_TOP, 0, y, 3, VROW_H - 1, C_ACC);
                ui_textn(SCR_TOP, &font_small, 7, y, C_ACC_L, r->text, -1);
                break;
            case LN_NOTE:
                ui_textn(SCR_TOP, &font_small, x, y, C_DIM, r->text, -1);
                break;
            case LN_BAR:
            {
                int w = 150;
                ui_bar(SCR_TOP, x, y + 1, w, 8, r->bar, C_ACC, C_PANEL2);
                char p[8];
                snprintf(p, sizeof(p), "%d%%", r->bar);
                ui_text(SCR_TOP, &font_small, x + w + 4, y, C_ACC_L, p);
                break;
            }
            case LN_KV:
            {
                const char *sep = strchr(r->text, '\x01');
                int klen = sep ? (int)(sep - r->text) : (int)strlen(r->text);
                ui_textn(SCR_TOP, &font_small, x, y, C_DIM, r->text, klen);
                int vx = 3 + r->bar * 6;
                // dot leader between key and value
                for (int dx = x + klen * 6 + 2; dx < vx - 3; dx += 3)
                    ui_pixel(SCR_TOP, dx, y + 7, C_DIMMER);
                if (sep)
                    ui_textn(SCR_TOP, &font_small, vx, y,
                             r->status != ST_NONE ? ui_status_color((dm_status)r->status) : C_TEXT, sep + 1, -1);
                break;
            }
            default:
                ui_textn(SCR_TOP, &font_small, x, y, C_TEXT, r->text, -1);
                break;
        }
    }
    // scrollbar
    if (g_nrows > VROWS)
    {
        int track = SCR_H - VTOP - 2;
        int h = track * VROWS / g_nrows;
        if (h < 8)
            h = 8;
        int y = VTOP + (track - h) * scroll / (g_nrows - VROWS);
        ui_rect(SCR_TOP, SCR_W - 3, VTOP, 2, track, C_PANEL2);
        ui_rect(SCR_TOP, SCR_W - 3, y, 2, h, C_ACC);
    }
}

// The pages of System Info, About and the changelog are only to read.
static bool has_result(const dm_section *s)
{
    return s->n_pass || s->n_warn || s->n_fail || s->skipped;
}

static void draw_top_title(const dm_section *s, int idx, int n)
{
    ui_rect(SCR_TOP, 0, 0, SCR_W, 18, C_HEADER);
    ui_text(SCR_TOP, &font_bold, 5, 3, C_ACC_L, s->title);
    if (has_result(s))
        ui_status_tag(SCR_TOP, SCR_W - 31, 4, s->skipped ? ST_SKIP : s->status);
    else if (n > 1)
    {
        char right[16];
        snprintf(right, sizeof(right), "%d/%d", idx + 1, n);
        ui_text_right(SCR_TOP, &font_small, SCR_W - 5, 4, C_DIM, right);
    }
    ui_hline(SCR_TOP, 0, 18, SCR_W, C_ACC);
}

static const view_opts *g_opts; // extra action of the open view (NULL: none)
static char g_again[12];        // when "Run again" was last used on the open page, "" = not yet

// The text of the extra button, NULL when there is none.
static const char *extra_label(void)
{
    return g_opts ? g_opts->y_label() : NULL;
}

// Without "Run again", "Back" takes its place too.
#define BACK_X(can_rerun) ((can_rerun) ? 190 : 126)
#define BTN_Y 138
#define BTN_H 34
// The extra button on Y
#define EXTRA_X 40
#define EXTRA_Y 108
#define EXTRA_W 176
#define EXTRA_H 22

// The names of the pages, in three columns
#define TAB_X(i) (5 + (i) % 3 * 82)
#define TAB_Y(i) (22 + (i) / 3 * 20)
#define TAB_W 81
#define TAB_H 19

static void draw_tabs(dm_section *const *secs, int n, int idx)
{
    for (int i = 0; i < n; i++)
    {
        bool on = i == idx;
        ui_box(SCR_BOT, TAB_X(i), TAB_Y(i), TAB_W, TAB_H, on ? C_ACC_L : C_LINE, on ? C_SEL : C_PANEL);
        ui_text_inside(SCR_BOT, &font_small, TAB_X(i), TAB_W, TAB_Y(i) + 5, on ? C_ON_SEL : C_TEXT,
                       secs[i]->title);
    }
}

// How a check went, in a word, what it counted, its worst problem and when it ran.
static void draw_verdict(const dm_section *s)
{
    char line[64];
    ui_round_rect(SCR_BOT, 8, 24, 240, 52, C_PANEL);
    if (has_result(s))
    {
        dm_status st = s->skipped ? ST_SKIP : s->status;
        ui_text_center(SCR_BOT, &font_big, SCR_W / 2, 40, st == ST_SKIP ? C_DIM : ui_status_color(st),
                       dm_plain_word(st));
        int x = 10;
        phrase(line, sizeof(line), "%d passed", s->n_pass);
        x = ui_text(SCR_BOT, &font_small, x, 82, C_PASS, G_CHECK " ");
        x = ui_text(SCR_BOT, &font_small, x, 82, C_TEXT, line) + 10;
        phrase(line, sizeof(line), "%d {1?warning|warnings}", s->n_warn);
        x = ui_text(SCR_BOT, &font_small, x, 82, C_WARN, G_WARN " ");
        x = ui_text(SCR_BOT, &font_small, x, 82, C_TEXT, line) + 10;
        phrase(line, sizeof(line), "%d failed", s->n_fail);
        x = ui_text(SCR_BOT, &font_small, x, 82, C_FAIL, G_CROSS " ");
        ui_text(SCR_BOT, &font_small, x, 82, C_TEXT, line);
        char worst[48];
        if (problem_words(s, worst, sizeof(worst)))
            ui_textn(SCR_BOT, &font_small, (SCR_W - (int)strlen(worst) * 6) / 2, 98,
                     s->n_fail ? C_FAIL : C_WARN, worst, -1);
        else
            ui_text_center(SCR_BOT, &font_small, SCR_W / 2, 98, st == ST_PASS ? C_PASS : C_ACC_L,
                           sec_summary_shown(s));
    }
    else
    {
        ui_text_center(SCR_BOT, &font_bold, SCR_W / 2, 43, s->ran ? C_INFO : C_DIM,
                       s->ran ? "Read it on the top screen" : "Not run yet: tap Run");
        if (s->summary[0] && strcmp(s->summary, "Done"))
            ui_text_center(SCR_BOT, &font_small, SCR_W / 2, 90, C_ACC_L, sec_summary_shown(s));
    }
    if (!s->ran)
        return;
    if (extra_label())
        return; // its button stands there
    // the same result as before is a result too: say that it is a new one
    if (g_again[0])
    {
        phrase(line, sizeof(line), "checked again at %s", g_again);
        ui_text_center(SCR_BOT, &font_small, SCR_W / 2, 114, C_TEXT, line);
    }
    else if (s->run_ms >= 100)
    {
        phrase(line, sizeof(line), "took %lu.%lu s", (unsigned long)(s->run_ms / 1000),
               (unsigned long)((s->run_ms % 1000) / 100));
        ui_text_center(SCR_BOT, &font_small, SCR_W / 2, 114, C_DIMMER, line);
    }
}

static void draw_bottom(dm_section *const *secs, int n, int idx, bool can_rerun)
{
    const dm_section *s = secs[idx];
    ui_clear(SCR_BOT, C_BG);
    char tabs[16] = "";
    if (n > 1)
        snprintf(tabs, sizeof(tabs), "%d/%d", idx + 1, n);
    bot_title(s->title, tabs);
    if (n > 1)
        draw_tabs(secs, n, idx);
    else
        draw_verdict(s);
    const char *extra = extra_label();
    if (extra)
        bot_button(EXTRA_X, EXTRA_Y, EXTRA_W, EXTRA_H, extra, false);
    bot_button(6, BTN_Y, 56, BTN_H, G_UP " Up", false);
    bot_button(66, BTN_Y, 56, BTN_H, G_DOWN " Down", false);
    if (can_rerun)
        bot_button(126, BTN_Y, 60, BTN_H, s->ran ? "Run again" : "Run", !s->ran);
    bot_button(BACK_X(can_rerun), BTN_Y, SCR_W - 6 - BACK_X(can_rerun), BTN_H, "Back", false);
    if (extra)
    {
        char f[64];
        phrase(f, sizeof(f), "%s%sY: %s  B: back", n > 1 ? "L/R: page  " : "", can_rerun ? "X: run  " : "",
               g_opts->y_short());
        bot_footer(f);
    }
    else if (can_rerun)
        bot_footer(n > 1 ? "Tap a page or L/R  X: run again  B: back" : "Up/Down: scroll  X: run again  B: back");
    else
        bot_footer(n > 1 ? "Tap a page or press L/R  B: back" : "Up/Down: scroll  B: back");
}

void view_sections_opts(dm_section *const *secs, int n, int start, void (*rerun)(int idx), const view_opts *o)
{
    const view_opts *saved = g_opts;
    g_opts = o;
    view_sections(secs, n, start, rerun);
    g_opts = saved;
}

void view_sections(dm_section *const *secs, int n, int start, void (*rerun)(int idx))
{
    int idx = DM_CLAMP(start, 0, n - 1);
    int scroll = 0;
    bool relayout = true;
    int hold_dir = 0, hold_frames = 0;
    g_again[0] = 0;
    wait_release();
    for (;;)
    {
        if (relayout)
        {
            layout(secs[idx]);
            scroll = 0;
            draw_top_title(secs[idx], idx, n);
            draw_rows(scroll);
            draw_bottom(secs, n, idx, rerun != NULL);
            plat_snapshot(secs[idx]->id);
            relayout = false;
        }
        plat_frame();
        const plat_input *in = plat_in();
        int maxs = g_nrows > VROWS ? g_nrows - VROWS : 0;
        int old = scroll;
        if (in->repeat & K_DOWN)
            scroll++;
        if (in->repeat & K_UP)
            scroll--;
        if (in->repeat & K_RIGHT)
            scroll += VROWS - 1;
        if (in->repeat & K_LEFT)
            scroll -= VROWS - 1;
        // touch buttons with auto-repeat while held
        if (hit(6, BTN_Y, 56, BTN_H))
        {
            hold_dir = -1;
            hold_frames = 0;
            scroll--;
        }
        else if (hit(66, BTN_Y, 56, BTN_H))
        {
            hold_dir = 1;
            hold_frames = 0;
            scroll++;
        }
        if (in->touching && hold_dir)
        {
            if (++hold_frames > 15 && (hold_frames % 3) == 0)
                scroll += hold_dir;
        }
        else
            hold_dir = 0;
        scroll = DM_CLAMP(scroll, 0, maxs);
        if (scroll != old)
            draw_rows(scroll);

        int page = idx;
        if (n > 1 && (in->down & (K_R | K_L)))
            page = (idx + (in->down & K_R ? 1 : n - 1)) % n;
        for (int i = 0; n > 1 && i < n; i++)
            if (hit(TAB_X(i), TAB_Y(i), TAB_W, TAB_H))
                page = i;
        if (page != idx)
        {
            idx = page;
            relayout = true;
            g_again[0] = 0;
        }
        if (rerun && ((in->down & K_X) || hit(126, BTN_Y, 60, BTN_H)))
        {
            // some checks are done at once: the button shows that one runs
            bot_button(126, BTN_Y, 60, BTN_H, "Checking", true);
            for (int i = 0; i < 15; i++)
                plat_frame();
            rerun(idx);
            dm_rtc_sample r;
            dm_datetime d;
            if (app_rtc_time(&r) && r.ok && dm_rtc_to_datetime(&r, &d))
                snprintf(g_again, sizeof(g_again), "%02d:%02d:%02d", d.hour, d.min, d.sec);
            relayout = true;
            wait_release();
            continue;
        }
        if (extra_label() && ((in->down & K_Y) || hit(EXTRA_X, EXTRA_Y, EXTRA_W, EXTRA_H)))
        {
            wait_release();
            if (g_opts->on_y(idx))
            {
                int keep = scroll;
                layout(secs[idx]);
                draw_top_title(secs[idx], idx, n);
                maxs = g_nrows > VROWS ? g_nrows - VROWS : 0;
                scroll = DM_CLAMP(keep, 0, maxs);
                draw_rows(scroll);
                draw_bottom(secs, n, idx, rerun != NULL);
                plat_snapshot(secs[idx]->id);
            }
            continue;
        }
        if ((in->down & K_B) || hit(BACK_X(rerun != NULL), BTN_Y, SCR_W - 6 - BACK_X(rerun != NULL), BTN_H) ||
            plat_quit_requested())
            break;
    }
    wait_release();
}

void view_section(dm_section *s, void (*rerun)(int idx))
{
    dm_section *list[1] = { s };
    view_sections(list, 1, 0, rerun);
}
