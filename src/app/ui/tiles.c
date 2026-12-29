// DS Medic - tiles: big buttons with an icon. The D-pad goes from one to the
// next, a tap or A opens one.
// SPDX-License-Identifier: MIT
#include "app.h"

#define ROUND 8

// A tile with a note is a card: the icon in a box at the left, both texts beside it.
static void card_draw(const ui_tile *t, uint16_t fill, uint16_t text, uint16_t icon)
{
    const bool big = t->h >= 44;
    const int box = big ? 34 : 24, px = big ? 24 : 16, gap_x = big ? 8 : 5;
    const int x = t->x + gap_x, y = t->y + (t->h - box) / 2;
    ui_round(SCR_BOT, x, y, box, box, 7, t->main ? ui_mix(fill, C_ON_ACC, 46) : ui_mix(fill, C_ACC, 46));
    ui_icon(SCR_BOT, t->icon, big ? UI_BIG : UI_NORMAL, x + (box - px) / 2, y + (box - px) / 2, icon);
    const int tx = x + box + gap_x, w = t->x + t->w - 3 - tx;
    const ui_font *f = big && ui_width(&font_big, t->label) <= w ? &font_big : &font_bold;
    const int gap = big ? 1 : 0, top = t->y + (t->h - f->h - font_small.h - gap) / 2;
    ui_text_fit(SCR_BOT, f, tx, top, w, text, t->label);
    ui_text_fit(SCR_BOT, &font_small, tx, top + f->h + gap, w, t->main ? ui_mix(fill, C_ON_ACC, 215) : C_DIM, t->note);
}

static void tile_draw(const ui_tile *t, bool on)
{
    const uint16_t fill = t->main ? C_ACC : on ? C_SEL : C_PANEL;
    const uint16_t edge = t->main ? C_ACC_D : on ? C_ACC : C_LINE;
    const uint16_t text = t->main ? C_ON_ACC : t->off ? C_DIMMER : on ? C_ON_SEL : C_TEXT;
    const uint16_t icon = t->main ? C_ON_ACC : t->off ? C_DIMMER : C_ACC_L;
    const int e = on ? 2 : 1;
    if (ui_is_light()) // a soft shadow
        ui_round(SCR_BOT, t->x, t->y + 1, t->w, t->h, ROUND, ui_mix(C_BG2, edge, 170));
    ui_round(SCR_BOT, t->x, t->y, t->w, t->h, ROUND, edge);
    ui_round(SCR_BOT, t->x + e, t->y + e, t->w - 2 * e, t->h - 2 * e, ROUND - e, fill);
    if (t->note)
        card_draw(t, fill, text, icon);
    else
    {
        ui_icon(SCR_BOT, t->icon, UI_BIG, t->x + (t->w - 24) / 2, t->y + (t->h - 24 - 13) / 2, icon);
        ui_text_inside(SCR_BOT, &font_small, t->x + 1, t->y + t->h - 16, t->w - 2, 12, text, t->label);
    }
    if (t->mark != ST_NONE)
        ui_icon(SCR_BOT, ui_status_icon(t->mark), UI_SMALL, t->x + t->w - 16, t->y + 4, ui_status_color(t->mark));
}

void tiles_draw(const ui_tile *t, int n, int sel)
{
    for (int i = 0; i < n; i++)
        tile_draw(&t[i], i == sel);
}

// How far two ranges are apart, 0 when they overlap.
static int apart(int a, int a_len, int b, int b_len)
{
    return DM_MAX(DM_MAX(a, b) - DM_MIN(a + a_len, b + b_len), 0);
}

// The tile that is the next one in this direction, or i itself. One that is
// straight ahead comes before all others, also when it is further away.
static int neighbour(const ui_tile *t, int n, int i, int dx, int dy)
{
    enum { NOT_AHEAD = 1000 }; // more than a screen is wide
    const int cx = t[i].x + t[i].w / 2, cy = t[i].y + t[i].h / 2;
    int best = i, best_way = 1 << 20;
    for (int k = 0; k < n; k++)
    {
        const int along = (t[k].x + t[k].w / 2 - cx) * dx + (t[k].y + t[k].h / 2 - cy) * dy;
        const int across = dx ? apart(t[i].y, t[i].h, t[k].y, t[k].h) : apart(t[i].x, t[i].w, t[k].x, t[k].w);
        const int way = along + (across ? NOT_AHEAD + 3 * across : 0);
        if (along >= 10 && way < best_way)
        {
            best = k;
            best_way = way;
        }
    }
    return best;
}

int tiles_input(const ui_tile *t, int n, int *sel)
{
    const plat_input *in = plat_in();
    if (in->down)
        app_entropy(in, sizeof(*in));
    for (int i = 0; i < n; i++)
        if (hit(t[i].x, t[i].y, t[i].w, t[i].h))
            return *sel = i;
    if (in->down & K_A)
        return *sel;
    if (in->repeat & K_LEFT)
        *sel = neighbour(t, n, *sel, -1, 0);
    else if (in->repeat & K_RIGHT)
        *sel = neighbour(t, n, *sel, 1, 0);
    else if (in->repeat & K_UP)
        *sel = neighbour(t, n, *sel, 0, -1);
    else if (in->repeat & K_DOWN)
        *sel = neighbour(t, n, *sel, 0, 1);
    return LIST_NONE;
}
