// DS Medic - the frame of every screen: the header with the clock and the
// battery, the title and the key hints at the bottom, buttons and taps.
// SPDX-License-Identifier: MIT
#include "app.h"
#include "lang.h"

#include <stdio.h>
#include <string.h>

#define HEAD_H 52
// The clock and the battery in the top right corner of the header.
#define STAT_X 216 // right of the logo
#define STAT_Y 4
#define STAT_W (SCR_W - STAT_X)
#define STAT_H 34
static struct
{
    bool have;    // read at least once
    uint64_t us;  // when
    char clock[8];
    dm_battery b;
    bool shown;   // drawn by the last top_header()
    uint32_t sum; // of the corner's pixels then
} T;

// Reads the clock and the battery, at most once a second. True when what they show changed.
static bool status_read(void)
{
    uint64_t now = dm_time_us();
    if (T.have && now - T.us < 1000000)
        return false;
    char clock[8] = "";
    dm_battery b;
    dm_rtc_sample r;
    dm_datetime d;
    if (app_rtc_time(&r) && r.ok && dm_rtc_to_datetime(&r, &d))
        snprintf(clock, sizeof(clock), "%02d:%02d", d.hour, d.min);
    dm_battery_decode(plat_battery_raw(), A.hw.dsi_mode, &b);
    bool changed = !T.have || strcmp(clock, T.clock) != 0 || b.bars != T.b.bars || b.charging != T.b.charging;
    T.have = true;
    T.us = now;
    dm_strlcpy(T.clock, clock, sizeof(T.clock));
    T.b = b;
    return changed;
}

static uint32_t status_sum(void)
{
    const uint16_t *fb = ui_fb(SCR_TOP);
    uint32_t h = 2166136261u;
    for (int y = STAT_Y; y < STAT_Y + STAT_H; y++)
        for (int x = STAT_X; x < STAT_X + STAT_W; x++)
            h = (h ^ fb[y * SCR_W + x]) * 16777619u;
    return h;
}

static void status_draw(void)
{
    if (T.have)
    {
        int x = SCR_W - 27, y = 9;
        ui_frame(SCR_TOP, x, y, 20, 10, C_TEXT);
        ui_rect(SCR_TOP, x + 20, y + 3, 2, 4, C_TEXT);
        if (T.b.bars >= 0)
        {
            uint16_t c = T.b.bars >= 2 ? C_TEXT : (T.b.bars == 1 ? C_WARN : C_FAIL);
            ui_rect(SCR_TOP, x + 2, y + 2, T.b.bars == 0 ? 2 : T.b.bars * 4, 6, c);
        }
        if (T.b.charging)
        {
            // a small lightning bolt: in the battery when its level is not known, else left of it
            int bx = T.b.bars < 0 ? x + 14 : x;
            ui_line(SCR_TOP, bx - 3, y, bx - 6, y + 5, C_WARN);
            ui_line(SCR_TOP, bx - 6, y + 5, bx - 2, y + 5, C_WARN);
            ui_line(SCR_TOP, bx - 2, y + 5, bx - 5, y + 10, C_WARN);
        }
    }
    if (T.clock[0])
        ui_text(SCR_TOP, &font_small, SCR_W - 5 - (int)strlen(T.clock) * 6, 25, C_TEXT, T.clock);
    T.shown = true;
    T.sum = status_sum();
}

// The header's background, or a part of it.
static void head_bg(int x, int y, int w, int h)
{
    uint16_t low = ui_mix(C_HEADER, C_BG, 128);
    for (int j = y; j < y + h; j++)
        ui_rect(SCR_TOP, x, j, w, 1, ui_mix(C_HEADER, low, j * 256 / (HEAD_H - 1)));
}

void top_header(void)
{
    ui_clear(SCR_TOP, C_BG);
    head_bg(0, 0, SCR_W, HEAD_H);
    // the logo moves left to make room for the clock and the battery
    ui_image_draw(SCR_TOP, &img_logo, A.identified ? 4 : (SCR_W - img_logo.w) / 2, 4);
    ui_hline(SCR_TOP, 0, HEAD_H, SCR_W, C_ACC_D);
    ui_hline(SCR_TOP, 0, HEAD_H + 1, SCR_W, C_ACC);
    T.shown = false;
    if (A.identified)
    {
        status_read();
        status_draw();
    }
}

void top_refresh(void)
{
    if (!T.shown || !status_read())
        return;
    if (status_sum() != T.sum)
    {
        T.shown = false; // another screen has taken the header's place
        return;
    }
    head_bg(STAT_X, STAT_Y, STAT_W, STAT_H);
    status_draw();
}

void top_identity(int y)
{
    char line[64];
    snprintf(line, sizeof(line), "%s", A.con.name[0] ? A.con.name : "Nintendo DS");
    ui_text_center(SCR_TOP, &font_bold, SCR_W / 2, y, C_TEXT, line);
    phrase(line, sizeof(line), "%s mode " G_BULLET " %s%s", A.hw.dsi_mode ? "DSi" : "DS", DM_EDITION_NAME,
           A.basic ? " " G_BULLET " Basic" : "");
    ui_text_center(SCR_TOP, &font_small, SCR_W / 2, y + 14, C_DIM, line);
}

void bot_title(const char *title, const char *right)
{
    ui_rect(SCR_BOT, 0, 0, SCR_W, 17, C_HEADER);
    ui_image_draw(SCR_BOT, &img_badge, 3, 0);
    ui_text(SCR_BOT, &font_bold, 23, 2, C_ACC_L, title);
    if (right && right[0])
        ui_text_right(SCR_BOT, &font_small, SCR_W - 4, 4, C_DIM, right);
    ui_hline(SCR_BOT, 0, 17, SCR_W, C_ACC);
}

void bot_footer(const char *hint)
{
    ui_rect(SCR_BOT, 0, SCR_H - 12, SCR_W, 12, C_PANEL);
    ui_hline(SCR_BOT, 0, SCR_H - 13, SCR_W, C_LINE);
    ui_textn(SCR_BOT, &font_small, 4, SCR_H - 11, C_DIM, tr(hint), 42);
}

void bot_button(int x, int y, int w, int h, const char *label, bool hot)
{
    ui_round_rect(SCR_BOT, x, y, w, h, hot ? C_ACC : C_PANEL2);
    ui_frame(SCR_BOT, x + 1, y + 1, w - 2, h - 2, hot ? C_ACC_L : C_LINE);
    ui_text_inside(SCR_BOT, &font_small, x, w, y + (h - 10) / 2, hot ? C_BLACK : C_TEXT, label);
}

bool hit(int x, int y, int w, int h)
{
    const plat_input *in = plat_in();
    if (!(in->down & K_TOUCH))
        return false;
    return in->px >= x && in->px < x + w && in->py >= y && in->py < y + h;
}

static const struct
{
    uint8_t x, w;
} k_btn[] = {
    [BTN_LEFT] = { 6, 118 },   [BTN_RIGHT] = { 132, 118 }, [BTN_FIRST] = { 4, 81 },
    [BTN_SECOND] = { 87, 81 }, [BTN_THIRD] = { 170, 81 },  [BTN_MIDDLE] = { 88, 80 },
};
#define PLACE_Y 146
#define PLACE_H 28

void btn_draw(btn_place p, const char *label, bool hot)
{
    bot_button(k_btn[p].x, PLACE_Y, k_btn[p].w, PLACE_H, label, hot);
}

bool btn_hit(btn_place p)
{
    return hit(k_btn[p].x, PLACE_Y, k_btn[p].w, PLACE_H);
}

void wait_release(void)
{
    for (int i = 0; i < 600; i++)
    {
        plat_frame();
        if ((plat_in()->held & (K_ALL_BUTTONS | K_TOUCH)) == 0)
            return;
    }
}

int held_percent(uint64_t *since, bool held)
{
    if (!held)
        *since = 0;
    else if (!*since)
        *since = dm_time_us();
    return held ? (int)((dm_time_us() - *since) / 20000) : 0;
}
