// DS Medic - the Screen Lab: more pictures for looking closely at the LCDs. No
// result, only your eyes can judge them.
//
// The ideas and what to look for come from Han-Kwang Nienhuys' LCD monitor test
// images (http://www.lagom.nl/lcd-test/): black level, white saturation,
// gradient, inversion and response time. The pictures are DS Medic's own.
// SPDX-License-Identifier: MIT
#include "lang.h"
#include "test_pictures.h"

#include <stdio.h>

static const char k_title[] = "Screen Lab";

// ---------------------------------------------------------------------------
// eight squares that are hardly different from what is around them

static void squares(int scr, uint16_t back, int first, int step, uint16_t text)
{
    ui_clear(scr, back);
    for (int i = 0; i < 8; i++)
    {
        const int x = 14 + i % 4 * 60, y = 18 + i / 4 * 84, v = first + i * step;
        char t[4];
        ui_rect(scr, x, y, 48, 54, gray15(v));
        snprintf(t, sizeof(t), "%d", v);
        ui_text_center(scr, &font_small, x + 24, y + 58, text, t);
    }
}

static void black_level(int scr)
{
    squares(scr, C_BLACK, 1, 1, gray15(9));
}

static void white_level(int scr)
{
    squares(scr, C_WHITE, 30, -1, gray15(20));
}

// ---------------------------------------------------------------------------

static void gray_steps(int scr)
{
    for (int i = 0; i < 32; i++)
    {
        ui_rect(scr, i * 8, 0, 8, SCR_H / 2, gray15(i));
        ui_rect(scr, i * 8, SCR_H / 2, 8, SCR_H / 2, gray15(31 - i));
    }
}

static void fine_lines(int scr)
{
    ui_clear(scr, C_WHITE);
    for (int x = 0; x < SCR_W / 2; x += 2)
        ui_vline(scr, x, 0, SCR_H, C_BLACK);
    for (int y = 0; y < SCR_H; y += 2)
        ui_hline(scr, SCR_W / 2, y, SCR_W / 2, C_BLACK);
}

// Black and gray in turn: an LCD turns the voltage of its dots round with every picture, and a pattern that fits this
// turning may flicker.
static void turn_pattern(int scr, int wide, int high)
{
    uint16_t *fb = ui_fb(scr);
    ui_clear(scr, C_BLACK);
    for (int y = 0; y < SCR_H; y++)
        for (int x = 0; x < SCR_W; x++)
            if (((wide ? x / wide : 0) + (high ? y / high : 0)) & 1)
                fb[y * SCR_W + x] = gray15(16);
}

static void turn_dots(int scr)
{
    turn_pattern(scr, 1, 1);
}
static void turn_columns(int scr)
{
    turn_pattern(scr, 1, 0);
}
static void turn_rows(int scr)
{
    turn_pattern(scr, 0, 1);
}
static void turn_pairs(int scr)
{
    turn_pattern(scr, 1, 2);
}

// ---------------------------------------------------------------------------
// things that move

static const struct
{
    int y, speed;
    uint8_t back, front;
} k_lanes[] = { { 0, 2, 0, 31 }, { 48, 4, 0, 31 }, { 96, 2, 12, 22 }, { 144, 2, 31, 0 } };
#define BLOCK 24

static void motion(int scr)
{
    for (size_t i = 0; i < DM_ARRAY_LEN(k_lanes); i++)
        ui_rect(scr, 0, k_lanes[i].y, SCR_W, 48, gray15(k_lanes[i].back));
}

static void motion_move(int frame)
{
    for (size_t i = 0; i < DM_ARRAY_LEN(k_lanes); i++)
    {
        const int v = k_lanes[i].speed, x = frame * v % (SCR_W + BLOCK) - BLOCK, y = k_lanes[i].y + 12;
        for (int scr = 0; scr < 2; scr++)
        {
            ui_rect(scr, x > 0 ? x - v : SCR_W - v * 2, y, x > 0 ? v : v * 2, BLOCK, gray15(k_lanes[i].back));
            ui_rect(scr, x, y, BLOCK, BLOCK, gray15(k_lanes[i].front));
        }
    }
}

// ---------------------------------------------------------------------------

static void same_colors(int scr)
{
    static const uint16_t k_colors[] = {
        RGB15C(255, 255, 255), RGB15C(200, 200, 200), RGB15C(128, 128, 128), RGB15C(64, 64, 64),
        RGB15C(240, 200, 168),  RGB15C(200, 72, 64),   RGB15C(96, 168, 80),   RGB15C(72, 104, 184),
        RGB15C(248, 224, 96),   RGB15C(240, 152, 56),  RGB15C(152, 96, 168),  RGB15C(96, 192, 200),
    };
    for (int i = 0; i < 12; i++)
        ui_rect(scr, i % 4 * 64, i / 4 * 64, 64, 64, k_colors[i]);
}

static const test_picture k_pictures[] = {
    { "Black level", "Eight squares on black. In a dark room even the first ones should be visible.", black_level, NULL },
    { "White level", "Eight squares on white. Even the first ones should be visible.", white_level, NULL },
    { "Gray steps", "32 even steps, dark to bright and back. None may be missing or have a colour.", gray_steps, NULL },
    { "Fine lines", "Lines of one dot, upright and flat. Both halves should look calm and even.", fine_lines, NULL },
    { "Flicker: dots", "One of the four flicker pictures may flicker slightly. Strong flicker is a fault.", turn_dots,
      NULL },
    { "Flicker: columns", "One of the four flicker pictures may flicker slightly. Strong flicker is a fault.",
      turn_columns, NULL },
    { "Flicker: rows", "One of the four flicker pictures may flicker slightly. Strong flicker is a fault.", turn_rows,
      NULL },
    { "Flicker: pairs", "One of the four flicker pictures may flicker slightly. Strong flicker is a fault.", turn_pairs,
      NULL },
    { "Motion", "The squares should have clean edges. A long trail behind them means that the screen is slow.", motion,
      motion_move },
    { "Both screens", "Both show the same colours: compare them. An even yellow tint or a dark corner shows up here.",
      same_colors, NULL },
};

static const ui_icon_id k_icons[DM_ARRAY_LEN(k_pictures)] = {
    ICO_MOON, ICO_SUN, ICO_STACK, ICO_LIST, ICO_GRAPHICS, ICO_GRAPHICS, ICO_GRAPHICS, ICO_GRAPHICS, ICO_REPEAT,
    ICO_SCREENLAB,
};

void screen_lab(void)
{
    static int sel;
    menu_item items[DM_ARRAY_LEN(k_pictures)];
    for (size_t i = 0; i < DM_ARRAY_LEN(k_pictures); i++)
        items[i] = (menu_item){ .label = k_pictures[i].name, .desc = k_pictures[i].look, .icon = k_icons[i], .sec = -1 };
    int i;
    while ((i = menu_pick(k_title, items, DM_ARRAY_LEN(items), &sel, NULL)) >= 0)
        pictures_show(&k_pictures[i], (int)DM_ARRAY_LEN(k_pictures) - i);
}
