// DS Medic - the results of a health check: one row for each part of the
// console. A row opens the whole result (view.c).
//
// There are two views, and Y switches between them: in plain words, with the
// worst problem of a part below its name, and with the scores.
// SPDX-License-Identifier: MIT
#include "app.h"
#include "lang.h"
#include "plain.h"

#include <stdio.h>
#include <string.h>

// The first of the worst lines. A sentence says more than a value in a list,
// and the advice in the help list goes with the sentences.
static int badness(const dm_line *l)
{
    if (l->status != ST_FAIL && l->status != ST_WARN)
        return 0;
    return (l->status == ST_FAIL ? 3 : 1) + (l->kind == LN_TEXT);
}

bool problem_words(const dm_section *s, char *out, size_t len)
{
    const dm_line *worst = NULL;
    for (int i = 0; i < s->nlines; i++)
        if (badness(&s->lines[i]) > (worst ? badness(worst) : 0))
            worst = &s->lines[i];
    out[0] = 0;
    if (!worst)
        return false;
    int sec = s >= A.sec && s < A.sec + SEC_COUNT ? (int)(s - A.sec) : -1;
    const dm_fix *f = fixes_for(sec, (dm_status)worst->status, worst->text);
    dm_plain_line(f && f->title[0] ? tr(f->title) : dm_line_shown(worst, NULL), 38, out, len);
    return true;
}

// ---------------------------------------------------------------------------
// the list on the bottom screen

#define RES_Y0 20
typedef struct
{
    int row_h, rows;        // height of a row, rows on screen
    int first;              // the check at the top
    uint8_t len[SEC_COUNT]; // rows of each check: 2 with its problem below (plain view)
    bool bar;               // a scroll bar is shown
} res_list;

// The buttons below it, which the keys on them press too.
static const struct
{
    int x, w;
    uint32_t key;
    const char *label;
} k_buttons[] = {
    { 4, 82, K_X, "X: Repair" },
    { 88, 98, K_START, "START: Save" },
    { 188, 64, K_B, "B: Back" },
};
#define BTN_Y 155
#define BTN_H 21

static bool pressed(uint32_t key)
{
    for (unsigned i = 0; i < DM_ARRAY_LEN(k_buttons); i++)
        if (k_buttons[i].key == key && hit(k_buttons[i].x, BTN_Y, k_buttons[i].w, BTN_H))
            return true;
    return (plat_in()->down & key) != 0;
}

// Moves the list so that check sel is on screen, without empty rows at the end.
static void res_scroll(res_list *l, int n, int sel)
{
    l->first = DM_MIN(l->first, sel);
    int used = 0;
    for (int i = sel; i >= l->first; i--)
    {
        used += l->len[i];
        if (used > l->rows)
        {
            l->first = i + 1;
            break;
        }
    }
    used = 0;
    for (int i = l->first; i < n; i++)
        used += l->len[i];
    while (l->first > 0 && used + l->len[l->first - 1] <= l->rows)
        used += l->len[--l->first];
}

// Where check i is on screen: its first row and how many rows of it fit. 0 = not on screen.
static int res_rows(const res_list *l, int i, int *row)
{
    if (i < l->first)
        return 0;
    *row = 0;
    for (int k = l->first; k < i; k++)
        *row += l->len[k];
    return DM_CLAMP(l->rows - *row, 0, l->len[i]);
}

static bool res_scrollbar(const res_list *l, int n)
{
    int total = 0, above = 0;
    for (int i = 0; i < n; i++)
    {
        total += l->len[i];
        if (i < l->first)
            above += l->len[i];
    }
    if (total <= l->rows)
        return false;
    int track = l->rows * l->row_h;
    int h = DM_MAX(track * l->rows / total, 8);
    int y = RES_Y0 + (track - h) * DM_MIN(above, total - l->rows) / (total - l->rows);
    ui_rect(SCR_BOT, SCR_W - 5, RES_Y0, 3, track, C_PANEL2);
    ui_rect(SCR_BOT, SCR_W - 5, y, 3, h, C_ACC_D);
    return true;
}

static void draw_buttons(const char *hint)
{
    int fixes, tips;
    repair_counts(&fixes, &tips);
    for (unsigned i = 0; i < DM_ARRAY_LEN(k_buttons); i++)
        bot_button(k_buttons[i].x, BTN_Y, k_buttons[i].w, BTN_H, k_buttons[i].label, k_buttons[i].key == K_X && fixes);
    bot_footer(hint);
}

// "Repair Mode can fix 2 of them", on the top screen
static void draw_repair_line(int y)
{
    int fixes, tips;
    repair_counts(&fixes, &tips);
    if (!fixes && !tips)
        return;
    char b[64];
    phrase(b, sizeof(b), "Repair Mode: %d {1?fix|fixes}, %d {2?tip|tips}", fixes, tips);
    ui_text_center(SCR_TOP, &font_small, SCR_W / 2, y, C_ACC_L, b);
}

// ---------------------------------------------------------------------------
// the two views

static void draw_plain(const int *ids, int n, int sel, const char *title, res_list *l)
{
    int fails = 0, warns = 0, f2 = 0;
    for (int i = 0; i < n; i++)
    {
        const dm_section *s = &A.sec[ids[i]];
        fails += s->ran && s->status == ST_FAIL;
        warns += s->ran && s->status == ST_WARN;
    }
    int overall = app_overall(&f2);
    top_header();
    top_identity(58);
    char v[96];
    dm_plain_verdict(A.con.short_name, fails, warns, A.quick_stopped, v, sizeof(v));
    ui_round_rect(SCR_TOP, 10, 92, SCR_W - 20, 62, C_PANEL);
    uint16_t vc = fails ? C_FAIL : warns ? C_WARN : A.quick_stopped ? C_INFO : C_PASS;
    char lines[3][64];
    int nl = ui_wrap(v, 30, lines, 3);
    for (int i = 0; i < nl; i++)
        ui_text_center(SCR_TOP, &font_bold, SCR_W / 2, 100 + i * 15 + (nl == 1 ? 8 : 0), vc, lines[i]);
    if (overall >= 0)
    {
        char sc[40];
        phrase(sc, sizeof(sc), "Health score %d of 100", overall);
        ui_text_center(SCR_TOP, &font_small, SCR_W / 2, 140, C_DIM, sc);
    }
    draw_repair_line(166);

    char words[SEC_COUNT][48]; // the problem of each check that has one
    l->row_h = 12;
    l->rows = 11;
    for (int i = 0; i < n; i++)
    {
        const dm_section *s = &A.sec[ids[i]];
        l->len[i] = s->ran && problem_words(s, words[i], sizeof(words[i])) ? 2 : 1;
    }
    res_scroll(l, n, sel);

    ui_clear(SCR_BOT, C_BG);
    char pos[16];
    snprintf(pos, sizeof(pos), "%d/%d", sel + 1, n);
    bot_title(title, pos);
    for (int i = l->first; i < n; i++)
    {
        const dm_section *s = &A.sec[ids[i]];
        int row, fit = res_rows(l, i, &row);
        if (!fit)
            break;
        int y = RES_Y0 + row * l->row_h;
        if (i == sel)
            ui_round_rect(SCR_BOT, 2, y, SCR_W - 10, fit * l->row_h, C_SEL);
        ui_text(SCR_BOT, &font_small, 8, y + 1, i == sel ? C_WHITE : C_TEXT, dm_plain_name(s->id, s->title));
        dm_status st = s->ran && !s->skipped ? (dm_status)s->status : ST_SKIP;
        char w[24];
        phrase(w, sizeof(w), "%s %s", ui_status_glyph(st), dm_plain_word(st));
        ui_text_right(SCR_BOT, &font_small, SCR_W - 12, y + 1, st == ST_SKIP ? C_DIM : ui_status_color(st), w);
        if (fit > 1)
        {
            char t[56];
            snprintf(t, sizeof(t), G_RIGHT " %s", words[i]);
            ui_textn(SCR_BOT, &font_small, 16, y + 13, i == sel ? C_TEXT : C_DIM, t, -1);
        }
    }
    l->bar = res_scrollbar(l, n);
    draw_buttons("A/tap: details  Y: show the scores");
    plat_snapshot("results");
}

static void draw_scores(const int *ids, int n, int sel, const char *title, res_list *l)
{
    int fails = 0;
    int overall = app_overall(&fails);
    top_header();
    top_identity(58);
    draw_score_panel(SCR_TOP, 16, 92, 224, overall,
                     A.quick_stopped ? "HEALTH SO FAR" : A.basic ? "BASIC HEALTH SCORE" : "OVERALL HEALTH");
    ui_text_center(SCR_TOP, &font_small, SCR_W / 2, 150, C_DIM,
                   A.quick_stopped ? "Stopped early: not every check was done"
                   : overall >= 0  ? dm_verdict_hint(overall)
                                   : "No scored results yet");
    char b[48];
    if (fails)
    {
        phrase(b, sizeof(b), "%d failed {1?check|checks} found", fails);
        ui_text_center(SCR_TOP, &font_small, SCR_W / 2, 164, C_FAIL, b);
    }
    draw_repair_line(178);

    l->row_h = 15;
    l->rows = 9;
    memset(l->len, 1, sizeof(l->len));
    res_scroll(l, n, sel);
    ui_clear(SCR_BOT, C_BG);
    snprintf(b, sizeof(b), "%d/%d", sel + 1, n);
    bot_title(title, b);
    for (int i = l->first; i < n && i < l->first + l->rows; i++)
    {
        const dm_section *s = &A.sec[ids[i]];
        int y = RES_Y0 + (i - l->first) * l->row_h;
        if (i == sel)
            ui_round_rect(SCR_BOT, 2, y, SCR_W - 10, l->row_h - 1, C_SEL);
        ui_text(SCR_BOT, &font_small, 8, y + 2, i == sel ? C_WHITE : C_TEXT, s->title);
        char tag[16];
        sec_short_status(s, tag, sizeof(tag));
        if (s->ran && s->scored && s->score >= 0)
            ui_text_right(SCR_BOT, &font_bold, SCR_W - 44, y, ui_score_color(s->score), tag);
        if (s->ran)
            ui_status_tag(SCR_BOT, SCR_W - 38, y + 2, s->status);
    }
    l->bar = res_scrollbar(l, n);
    draw_buttons("A/tap: details  Y: in plain words");
    plat_snapshot("results scores");
}

// ---------------------------------------------------------------------------
// the page of one result

// "Run again" on the page of a result. From the list of a health check, a check
// goes as deep as it went for that list; on its own, as All Tests runs it.
static bool g_listed, g_listed_deep;

static bool again_deep(bool alone)
{
    return g_listed ? g_listed_deep : alone;
}
static void rr_nand(int i)
{
    (void)i;
    run_nand(again_deep(A.thorough));
}
static void rr_storage(int i)
{
    (void)i;
    run_storage(again_deep(A.thorough));
}
static void rr_memory(int i)
{
    (void)i;
    run_memory(again_deep(true));
}
static void rr_speed(int i)
{
    (void)i;
    run_speed();
}
static void rr_firmware(int i)
{
    (void)i;
    run_firmware();
}
static void rr_power(int i)
{
    (void)i;
    run_power();
}
static void rr_clock(int i)
{
    (void)i;
    run_clock();
}
static void rr_setup(int i)
{
    (void)i;
    run_setup();
}
static void rr_slots(int i)
{
    (void)i;
    run_slots();
}

void view_check(int sec)
{
    static void (*const k_again[SEC_COUNT])(int) = {
        [SEC_NAND] = rr_nand,       [SEC_STORAGE] = rr_storage, [SEC_MEMORY] = rr_memory,
        [SEC_SPEED] = rr_speed,     [SEC_FIRMWARE] = rr_firmware, [SEC_POWER] = rr_power,
        [SEC_CLOCK] = rr_clock,     [SEC_SETUP] = rr_setup,     [SEC_SLOTS] = rr_slots,
    };
    view_section(&A.sec[sec], k_again[sec]);
}

// ---------------------------------------------------------------------------

void results_screen(const int *ids, int n, const char *title, bool deep)
{
    int sel = 0;
    bool redraw = true;
    res_list l;
    memset(&l, 0, sizeof(l));
    wait_release();
    for (;;)
    {
        if (redraw)
        {
            (A.set.plain ? draw_plain : draw_scores)(ids, n, sel, title, &l);
            redraw = false;
        }
        top_refresh();
        plat_frame();
        const plat_input *in = plat_in();
        int old = sel;
        bool open = in->down & K_A;
        if (in->repeat & K_DOWN)
            sel = (sel + 1) % n;
        if (in->repeat & K_UP)
            sel = (sel + n - 1) % n;
        if (in->repeat & K_RIGHT)
            sel = DM_MIN(sel + 10, n - 1);
        if (in->repeat & K_LEFT)
            sel = DM_MAX(sel - 10, 0);
        if (l.bar && hit(SCR_W - 8, RES_Y0, 8, l.rows * l.row_h))
            sel = (in->py - RES_Y0) * n / (l.rows * l.row_h); // the scroll bar
        else
            for (int i = l.first; i < n; i++)
            {
                int row, fit = res_rows(&l, i, &row);
                if (!fit)
                    break;
                if (hit(0, RES_Y0 + row * l.row_h, SCR_W, fit * l.row_h))
                {
                    open |= sel == i;
                    sel = i;
                    break;
                }
            }
        if (in->down & K_Y)
        {
            A.set.plain = !A.set.plain; // kept on the card for the next results
            app_settings_save();
            redraw = true;
        }
        if (sel != old)
            redraw = true;
        if (open)
        {
            g_listed = true;
            g_listed_deep = deep;
            view_check(ids[sel]);
            g_listed = false;
            redraw = true;
            continue;
        }
        if (pressed(K_START))
        {
            write_report(true);
            redraw = true;
        }
        else if (pressed(K_X))
        {
            repair_mode();
            redraw = true;
        }
        else if (pressed(K_B))
            break;
    }
    wait_release();
}
