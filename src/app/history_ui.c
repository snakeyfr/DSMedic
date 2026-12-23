// DS Medic - Health History (an unlocked feature): every complete check adds
// its scores to DSMedic/history.csv on the card, and this shows them as a
// graph and a list, with what changed from one check to the next. Nothing of
// it is sent anywhere.
// SPDX-License-Identifier: MIT
#include "app.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "history.h"
#include "lang.h"

#define SHOWN 60          // the newest checks; the graph has room for all of them
#define FILE_MAX_READ 32768 // more than SHOWN lines ever take

static dm_hist_entry *g_h; // oldest first
static int g_n;

void history_add(const char *check)
{
    int fails, score = app_overall(&fails);
    char path[DM_PATH_MAX], line[400];
    if (!unlocked(DM_FEAT_HISTORY) || score < 0 || !repair_path("history.csv", path, sizeof(path)))
        return;
    dm_hist_entry e;
    memset(&e, 0, sizeof(e));
    app_now_string(e.when, sizeof(e.when));
    dm_strlcpy(e.check, check, sizeof(e.check));
    e.score = (uint8_t)DM_MIN(score, 100);
    for (int i = 0; i < SEC_COUNT && e.n < DM_HIST_PARTS; i++)
        if (A.sec[i].ran && A.sec[i].scored && A.sec[i].score >= 0)
        {
            dm_strlcpy(e.part[e.n].id, A.sec[i].id, sizeof(e.part[0].id));
            e.part[e.n++].score = (uint8_t)DM_MIN(A.sec[i].score, 100);
        }
    size_t n = dm_hist_line(&e, line, sizeof(line));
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

// ---------------------------------------------------------------------------
// the graph

#define PLOT_X 30
#define PLOT_W 212
#define PLOT_Y 78
#define PLOT_H 74

static int g_low; // the score at the bottom of the graph

static int plot_x(int i)
{
    return g_n < 2 ? PLOT_X + PLOT_W / 2 : PLOT_X + 4 + i * (PLOT_W - 8) / (g_n - 1);
}

static int plot_y(int score)
{
    return PLOT_Y + (100 - score) * (PLOT_H - 1) / (100 - g_low);
}

static const char *change_words(char *out, size_t len, int now, int before)
{
    if (now == before)
        phrase(out, len, "the same as the check before");
    else
        phrase(out, len, now > before ? "%d better than the check before" : "%d worse than the check before",
               abs(now - before));
    return out;
}

// The list has the newest check first.
static void draw_graph(int idx)
{
    int cur = g_n - 1 - idx;
    top_header();
    ui_round_rect(SCR_TOP, 4, 57, SCR_W - 8, 132, C_PANEL);
    ui_text(SCR_TOP, &font_bold, 12, 60, C_ACC_L, "Health score");
    char t[64];
    phrase(t, sizeof(t), "%d {1?check|checks}", g_n);
    ui_text_right(SCR_TOP, &font_small, SCR_W - 12, 62, C_DIM, t);
    int low = 100;
    for (int i = 0; i < g_n; i++)
        low = DM_MIN(low, g_h[i].score);
    g_low = low >= 60 ? 50 : 0;
    for (int s = g_low; s <= 100; s += (100 - g_low) / 2)
    {
        int y = plot_y(s);
        ui_hline(SCR_TOP, PLOT_X, y, PLOT_W, C_LINE);
        snprintf(t, sizeof(t), "%d", s);
        ui_text_right(SCR_TOP, &font_small, PLOT_X - 3, y - 5, C_DIM, t);
    }
    ui_vline(SCR_TOP, plot_x(cur), PLOT_Y, PLOT_H, C_ACC_D);
    for (int i = 1; i < g_n; i++)
        for (int k = 0; k < 2; k++) // two pixels thick
            ui_line(SCR_TOP, plot_x(i - 1), plot_y(g_h[i - 1].score) + k, plot_x(i), plot_y(g_h[i].score) + k, C_ACC);
    for (int i = 0; i < g_n; i++)
        if (g_n <= 30 || i == cur)
            ui_circle(SCR_TOP, plot_x(i), plot_y(g_h[i].score), i == cur ? 4 : 2, ui_score_color(g_h[i].score), true);
    const dm_hist_entry *e = &g_h[cur];
    phrase(t, sizeof(t), "%s  %d/100", e->when, e->score);
    ui_text(SCR_TOP, &font_bold, 12, 159, ui_score_color(e->score), t);
    if (cur)
        change_words(t, sizeof(t), e->score, g_h[cur - 1].score);
    else
        dm_strlcpy(t, g_n < SHOWN ? "the first one" : "the oldest one shown", sizeof(t));
    ui_text(SCR_TOP, &font_small, 12, 174, C_DIM, t);
}

// One check: each part, and how it did the last time it was checked.
static void show_entry(int cur)
{
    const dm_hist_entry *e = &g_h[cur];
    char t[64];
    dm_section s;
    sec_init(&s, "history", "Health History", 0);
    sec_unscored(&s);
    sec_head(&s, "%s: %s", e->when, !strcmp(e->check, "Full") ? "Full Report" : !strcmp(e->check, "Basic")
                                                                                   ? "Basic Health Check"
                                                                                   : "Quick Health Check");
    sec_kv(&s, ST_NONE, "Health score", "%d of 100, %s", e->score, dm_verdict(e->score));
    if (cur)
        sec_note(&s, "%s", change_words(t, sizeof(t), e->score, g_h[cur - 1].score));
    sec_head(&s, "Each part");
    for (int i = 0; i < e->n; i++)
    {
        const char *title = e->part[i].id;
        for (int k = 0; k < SEC_COUNT; k++)
            if (!strcmp(A.sec[k].id, e->part[i].id))
                title = A.sec[k].title;
        int now = e->part[i].score, before = -1;
        for (int k = cur - 1; k >= 0 && before < 0; k--)
            before = dm_hist_part(&g_h[k], e->part[i].id);
        dm_status st = before < 0 || now == before ? ST_NONE : now > before ? ST_PASS : ST_WARN;
        if (before < 0 || now == before)
            sec_add(&s, st, LN_TEXT, "%s: %d", title, now);
        else
            sec_add(&s, st, LN_TEXT, "%s: %d (it was %d before)", title, now, before);
    }
    sec_finish(&s);
    view_section(&s, NULL);
    sec_free(&s);
}

void history_screen(void)
{
    static const menu_footer k_delete = { "Y: Delete the history", K_Y };
    int sel = 0;
    load();
    for (;;)
    {
        if (!g_n)
        {
            msg_box("Health History",
                    A.basic ? "There is nothing here yet.\n\nFrom now on, every complete Basic Health Check and Full "
                              "Report adds its scores, so you can see whether something gets worse over time.\n\nThey "
                              "stay on your card, in DSMedic/history.csv."
                            : "There is nothing here yet.\n\nFrom now on, every complete Quick Health Check and Full "
                              "Report adds its scores, so you can see whether something gets worse over time.\n\nThey "
                              "stay on your card, in DSMedic/history.csv.");
            break;
        }
        static menu_item items[SHOWN];
        static char labels[SHOWN][44];
        for (int i = 0; i < g_n; i++)
        {
            const dm_hist_entry *e = &g_h[g_n - 1 - i];
            snprintf(labels[i], sizeof(labels[i]), "%-16s  %-8s %3d", e->when, e->check, e->score);
            items[i] = (menu_item){ labels[i], NULL, -1, false, NULL };
        }
        int c = menu_pick_ex("Health History", items, g_n, &sel, draw_graph, &k_delete);
        if (c >= 0)
            show_entry(g_n - 1 - c);
        else if (c != MENU_FOOTER)
            break;
        else if (ask_yes_no("Delete the history", "This deletes every line of the Health History from the card.",
                            "Delete", "Back"))
        {
            char path[DM_PATH_MAX];
            if (repair_path("history.csv", path, sizeof(path)))
                remove(path);
            load();
        }
    }
    free(g_h);
    g_h = NULL;
}
