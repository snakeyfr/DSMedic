// DS Medic - the results of a health check: one row for each part of the
// console, with its worst problem below. A row opens the whole result (view.c).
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

// "Bad blocks: 50 of 1920" and "A file is on a bad block" say more than the title of the advice.
static bool says_enough(const dm_line *l)
{
    return strstr(l->text, "ad block") != NULL;
}

// "Health 97%, 3 bad blocks": NAND Health found nothing else (check_nand.c).
static bool has_health(const dm_section *s)
{
    return !strncmp(s->summary, "Health ", 7);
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
    if (has_health(s))
    {
        dm_plain_line(sec_summary_shown(s), 38, out, len);
        return true;
    }
    int sec = s >= A.sec && s < A.sec + SEC_COUNT ? (int)(s - A.sec) : -1;
    const dm_fix *f = fixes_for(sec, (dm_status)worst->status, worst->text);
    const bool title = f && f->title[0] && !says_enough(worst);
    dm_plain_line(title ? tr(f->title) : dm_line_shown(worst, NULL), 38, out, len);
    return true;
}

dm_counts app_counts(void)
{
    dm_section *list[SEC_COUNT];
    for (int i = 0; i < SEC_COUNT; i++)
        list[i] = &A.sec[i];
    return dm_count_results(list, SEC_COUNT);
}

int app_worst(uint32_t secs)
{
    static const uint8_t k_rank[] = { [ST_PASS] = 1, [ST_WARN] = 2, [ST_FAIL] = 3, [ST_SKIP] = 0 };
    int worst = -1;
    for (int i = 0; i < SEC_COUNT; i++)
        if ((secs & SEC_BIT(i)) && A.sec[i].ran &&
            (worst < 0 || k_rank[A.sec[i].status] > k_rank[A.sec[worst].status]))
            worst = i;
    return worst;
}

uint16_t counts_color(const dm_counts *c)
{
    return ui_status_color(c->bad ? ST_FAIL : c->look ? ST_WARN : ST_PASS);
}

// ---------------------------------------------------------------------------
// the list on the bottom screen

#define ROW_H 12
#define ROWS 11
#define ROW_Y0 20

typedef struct
{
    int first;                  // the check at the top
    uint8_t len[SEC_COUNT];     // rows of each check: 2 with its problem below
    char problem[SEC_COUNT][48];
    bool bar;                   // a scroll bar is shown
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
        if (used > ROWS)
        {
            l->first = i + 1;
            break;
        }
    }
    used = 0;
    for (int i = l->first; i < n; i++)
        used += l->len[i];
    while (l->first > 0 && used + l->len[l->first - 1] <= ROWS)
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
    return DM_CLAMP(ROWS - *row, 0, l->len[i]);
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
    if (total <= ROWS)
        return false;
    int track = ROWS * ROW_H;
    int h = DM_MAX(track * ROWS / total, 8);
    int y = ROW_Y0 + (track - h) * DM_MIN(above, total - ROWS) / (total - ROWS);
    ui_rect(SCR_BOT, SCR_W - 5, ROW_Y0, 3, track, C_PANEL2);
    ui_rect(SCR_BOT, SCR_W - 5, y, 3, h, C_ACC_D);
    return true;
}

static void draw_list(const int *ids, int n, int sel, const char *title, res_list *l)
{
    for (int i = 0; i < n; i++)
    {
        const dm_section *s = &A.sec[ids[i]];
        l->len[i] = s->ran && problem_words(s, l->problem[i], sizeof(l->problem[i])) ? 2 : 1;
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
        int y = ROW_Y0 + row * ROW_H;
        if (i == sel)
            ui_round_rect(SCR_BOT, 2, y, SCR_W - 10, fit * ROW_H, C_SEL);
        ui_text(SCR_BOT, &font_small, 8, y + 1, i == sel ? C_ON_SEL : C_TEXT, dm_plain_name(s->id, s->title));
        dm_status st = s->ran && !s->skipped ? s->status : ST_SKIP;
        char w[24];
        phrase(w, sizeof(w), "%s %s", ui_status_glyph(st), dm_plain_word(st));
        ui_text_right(SCR_BOT, &font_small, SCR_W - 12, y + 1, st == ST_SKIP ? C_DIM : ui_status_color(st), w);
        if (fit > 1)
        {
            char t[56];
            snprintf(t, sizeof(t), G_RIGHT " %s", l->problem[i]);
            ui_textn(SCR_BOT, &font_small, 16, y + 13, i == sel ? C_TEXT : C_DIM, t, -1);
        }
    }
    l->bar = res_scrollbar(l, n);
    int fixes, tips;
    repair_counts(&fixes, &tips);
    for (unsigned i = 0; i < DM_ARRAY_LEN(k_buttons); i++)
        bot_button(k_buttons[i].x, BTN_Y, k_buttons[i].w, BTN_H, k_buttons[i].label, k_buttons[i].key == K_X && fixes);
    bot_footer("A/tap: details");
}

// ---------------------------------------------------------------------------
// the top screen: how the console did as a whole

static void draw_whole(const int *ids, int n)
{
    dm_section *list[SEC_COUNT];
    for (int i = 0; i < n; i++)
        list[i] = &A.sec[ids[i]];
    dm_counts c = dm_count_results(list, n);

    top_header();
    top_identity(58);
    ui_round_rect(SCR_TOP, 10, 92, SCR_W - 20, 62, C_PANEL);
    char t[96], lines[2][64];
    dm_plain_result(&c, A.quick_stopped, t, sizeof(t));
    int nl = ui_wrap(t, 30, lines, 2);
    for (int i = 0; i < nl; i++)
        ui_text_center(SCR_TOP, &font_bold, SCR_W / 2, (nl == 1 ? 108 : 100) + i * 15, counts_color(&c), lines[i]);
    int checked = c.good + c.look + c.bad;
    phrase(t, sizeof(t), n < SEC_COUNT ? "%d {1?part|parts} checked, more in All Tests" : "%d {1?part|parts} checked",
           checked);
    ui_text_center(SCR_TOP, &font_small, SCR_W / 2, 138, C_DIM, t);

    int fixes, tips;
    repair_counts(&fixes, &tips);
    if (!fixes && !tips)
        return;
    phrase(t, sizeof(t), "Repair Mode: %d {1?fix|fixes}, %d {2?tip|tips}", fixes, tips);
    ui_text_center(SCR_TOP, &font_small, SCR_W / 2, 166, C_ACC_L, t);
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
    dm_section *list[1] = { &A.sec[sec] };
    view_sections_opts(list, 1, 0, k_again[sec], sec == SEC_NAND ? &blocks_button : NULL);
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
            draw_whole(ids, n);
            draw_list(ids, n, sel, title, &l);
            plat_snapshot("results");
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
        if (l.bar && hit(SCR_W - 8, ROW_Y0, 8, ROWS * ROW_H))
            sel = (in->py - ROW_Y0) * n / (ROWS * ROW_H); // the scroll bar
        else
            for (int i = l.first; i < n; i++)
            {
                int row, fit = res_rows(&l, i, &row);
                if (!fit)
                    break;
                if (hit(0, ROW_Y0 + row * ROW_H, SCR_W, fit * ROW_H))
                {
                    open |= sel == i;
                    sel = i;
                    break;
                }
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
            write_report();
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
