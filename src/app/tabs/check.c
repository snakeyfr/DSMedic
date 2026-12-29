// DS Medic - the first tab: the health checks. The console on the top screen
// has the colours of the results.
// SPDX-License-Identifier: MIT
#include "app.h"
#include "catalog.h"
#include "lang.h"

#include <stdio.h>

enum
{
    QUICK,
    FULL,
    BATTERY,
    STRESS,
    RESULTS,
    TILES
};

static void open_tile(int i)
{
    switch (i)
    {
        case QUICK:
            menu_open(quick_check, "quick");
            break;
        case FULL:
            menu_open(full_checkup, "checkup");
            break;
        case BATTERY:
            check_open(catalog_find("battery"));
            break;
        case STRESS:
            check_open(catalog_find("stress"));
            break;
        default:
            menu_open(results_all, NULL);
            break;
    }
}

page_tab check_tab(void)
{
    enum { SEND_X = 26, SEND_Y = 143, SEND_W = SCR_W - 2 * SEND_X, SEND_H = 17 };
    static int sel;
    char checked[40] = "Nothing yet";
    const dm_counts c = app_counts();
    if (c.good + c.look + c.bad)
        phrase(checked, sizeof(checked), "%d {1?part|parts} checked", c.good + c.look + c.bad);
    const ui_tile tiles[TILES] = {
        [QUICK] = { 6, 5, 244, 48, ICO_HEART, A.basic ? "Basic Health Check" : "Quick Health Check",
                    A.basic ? "Start here" : "Start here: a few minutes", .main = true },
        [FULL] = { 6, 58, 119, 39, ICO_CHECKUP, "Full Check-Up", "you help a little" },
        [BATTERY] = { 131, 58, 119, 39, ICO_BATTERY, "Battery Test", "full to empty" },
        [STRESS] = { 6, 101, 119, 39, ICO_STRESS, "Stress Test", "finds rare faults" },
        [RESULTS] = { 131, 101, 119, 39, ICO_REPORT, "Results", checked },
    };
    int drawn = -1;
    page_tab next;
    top_console();
    bot_page();
    button_draw(SEND_X, SEND_Y, SEND_W, SEND_H, "SELECT", "Send device diagnostics info?", false);
    tabs_draw(TAB_CHECK);
    wait_release();
    for (;;)
    {
        if (sel != drawn)
        {
            tiles_draw(tiles, TILES, sel);
            drawn = sel;
            plat_snapshot("DS Medic");
        }
        top_refresh();
        plat_frame();
        if (tab_change(TAB_CHECK, &next))
            return next;
        const bool send = (plat_in()->down & K_SELECT) || hit(SEND_X, SEND_Y, SEND_W, SEND_H);
        const int i = send ? LIST_NONE : tiles_input(tiles, TILES, &sel);
        if (i != LIST_NONE)
            open_tile(i);
        else if (send)
            menu_open(diag_menu, NULL);
        else
            continue;
        return TAB_CHECK; // drawn anew, with the new results
    }
}
