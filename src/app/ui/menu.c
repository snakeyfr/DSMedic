// DS Medic - list menus: the list on the bottom screen, the highlighted entry
// explained on the top one.
// SPDX-License-Identifier: MIT
#include "app.h"

#include <stdio.h>

#define MENU_ROW_H 15
#define MENU_Y0 21
#define MENU_ROWS 10

void top_describe(const char *label, const char *desc, int sec)
{
    top_header();
    top_identity(58);
    ui_round_rect(SCR_TOP, 6, 88, SCR_W - 12, 98, C_PANEL);
    ui_text(SCR_TOP, &font_bold, 14, 93, C_ACC_L, label);
    char lines[6][64];
    int n = ui_wrap(desc ? desc : "", 39, lines, 6);
    for (int i = 0; i < n; i++)
        ui_text(SCR_TOP, &font_small, 14, 110 + i * 11, C_TEXT, lines[i]);
    if (sec >= 0 && sec < SEC_COUNT && A.sec[sec].ran)
    {
        const dm_section *s = &A.sec[sec];
        int y = 172;
        ui_hline(SCR_TOP, 12, y - 4, SCR_W - 24, C_LINE);
        int x = 14;
        x += ui_status_tag(SCR_TOP, x, y, s->status) + 4;
        // the summary starts with the score when there is one
        ui_textn(SCR_TOP, &font_small, x, y, s->scored && s->score >= 0 ? ui_score_color(s->score) : C_DIM,
                 sec_summary_shown(s), (SCR_W - 14 - x) / 6);
    }
}

static void menu_draw(const char *title, const menu_item *items, int n, int sel, int first, const menu_footer *ft)
{
    ui_clear(SCR_BOT, C_BG);
    char right[16];
    snprintf(right, sizeof(right), "%d/%d", sel + 1, n);
    bot_title(title, right);
    for (int r = 0; r < MENU_ROWS && first + r < n; r++)
    {
        int i = first + r;
        const menu_item *it = &items[i];
        int y = MENU_Y0 + r * MENU_ROW_H;
        bool on = i == sel;
        if (on)
        {
            ui_round_rect(SCR_BOT, 2, y, SCR_W - 10, MENU_ROW_H - 1, C_SEL);
            ui_text(SCR_BOT, &font_small, 6, y + 2, C_ACC, G_CURSOR);
        }
        uint16_t col = it->disabled ? C_DIMMER : (on ? C_WHITE : C_TEXT);
        ui_text(SCR_BOT, &font_small, 16, y + 2, col, it->label);
        if (it->sec >= 0 && it->sec < SEC_COUNT && A.sec[it->sec].ran)
        {
            const dm_section *s = &A.sec[it->sec];
            if (s->scored && s->score >= 0)
            {
                char b[8];
                snprintf(b, sizeof(b), "%d", s->score);
                ui_text_right(SCR_BOT, &font_small, SCR_W - 42, y + 2, ui_score_color(s->score), b);
            }
            ui_status_tag(SCR_BOT, SCR_W - 38, y + 2, s->status);
        }
        else if (it->disabled)
            ui_text_right(SCR_BOT, &font_small, SCR_W - 12, y + 2, C_DIMMER, "n/a");
    }
    // scrollbar
    if (n > MENU_ROWS)
    {
        int track = MENU_ROWS * MENU_ROW_H;
        int h = DM_MAX(track * MENU_ROWS / n, 8);
        int y = MENU_Y0 + (track - h) * first / (n - MENU_ROWS);
        ui_rect(SCR_BOT, SCR_W - 5, MENU_Y0, 3, track, C_PANEL2);
        ui_rect(SCR_BOT, SCR_W - 5, y, 3, h, C_ACC_D);
    }
    if (ft)
        bot_button(FOOT_X, FOOT_Y, FOOT_W, FOOT_H, ft->label, false);
    else
        bot_footer("A/tap: open  B: back  " G_UP G_DOWN ": move");
}

int menu_pick(const char *title, const menu_item *items, int n, int *sel, void (*draw_top)(int idx))
{
    return menu_pick_ex(title, items, n, sel, draw_top, NULL);
}

int menu_pick_ex(const char *title, const menu_item *items, int n, int *sel, void (*draw_top)(int idx),
                 const menu_footer *ft)
{
    int cur = DM_CLAMP(*sel, 0, n - 1);
    int first = 0;
    bool redraw = true;
    wait_release();
    for (;;)
    {
        if (cur < first)
            first = cur;
        if (cur >= first + MENU_ROWS)
            first = cur - MENU_ROWS + 1;
        if (redraw)
        {
            if (draw_top) // first: the colour picker changes the colours there
                draw_top(cur);
            else
                top_describe(items[cur].label, items[cur].disabled && items[cur].why ? items[cur].why : items[cur].desc,
                             items[cur].sec);
            menu_draw(title, items, n, cur, first, ft);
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
        int old = cur;
        int choose = -1;
        if (in->repeat & K_DOWN)
            cur = (cur + 1) % n;
        if (in->repeat & K_UP)
            cur = (cur + n - 1) % n;
        if (in->repeat & K_RIGHT)
            cur = DM_MIN(cur + MENU_ROWS, n - 1);
        if (in->repeat & K_LEFT)
            cur = DM_MAX(cur - MENU_ROWS, 0);
        if (in->down & K_TOUCH)
        {
            if (in->px < SCR_W - 8 && in->py >= MENU_Y0 && in->py < MENU_Y0 + MENU_ROWS * MENU_ROW_H)
            {
                int i = first + (in->py - MENU_Y0) / MENU_ROW_H;
                if (i < n)
                {
                    if (i == cur)
                        choose = i;
                    cur = i;
                }
            }
            else if (in->px >= SCR_W - 8 && n > MENU_ROWS)
            {
                // scrollbar: jump
                int rel = DM_CLAMP(in->py - MENU_Y0, 0, MENU_ROWS * MENU_ROW_H - 1);
                cur = rel * n / (MENU_ROWS * MENU_ROW_H);
            }
        }
        if (in->down & K_A)
            choose = cur;
        if (cur != old)
            redraw = true;
        if (choose >= 0)
        {
            *sel = choose;
            if (items[choose].disabled)
            {
                msg_box(items[choose].label, items[choose].why ? items[choose].why : "Not available here.");
                redraw = true;
                continue;
            }
            wait_release();
            return choose;
        }
        if (in->down & K_B)
        {
            *sel = cur;
            wait_release();
            return -1;
        }
    }
}
