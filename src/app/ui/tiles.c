// DS Medic - menus of big buttons with icons: all on one screen, and one tap
// opens one.
// SPDX-License-Identifier: MIT
#include "app.h"

#define TILE_Y0 21
#define TILE_GAP 2
#define TILE_MAX_H 52
#define WIDE_H 34

typedef struct
{
    int x, y, w, h;
} tile_rect;

static tile_rect tile_at(int i, int n, int cols, bool wide, bool footer)
{
    int y0 = TILE_Y0, bottom = footer ? FOOT_Y - 3 : SCR_H - 15;
    if (wide)
    {
        if (i == 0)
            return (tile_rect){ 4, y0, SCR_W - 8, WIDE_H };
        y0 += WIDE_H + TILE_GAP;
        i--;
        n--;
    }
    int rows = (n + cols - 1) / cols;
    int w = (SCR_W - 8 + TILE_GAP) / cols, h = DM_MIN((bottom - y0 + TILE_GAP) / rows, TILE_MAX_H);
    return (tile_rect){ 4 + i % cols * w, y0 + i / cols * h, w - TILE_GAP, h - TILE_GAP };
}

static void tile_draw(const app_tile *t, tile_rect r, bool wide, bool on)
{
    // the wide one is what to do first: it is in the accent colour
    uint16_t bg = wide ? (on ? C_ACC : C_ACC_D) : on ? C_SEL : C_PANEL;
    uint16_t text = wide ? (on ? C_ON_ACC : C_WHITE) : t->why ? C_DIMMER : on ? C_ON_SEL : C_TEXT;
    ui_box(SCR_BOT, r.x, r.y, r.w, r.h, on ? C_ACC_L : wide ? C_ACC : C_LINE, bg);
    uint16_t ico = wide || t->why ? text : C_ACC_L;
    int sec = app_worst(t->secs);
    if (!t->why && sec >= 0) // how it went: the colour, and a sign for whoever can't tell the colours apart
    {
        ico = ui_status_color(A.sec[sec].status);
        ui_text(SCR_BOT, &font_small, r.x + r.w - 10, r.y + 3, ico, ui_status_glyph(A.sec[sec].status));
    }
    if (r.w < 90) // three columns: the icon above the label
    {
        int y = r.y + (r.h - UI_ICON - font_bold.h) / 2;
        ui_icon(SCR_BOT, t->icon, r.x + (r.w - UI_ICON) / 2, y, ico, bg);
        ui_text_inside(SCR_BOT, &font_bold, r.x, r.w, y + UI_ICON, text, t->label);
        return;
    }
    ui_icon(SCR_BOT, t->icon, r.x + 6, r.y + (r.h - UI_ICON) / 2, ico, bg);
    const ui_font *f = wide ? &font_big : &font_bold;
    int x = r.x + 12 + UI_ICON, h = f->h + (t->note ? font_small.h : 0), y = r.y + (r.h - h) / 2;
    ui_text(SCR_BOT, f, x, y, text, t->label);
    if (t->note)
        ui_text(SCR_BOT, &font_small, x, y + f->h, wide || on ? text : C_DIM, t->note);
}

// Where the d-pad goes from tile cur.
static int tile_move(int cur, uint32_t keys, int n, int cols, bool wide)
{
    int lead = wide ? 1 : 0, count = n - lead, i = cur - lead;
    if (i < 0) // the wide tile is above all columns
        return keys & (K_DOWN | K_RIGHT) ? lead : keys & (K_UP | K_LEFT) ? n - 1 : cur;
    if (keys & K_RIGHT)
        return cur + 1 < n ? cur + 1 : 0;
    if (keys & K_LEFT)
        return cur > 0 ? cur - 1 : n - 1;
    if (keys & K_DOWN)
        return i + cols < count ? cur + cols : wide ? 0 : i % cols;
    if (keys & K_UP)
    {
        if (i >= cols)
            return cur - cols;
        if (wide)
            return 0;
        int last = (count - 1) / cols * cols + i;
        return last < count ? last : last - cols;
    }
    return cur;
}

int tiles_pick(const char *title, const app_tile *tiles, int n, int cols, bool wide, int *sel,
               void (*draw_top)(int idx), const menu_footer *ft)
{
    int cur = DM_CLAMP(*sel, 0, n - 1);
    bool redraw = true;
    wait_release();
    for (;;)
    {
        if (redraw)
        {
            draw_top(cur);
            ui_clear(SCR_BOT, C_BG);
            bot_title(title, wide ? DM_VERSION_STR : "");
            for (int i = 0; i < n; i++)
                tile_draw(&tiles[i], tile_at(i, n, cols, wide, ft), wide && i == 0, i == cur);
            if (ft)
                bot_button(FOOT_X, FOOT_Y, FOOT_W, FOOT_H, ft->label, false);
            else
                bot_footer("A/tap: open  B: back");
            plat_snapshot(title);
            redraw = false;
        }
        top_refresh();
        plat_frame();
        const plat_input *in = plat_in();
        if (in->down)
            app_entropy(in, sizeof(*in));
        if (ft && ((in->down & ft->key) || hit(FOOT_X, FOOT_Y, FOOT_W, FOOT_H)))
        {
            *sel = cur;
            wait_release();
            return MENU_FOOTER;
        }
        int old = cur, choose = in->down & K_A ? cur : -1;
        cur = tile_move(cur, in->repeat, n, cols, wide);
        for (int i = 0; i < n; i++)
        {
            tile_rect r = tile_at(i, n, cols, wide, ft);
            if (hit(r.x, r.y, r.w, r.h))
                choose = cur = i;
        }
        if (cur != old)
        {
            redraw = true;
            if (choose >= 0) // show what was tapped
            {
                tile_draw(&tiles[old], tile_at(old, n, cols, wide, ft), wide && old == 0, false);
                tile_draw(&tiles[cur], tile_at(cur, n, cols, wide, ft), wide && cur == 0, true);
            }
        }
        if (choose < 0 && !(in->down & K_B))
            continue;
        *sel = cur;
        wait_release();
        if (choose < 0)
            return -1;
        if (!tiles[choose].why)
            return choose;
        msg_box(tiles[choose].name ? tiles[choose].name : tiles[choose].label, tiles[choose].why);
        redraw = true;
    }
}
