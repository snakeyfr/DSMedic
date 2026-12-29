// DS Medic - the results of a health check: one row for each part of the
// console, with its worst problem below. A row opens the whole result.
// SPDX-License-Identifier: MIT
#include "app.h"
#include "catalog.h"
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
// the page of one result

// "Run again" goes as deep as the check went for the list it was opened from. On its own, a check goes as deep as the
// Tests tab lets it.
static struct
{
    int sec;
    bool from_list, deep;
} g_page;

static void run_again(int page)
{
    const check_info *c = catalog_of(g_page.sec);
    (void)page;
    c->run(g_page.from_list ? g_page.deep : A.set.thorough || g_page.sec == SEC_MEMORY);
}

void view_check(int sec)
{
    dm_section *list[1] = { &A.sec[sec] };
    const check_info *c = catalog_of(sec);
    g_page.sec = sec;
    view_sections_ex(list, 1, 0, c && c->run ? run_again : NULL, sec == SEC_NAND ? &blocks_button : NULL);
}

// ---------------------------------------------------------------------------
// the list

typedef struct
{
    const int *ids;
    char problem[SEC_COUNT][48];
} results;

static void results_row(void *ctx, int i, list_row *r)
{
    const results *l = ctx;
    const dm_section *s = &A.sec[l->ids[i]];
    r->mark = s->ran && !s->skipped ? s->status : ST_SKIP;
    r->icon = catalog_icon(s->id);
    r->label = tr(dm_plain_name(s->id, s->title));
    r->raw = true; // both lines are in the console's language already
    if (l->problem[i][0])
        r->note = l->problem[i];
    else
        r->value = tr(dm_plain_word(r->mark));
}

static void results_draw(ui_list *list, results *l, int n, const char *title)
{
    char more[96] = "";
    int fixes, tips;
    dm_section *secs[SEC_COUNT];
    for (int i = 0; i < n; i++)
    {
        secs[i] = &A.sec[l->ids[i]];
        if (!secs[i]->ran || !problem_words(secs[i], l->problem[i], sizeof(l->problem[i])))
            l->problem[i][0] = 0;
    }
    const dm_counts c = dm_count_results(secs, n);
    repair_counts(&fixes, &tips);
    if (fixes || tips)
        phrase(more, sizeof(more), "Repair Mode: %d {1?fix|fixes}, %d {2?tip|tips}", fixes, tips);
    top_results(title, &c, more);

    const page_button buttons[] = { BACK_BUTTON, { K_START, "Save", false }, { K_X, "Repair", fixes > 0 } };
    bot_page();
    list_open(list, n, results_row, l, 0, FOOT_Y - 2, list->sel);
    list_draw(list);
    buttons_draw(buttons, DM_ARRAY_LEN(buttons));
    plat_snapshot("results");
}

void results_screen(const int *ids, int n, const char *title, bool deep)
{
    static const page_button k_buttons[] = { BACK_BUTTON, { K_START, "Save", false }, { K_X, "Repair", false } };
    static results l;
    ui_list list = { 0 };
    l.ids = ids;
    results_draw(&list, &l, n, title);
    wait_release();
    while (!plat_quit_requested())
    {
        list_draw(&list);
        top_refresh();
        plat_frame();
        const uint32_t key = buttons_input(k_buttons, DM_ARRAY_LEN(k_buttons));
        const int i = key ? LIST_NONE : list_input(&list);
        if (key == K_B)
            break;
        if (key == K_START)
            write_report();
        else if (key == K_X)
            repair_mode();
        else if (i != LIST_NONE)
        {
            g_page.from_list = true;
            g_page.deep = deep;
            view_check(ids[i]);
            g_page.from_list = false;
        }
        else
            continue;
        results_draw(&list, &l, n, title);
    }
    wait_release();
}

void results_all(void)
{
    int ids[SEC_COUNT], n = 0;
    for (int i = 0; i < SEC_COUNT; i++)
        if (A.sec[i].ran)
            ids[n++] = i;
    if (n)
        results_screen(ids, n, "Results", A.set.thorough);
    else
        msg_box("Results", "Nothing has been checked yet since DS Medic was started.\n\nStart with the health check, or "
                           "test one part on the Tests tab.");
}
