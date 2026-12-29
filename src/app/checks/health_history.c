// DS Medic - Health History (an unlocked feature): every complete check adds
// how each part did to DSMedic/history.csv on the card. This shows the list,
// and what changed from one check to the next. Nothing of it is sent anywhere.
// SPDX-License-Identifier: MIT
#include "app.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "history.h"
#include "lang.h"
#include "plain.h"

#define SHOWN 60            // the newest checks
#define FILE_MAX_READ 32768 // more than SHOWN lines ever take

static dm_hist_entry *g_h; // oldest first
static int g_n;

void history_add(const char *check)
{
    char path[DM_PATH_MAX], line[400];
    if (!unlocked(DM_FEAT_HISTORY) || !repair_path("history.csv", path, sizeof(path)))
        return;
    dm_hist_entry e;
    memset(&e, 0, sizeof(e));
    app_now_string(e.when, sizeof(e.when));
    dm_strlcpy(e.check, check, sizeof(e.check));
    const dm_blocks *b = A.blocks;
    e.bad_blocks = b && b->done && (b->done == b->total || b->gave_up) ? (int)b->bad : -1;
    for (int i = 0; i < SEC_COUNT && e.n < DM_HIST_PARTS; i++)
        if (A.sec[i].ran && !A.sec[i].skipped)
        {
            dm_strlcpy(e.part[e.n].id, A.sec[i].id, sizeof(e.part[0].id));
            e.part[e.n++].status = (uint8_t)A.sec[i].status;
        }
    size_t n = e.n ? dm_hist_line(&e, line, sizeof(line)) : 0;
    FILE *f = n ? fopen(path, "ab") : NULL;
    if (!f)
        return;
    fseek(f, 0, SEEK_END);
    if (ftell(f) == 0)
        fputs(DM_HIST_HEAD, f);
    bool ok = fwrite(line, 1, n, f) == n;
    if (fclose(f) != 0 || !ok)
        app_error("Health History: the card is full or could not be written");
}

static void load(void)
{
    char path[DM_PATH_MAX];
    g_n = 0;
    if (!g_h)
        g_h = malloc(sizeof(*g_h) * SHOWN);
    FILE *f = g_h && repair_path("history.csv", path, sizeof(path)) ? fopen(path, "rb") : NULL;
    if (!f)
        return;
    char *text = malloc(FILE_MAX_READ);
    if (text)
    {
        fseek(f, 0, SEEK_END);
        long size = ftell(f), from = size > FILE_MAX_READ ? size - FILE_MAX_READ : 0;
        fseek(f, from, SEEK_SET);
        size_t n = fread(text, 1, FILE_MAX_READ, f), skip = 0;
        while (from && skip < n && text[skip++] != '\n') // it starts in the middle of a line
            ;
        g_n = dm_hist_parse(text + skip, n - skip, g_h, SHOWN);
        free(text);
    }
    fclose(f);
}

static const char *part_name(const char *id)
{
    for (int k = 0; k < SEC_COUNT; k++)
        if (!strcmp(A.sec[k].id, id))
            return dm_plain_name(id, A.sec[k].title);
    return id;
}

// How a part did the last time before check cur that had it.
static dm_status part_before(int cur, const char *id)
{
    dm_status st = ST_NONE;
    for (int k = cur - 1; k >= 0 && st == ST_NONE; k--)
        st = dm_hist_part(&g_h[k], id);
    return st;
}

// How many bad blocks were counted the last time before check cur, -1 = never.
static int bad_blocks_before(int cur)
{
    int n = -1;
    for (int k = cur - 1; k >= 0 && n < 0; k--)
        n = g_h[k].bad_blocks;
    return n;
}

static const char *check_name(const dm_hist_entry *e)
{
    return !strcmp(e->check, "Full") ? "Full Report"
           : !strcmp(e->check, "Basic") ? "Basic Health Check"
                                        : "Quick Health Check";
}

// "Battery: Good (it was: Problem)". What it was is left out if the line gets too long: A shows all of it.
static void change_line(char *t, size_t len, const char *id, dm_status now, dm_status before)
{
    phrase(t, len, "%s: %s (it was: %s)", part_name(id), dm_plain_word(now), dm_plain_word(before));
    if (ui_width(&font_small, t) > SCR_W - 32)
        phrase(t, len, "%s: %s", part_name(id), dm_plain_word(now));
}

// More bad blocks than the last time, and more than the few that are normal (nandblocks.h).
static bool more_bad_blocks(int now, int before)
{
    return before >= 0 && now > before && now > DM_BLOCKS_FEW;
}

static void bad_blocks_line(char *t, size_t len, int now, int before)
{
    if (before < 0 || before == now)
        phrase(t, len, "Bad blocks: %d", now);
    else
        phrase(t, len, "Bad blocks: %d (it was: %d)", now, before);
}

typedef struct
{
    int y;    // of the next line
    int left; // so many did not fit
} change_list;

static void add_change(change_list *l, uint16_t color, const char *t)
{
    if (l->y > 160)
    {
        l->left++;
        return;
    }
    ui_text(SCR_TOP, &font_small, 16, l->y, color, t);
    l->y += font_small.step;
}

// The top screen for the check that is highlighted: how it ended, and what
// changed since the one before. The list has the newest check first.
static void draw_changes(int idx)
{
    int cur = g_n - 1 - idx;
    const dm_hist_entry *e = &g_h[cur];
    top_page("Health History");
    ui_card(SCR_TOP, 6, 24, SCR_W - 12, 163);
    ui_text(SCR_TOP, &font_bold, 16, 29, C_ACC_L, check_name(e));
    ui_text_right(SCR_TOP, &font_small, SCR_W - 16, 31, C_DIM, e->when);
    char t[80];
    dm_counts c = dm_hist_counts(e);
    dm_plain_result(&c, false, t, sizeof(t));
    ui_text(SCR_TOP, &font_bold, 16, 46, counts_color(&c), t);
    ui_hline(SCR_TOP, 16, 64, SCR_W - 32, C_LINE);

    enum { FIRST = 69 };
    change_list l = { FIRST, 0 };
    const int bad = e->bad_blocks, bad_before = bad_blocks_before(cur);
    if (bad >= 0 && bad_before >= 0 && bad != bad_before)
    {
        bad_blocks_line(t, sizeof(t), bad, bad_before);
        add_change(&l, more_bad_blocks(bad, bad_before) ? C_WARN : C_TEXT, t);
    }
    for (int i = 0; i < e->n; i++)
    {
        dm_status now = (dm_status)e->part[i].status, before = part_before(cur, e->part[i].id);
        if (before == ST_NONE || before == now)
            continue;
        change_line(t, sizeof(t), e->part[i].id, now, before);
        add_change(&l, ui_status_color(now), t);
    }
    if (l.left)
    {
        phrase(t, sizeof(t), "and %d more", l.left);
        ui_text(SCR_TOP, &font_small, 16, l.y, C_DIM, t);
    }
    else if (l.y == FIRST)
        ui_text(SCR_TOP, &font_small, 16, l.y, C_DIM,
                cur            ? "Nothing changed since the check before."
                : g_n < SHOWN ? "This is the first one."
                              : "This is the oldest one shown.");
}

// One check: each part, and how it did the last time it was checked.
static void show_entry(int cur)
{
    const dm_hist_entry *e = &g_h[cur];
    dm_section s;
    sec_init(&s, "history", "Health History");
    s.about = "What this check found, and what the one before it said when that was something else.";
    sec_head(&s, "%s: %s", e->when, check_name(e));
    for (int i = 0; i < e->n; i++)
    {
        dm_status now = (dm_status)e->part[i].status, before = part_before(cur, e->part[i].id);
        const char *name = part_name(e->part[i].id);
        if (before == ST_NONE || before == now)
            sec_add(&s, now, LN_TEXT, "%s: %s", name, dm_plain_word(now));
        else
            sec_add(&s, now, LN_TEXT, "%s: %s (it was: %s)", name, dm_plain_word(now), dm_plain_word(before));
    }
    if (e->bad_blocks >= 0)
    {
        char t[60];
        const int before = bad_blocks_before(cur);
        bad_blocks_line(t, sizeof(t), e->bad_blocks, before);
        sec_add(&s, more_bad_blocks(e->bad_blocks, before) ? ST_WARN : ST_INFO, LN_TEXT, "%s", t);
    }
    sec_finish(&s);
    view_section(&s, NULL);
    sec_free(&s);
}

void history_screen(void)
{
    static const page_button k_delete = { K_Y, "Delete the history", false };
    int sel = 0;
    load();
    for (;;)
    {
        if (!g_n)
        {
            msg_box("Health History",
                    "There is nothing here yet.\n\nFrom now on, every complete health check and Full Report adds how "
                    "each part did, so you can see what changed.\n\nIt stays on your card, in DSMedic/history.csv.");
            break;
        }
        static menu_item items[SHOWN];
        for (int i = 0; i < g_n; i++)
        {
            const dm_hist_entry *e = &g_h[g_n - 1 - i];
            const dm_counts c = dm_hist_counts(e);
            const dm_status st = c.bad ? ST_FAIL : c.look ? ST_WARN : ST_PASS;
            items[i] = (menu_item){ .label = e->when, .value = e->check, .icon = ui_status_icon(st),
                                    .icon_color = ui_status_color(st), .sec = -1 };
        }
        const int c = menu_pick_ex("Health History", items, g_n, &sel, draw_changes, &k_delete);
        if (c >= 0)
            show_entry(g_n - 1 - c);
        else if (c != MENU_BUTTON)
            break;
        else if (ask_yes_no("Delete the history", "This deletes every line of the Health History from the card.",
                            "Delete", "Back"))
        {
            char path[DM_PATH_MAX];
            if (repair_path("history.csv", path, sizeof(path)))
                remove(path);
            load();
            top_console();
        }
    }
    free(g_h);
    g_h = NULL;
}
