// DS Medic - the fourth tab: everything about this console, and what can be
// done with the results: save them, show them to a phone, look back.
// SPDX-License-Identifier: MIT
#include "app.h"
#include "catalog.h"
#include "lang.h"

#include <stdio.h>

#define ROWS (INFO_COUNT + 8)

typedef struct
{
    menu_item item[ROWS];
    void (*open[ROWS])(void); // NULL: a page of System Info
    const char *key[ROWS];
    int n;
} info_list;

static void add(info_list *l, menu_item it, void (*open)(void), const char *key)
{
    it.sec = -1;
    l->item[l->n] = it;
    l->open[l->n] = open;
    l->key[l->n++] = key;
}

static void add_pages(info_list *l)
{
    for (int i = 0; i < INFO_COUNT; i++)
        add(l, (menu_item){ .label = info_pages[i].title, .desc = info_pages[i].about,
                            .icon = catalog_icon(info_pages[i].id) }, NULL, "sysinfo");
}

static void list_make(info_list *l)
{
    l->n = 0;
    add(l, (menu_item){ .label = "This console", .head = true }, NULL, NULL);
    add_pages(l);
    add(l, (menu_item){ .label = "Live Monitor", .icon = ICO_LIVE, .desc = catalog_find("live")->what }, live_monitor,
        NULL);
    add(l, (menu_item){ .label = "Your results", .head = true }, NULL, NULL);
    add(l, (menu_item){ .label = "Generate Full Report", .icon = ICO_REPORT,
                        .desc = "Runs every automatic check and saves DSMedic_Report.txt on the card, ready to share for "
                                "help." },
        full_report, "report");
    add(l, (menu_item){ .label = "Share with a phone", .icon = ICO_QR,
                        .desc = "A short summary of the results as a QR code: your phone's camera reads it from the "
                                "screen, with no Wi-Fi needed." },
        diag_share_qr, NULL);
    if (unlocked(DM_FEAT_HISTORY))
        add(l, (menu_item){ .label = "Health History (beta)", .icon = ICO_HISTORY,
                            .desc = "What every check found, with its date, and what is different from the one before. It "
                                    "stays on your card." },
            history_screen, NULL);
}

page_tab info_tab(void)
{
    static int sel;
    info_list l;
    page_tab next;
    list_make(&l);
    const int i = tab_pick(TAB_INFO, "System Info", l.item, l.n, &sel, NULL, &next);
    if (i == LIST_NONE)
        return next;
    if (l.open[i])
        menu_open(l.open[i], l.key[i]);
    else
    {
        const uint32_t gen = A.result_gen;
        sysinfo_screen(i - 1); // the first row is a heading
        after_action(gen, l.key[i]);
    }
    return TAB_INFO;
}
