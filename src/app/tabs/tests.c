// DS Medic - the second tab: every part of the console, with all its checks
// (catalog.h). The top screen shows where the part is.
// SPDX-License-Identifier: MIT
#include "app.h"
#include "catalog.h"
#include "lang.h"

#define COLUMNS 4
#define TILES 12

typedef struct
{
    ui_tile tile[TILES];
    part_id part[TILES];
    int n;
} grid;

// The parts that this console has. Those that only another start reaches are dimmed.
static void grid_make(grid *g)
{
    enum { X = 5, Y = 4, W = 59, H = 49, GAP_X = 3, GAP_Y = 4 };
    char why[320];
    g->n = 0;
    for (int p = 0; p < PART_COUNT && g->n < TILES; p++)
    {
        const bool can = part_possible((part_id)p, why, sizeof(why));
        if (!can && !why[0])
            continue;
        const int worst = app_worst(part_results((part_id)p));
        g->part[g->n] = (part_id)p;
        g->tile[g->n] = (ui_tile){ .x = (int16_t)(X + g->n % COLUMNS * (W + GAP_X)),
                                   .y = (int16_t)(Y + g->n / COLUMNS * (H + GAP_Y)),
                                   .w = W,
                                   .h = H,
                                   .icon = catalog_parts[p].icon,
                                   .label = catalog_parts[p].label,
                                   .mark = worst < 0 ? ST_NONE : A.sec[worst].status,
                                   .off = !can };
        g->n++;
    }
}

// Where the part is on the drawn console. ART_PARTS: inside.
static art_part place_of(part_id p)
{
    switch (p)
    {
        case PART_DISPLAY:
            return ART_SCREENS;
        case PART_TOUCH:
            return ART_TOUCH;
        case PART_BUTTONS:
            return ART_BUTTONS;
        case PART_SOUND:
            return ART_SPEAKERS;
        case PART_CAMERAS:
            return ART_CAMERA;
        case PART_POWER:
            return ART_LIGHT;
        case PART_CARD:
        case PART_SLOTS:
            return ART_CARD;
        default:
            return ART_PARTS;
    }
}

static void part_top(part_id p)
{
    enum { X = 134, W = SCR_W - X - 6 };
    const part_info *info = &catalog_parts[p];
    art_look look = { 0 };
    art_box upper;
    if (place_of(p) != ART_PARTS)
        look.part[place_of(p)] = C_ACC;
    top_page("All Tests");
    art_console(SCR_TOP, 10, 28, 112, &look, &upper, NULL);
    ui_icon(SCR_TOP, info->icon, UI_BIG, upper.x + (upper.w - 24) / 2, upper.y + (upper.h - 24) / 2, C_WHITE);
    const int y = ui_para(SCR_TOP, &font_bold, X, 27, W, 2, C_TEXT, part_title(p));
    ui_text_box(SCR_TOP, X, y + 3, W, 156 - y - 3, C_DIM, info->what);
    char why[320];
    const bool can = part_possible(p, why, sizeof(why));
    const int worst = app_worst(part_results(p));
    ui_card(SCR_TOP, 8, 161, SCR_W - 16, 24);
    if (worst < 0 || !can)
    {
        ui_text(SCR_TOP, &font_small, 18, 167, C_DIM, can ? "Not checked yet" : "Not possible here: A says why");
        return;
    }
    const dm_section *s = &A.sec[worst];
    ui_icon(SCR_TOP, ui_status_icon(s->status), UI_SMALL, 16, 167, ui_status_color(s->status));
    ui_text_fit_raw(SCR_TOP, &font_text, 33, 165, SCR_W - 50, C_TEXT, sec_summary_shown(s));
}

page_tab tests_tab(void)
{
    static int sel;
    int drawn = -1;
    grid g;
    page_tab next;
    grid_make(&g);
    bot_page();
    tabs_draw(TAB_TESTS);
    wait_release();
    for (;;)
    {
        if (sel != drawn)
        {
            part_top(g.part[sel]);
            tiles_draw(g.tile, g.n, sel);
            drawn = sel;
            plat_snapshot("All Tests");
        }
        top_refresh();
        plat_frame();
        if (tab_change(TAB_TESTS, &next))
            return next;
        const int i = tiles_input(g.tile, g.n, &sel);
        if (i == LIST_NONE)
            continue;
        if (i != drawn) // tapped: a question about it comes on the lower screen only
            part_top(g.part[i]);
        char why[320];
        if (part_possible(g.part[i], why, sizeof(why)))
            part_open(g.part[i]);
        else
            msg_box(part_title(g.part[i]), why);
        return TAB_TESTS; // drawn anew, with the new results
    }
}
