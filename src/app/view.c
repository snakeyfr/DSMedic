// DS Medic - result viewer: section lines on the top screen, score and
// touch controls on the bottom screen.
// SPDX-License-Identifier: MIT
#include "app.h"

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

static void push_row(uint8_t kind, uint8_t status, bool first, uint8_t col, const char *text, int keylen, int bar)
{
    if (g_nrows == g_caprows)
    {
        int nc = g_caprows ? g_caprows * 2 : 64;
        vrow *n = realloc(g_rows, (size_t)nc * sizeof(vrow));
        if (!n)
            return;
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

static void layout(const dm_section *s)
{
    g_nrows = 0;
    if (!s->ran)
    {
        push_row(LN_NOTE, ST_NONE, true, 0, "Not run yet.", 0, 0);
        push_row(LN_NOTE, ST_NONE, true, 0, "Press X (or tap Run) to start it.", 0, 0);
        return;
    }
    for (int i = 0; i < s->nlines; i++)
    {
        const dm_line *l = &s->lines[i];
        bool has = l->status != ST_NONE;
        switch (l->kind)
        {
            case LN_HEAD:
                push_row(LN_HEAD, ST_NONE, true, 0, l->text, 0, 0);
                break;
            case LN_NOTE:
                wrap_into(LN_NOTE, ST_NONE, 4, 4, l->text);
                break;
            case LN_BAR:
                wrap_into(LN_TEXT, l->status, has ? 2 : 0, has ? 2 : 0, l->text);
                push_row(LN_BAR, ST_NONE, false, has ? 2 : 0, "", 0, l->bar);
                break;
            case LN_KV:
            {
                int kl = l->keylen;
                const char *val = l->text + kl;
                if (*val == ':')
                    val++;
                while (*val == ' ')
                    val++;
                char key[48];
                int n = kl < 47 ? kl : 47;
                memcpy(key, l->text, (size_t)n);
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
                push_row(LN_KV, l->status, true, (uint8_t)c0, first, n, 0);
                vrow *r = &g_rows[g_nrows - 1];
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
                wrap_into(LN_TEXT, l->status, has ? 2 : 0, has ? 2 : 0, l->text);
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
                ui_text(SCR_TOP, &font_small, 7, y, C_ACC_L, r->text);
                break;
            case LN_NOTE:
                ui_text(SCR_TOP, &font_small, x, y, C_DIM, r->text);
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
                    ui_text(SCR_TOP, &font_small, vx, y,
                            r->status != ST_NONE ? ui_status_color((dm_status)r->status) : C_TEXT, sep + 1);
                break;
            }
            default:
                ui_text(SCR_TOP, &font_small, x, y, r->status != ST_NONE && r->first ? C_TEXT : C_TEXT, r->text);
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

static void draw_top_title(const dm_section *s, int idx, int n)
{
    ui_rect(SCR_TOP, 0, 0, SCR_W, 18, C_HEADER);
    ui_text(SCR_TOP, &font_bold, 5, 3, C_ACC_L, s->title);
    char right[24];
    if (s->ran && s->scored && s->score >= 0)
    {
        snprintf(right, sizeof(right), "%d/100", s->score);
        ui_text_right(SCR_TOP, &font_bold, SCR_W - 5, 3, ui_score_color(s->score), right);
    }
    else if (s->ran)
        ui_status_tag(SCR_TOP, SCR_W - 31, 4, s->status);
    else if (n > 1)
    {
        snprintf(right, sizeof(right), "%d/%d", idx + 1, n);
        ui_text_right(SCR_TOP, &font_small, SCR_W - 5, 4, C_DIM, right);
    }
    ui_hline(SCR_TOP, 0, 18, SCR_W, C_ACC);
}

static const view_opts *g_opts; // extra action of the open view (NULL: none)
static char g_again[12];        // when "Run again" was last used on the open page, "" = not yet

// Without "Run again", "Back" takes its place too.
#define BACK_X(can_rerun) ((can_rerun) ? 190 : 126)

static void draw_bottom(dm_section *const *secs, int n, int idx, bool can_rerun)
{
    const dm_section *s = secs[idx];
    ui_clear(SCR_BOT, C_BG);
    char tabs[16] = "";
    if (n > 1)
        snprintf(tabs, sizeof(tabs), "%d/%d", idx + 1, n);
    bot_title(s->title, tabs);
    if (s->ran && s->scored && s->score >= 0)
        draw_score_panel(SCR_BOT, 8, 24, 240, s->score, "MODULE SCORE");
    else
    {
        ui_round_rect(SCR_BOT, 8, 24, 240, 52, C_PANEL);
        ui_text(SCR_BOT, &font_small, 16, 29, C_DIM, s->ran ? "INFORMATION" : "NOT RUN YET");
        ui_text(SCR_BOT, &font_bold, 16, 45, s->ran ? C_INFO : C_DIM,
                s->ran ? "Details on the top screen" : "Tap Run to start");
    }
    char line[64];
    // a page to read (the changelog, System Info) has nothing to count
    bool counts = s->scored || s->n_pass || s->n_warn || s->n_fail;
    if (s->ran && counts)
    {
        int x = 10;
        snprintf(line, sizeof(line), "%d passed", s->n_pass);
        x = ui_text(SCR_BOT, &font_small, x, 82, C_PASS, G_CHECK " ");
        x = ui_text(SCR_BOT, &font_small, x, 82, C_TEXT, line) + 10;
        snprintf(line, sizeof(line), "%d warning%s", s->n_warn, s->n_warn == 1 ? "" : "s");
        x = ui_text(SCR_BOT, &font_small, x, 82, C_WARN, G_WARN " ");
        x = ui_text(SCR_BOT, &font_small, x, 82, C_TEXT, line) + 10;
        snprintf(line, sizeof(line), "%d failed", s->n_fail);
        x = ui_text(SCR_BOT, &font_small, x, 82, C_FAIL, G_CROSS " ");
        ui_text(SCR_BOT, &font_small, x, 82, C_TEXT, line);
    }
    if (s->ran)
    {
        if (g_opts && g_opts->y_label)
            bot_button(40, 96, 176, 20, g_opts->y_label(), false);
        else if (s->summary[0] && (counts || strcmp(s->summary, "Done")))
            ui_text_center(SCR_BOT, &font_small, SCR_W / 2, 96, C_ACC_L, s->summary);
        // the same result as before is a result too: say that it is a new one
        if (g_again[0] && !(g_opts && g_opts->y_label))
        {
            snprintf(line, sizeof(line), "checked again at %s", g_again);
            ui_text_center(SCR_BOT, &font_small, SCR_W / 2, 107, C_TEXT, line);
        }
        else if (s->run_ms && !(g_opts && g_opts->y_label))
        {
            snprintf(line, sizeof(line), "took %lu.%lu s", (unsigned long)(s->run_ms / 1000),
                     (unsigned long)((s->run_ms % 1000) / 100));
            ui_text_center(SCR_BOT, &font_small, SCR_W / 2, 107, C_DIMMER, line);
        }
    }
    if (n > 1)
    {
        const dm_section *p = secs[(idx + n - 1) % n];
        const dm_section *q = secs[(idx + 1) % n];
        // both titles share a line of 40 characters: a long one gets what the other leaves
        int a = (int)strlen(p->title), b = (int)strlen(q->title), room = 40 - 10 - 1;
        char t[1][64];
        ui_wrap_clip(p->title, DM_MAX(room / 2, room - b), t, 1);
        snprintf(line, sizeof(line), G_LEFT " L: %.40s", t[0]);
        ui_text(SCR_BOT, &font_small, 6, 121, C_DIM, line);
        ui_wrap_clip(q->title, DM_MAX(room / 2, room - a), t, 1);
        snprintf(line, sizeof(line), "R: %.40s " G_RIGHT, t[0]);
        ui_text_right(SCR_BOT, &font_small, SCR_W - 6, 121, C_DIM, line);
    }
    bot_button(6, 138, 56, 34, G_UP " Up", false);
    bot_button(66, 138, 56, 34, G_DOWN " Down", false);
    if (can_rerun)
        bot_button(126, 138, 60, 34, s->ran ? "Run again" : "Run", !s->ran);
    bot_button(BACK_X(can_rerun), 138, SCR_W - 6 - BACK_X(can_rerun), 34, "Back", false);
    if (g_opts && g_opts->y_label)
    {
        char f[64];
        snprintf(f, sizeof(f), "%s%sY: %s  B: back", n > 1 ? "L/R: page  " : "", can_rerun ? "X: run  " : "",
                 g_opts->y_short());
        bot_footer(f);
    }
    else if (can_rerun)
        bot_footer(n > 1 ? "Up/Dn: scroll  L/R: page  X: run  B: back" : "Up/Down: scroll  X: run again  B: back");
    else
        bot_footer(n > 1 ? "Up/Dn: scroll  L/R: page  B: back" : "Up/Down: scroll  B: back");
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
        if (hit(6, 138, 56, 34))
        {
            hold_dir = -1;
            hold_frames = 0;
            scroll--;
        }
        else if (hit(66, 138, 56, 34))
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

        if (n > 1 && (in->down & (K_R | K_L)))
        {
            idx = (idx + (in->down & K_R ? 1 : n - 1)) % n;
            relayout = true;
            g_again[0] = 0;
        }
        if (rerun && ((in->down & K_X) || hit(126, 138, 60, 34)))
        {
            // some checks are done at once: the button shows that one runs
            bot_button(126, 138, 60, 34, "Checking", true);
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
        if (g_opts && g_opts->on_y && ((in->down & K_Y) || hit(40, 96, 176, 20)))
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
        if ((in->down & K_B) || hit(BACK_X(rerun != NULL), 138, SCR_W - 6 - BACK_X(rerun != NULL), 34) ||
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
