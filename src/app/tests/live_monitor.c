// DS Medic - the Live Monitor: what the console measures right now, as numbers
// that change while you look. No result.
// SPDX-License-Identifier: MIT
#include "lang.h"
#include "test_parts.h"

#include <stdio.h>
#include <string.h>

static const char k_title[] = "Live Monitor";

typedef struct
{
    uint64_t start_us;
    uint32_t start_frames;
    uint32_t second; // the one that is shown
    uint32_t frames_before;
    uint32_t per_second;
    int mic;         // percent
    dm_arm7_info temp; // the touch chip's, only known in DS mode
} monitor;

static void battery_rows(int x, int w, int y)
{
    dm_battery b;
    char t[24];
    dm_battery_decode(plat_battery_raw(), A.hw.dsi_mode, &b);
    if (b.ds_style)
        dm_strlcpy(t, dm_battery_words(&b), sizeof(t));
    else if (b.bars >= 0)
        snprintf(t, sizeof(t), "%d/4", b.bars);
    else
        dm_strlcpy(t, "?", sizeof(t)); // while it charges, a DSi does not say it
    y = value_row(SCR_TOP, x, y, w, "Battery", t);
    y = value_row(SCR_TOP, x, y, w, "Charger", b.charging ? "yes" : "no");
    const int light = plat_backlight_get();
    snprintf(t, sizeof(t), light >= 0 ? "%d" : "?", light);
    value_row(SCR_TOP, x, y, w, "Backlight", t);
}

static void time_rows(const monitor *m, int x, int w, int y)
{
    char t[24];
    const int64_t now = plat_unix_time();
    if (now)
        snprintf(t, sizeof(t), "%02d:%02d:%02d", (int)(now / 3600 % 24), (int)(now / 60 % 60), (int)(now % 60));
    else
        dm_strlcpy(t, "?", sizeof(t));
    y = value_row(SCR_TOP, x, y, w, "Clock", t);
    snprintf(t, sizeof(t), "%lu:%02lu", (unsigned long)(m->second / 60), (unsigned long)(m->second % 60));
    y = value_row(SCR_TOP, x, y, w, "Open for", t);
    snprintf(t, sizeof(t), "%lu/s", (unsigned long)m->per_second);
    value_row(SCR_TOP, x, y, w, "Pictures", t);
}

static void other_rows(const monitor *m, int x, int w, int y)
{
    char t[24];
    snprintf(t, sizeof(t), "%lu KB", (unsigned long)(plat_heap_free() / 1024));
    y = value_row(SCR_TOP, x, y, w, "Free memory", t);
    bool in;
    if (plat_slot1_status(NULL, &in))
        y = value_row(SCR_TOP, x, y, w, "Game card", in ? "in the slot" : "none");
    else if (!A.hw.dsi_mode)
        y = value_row(SCR_TOP, x, y, w, "Slot 2", plat_slot2_present() ? "a cartridge" : "empty");
    if (m->temp.tsc_ok)
    {
        dm_fmt_tenths(t, sizeof(t), (int32_t)((int64_t)m->temp.tsc_temp * 10 / 4096), false);
        dm_strlcpy(t + strlen(t), " " G_DEGREE "C", sizeof(t) - strlen(t));
        value_row(SCR_TOP, x, y, w, "Touch chip", t);
    }
}

// Once a second
static void top_draw(monitor *m)
{
    enum { LEFT = 14, RIGHT = 138, W = 104 };
    top_page(k_title);
    ui_card(SCR_TOP, 6, 24, 120, 62);
    ui_card(SCR_TOP, 130, 24, 120, 62);
    ui_card(SCR_TOP, 6, 92, SCR_W - 12, 62);
    battery_rows(LEFT, W, 30);
    time_rows(m, RIGHT, W, 30);
    other_rows(m, LEFT, SCR_W - 28, 98);
    ui_card(SCR_TOP, 6, 160, SCR_W - 12, 26);
    ui_icon(SCR_TOP, ICO_MIC, UI_SMALL, 14, 167, C_ACC_L);
}

static void bottom_draw(const plat_input *in, int hold)
{
    char t[48];
    art_look a = { .held = in->held };
    art_box screen;
    bot_page();
    art_lower_half(SCR_BOT, 16, 6, 224, &a, &screen);
    if (in->touching)
    {
        const int x = screen.x + in->px * screen.w / SCR_W, y = screen.y + in->py * screen.h / SCR_H;
        ui_disc(SCR_BOT, x, y, 3, C_ACC);
        snprintf(t, sizeof(t), "x %d  y %d   (%u, %u)", in->px, in->py, in->rawx, in->rawy);
    }
    else
        phrase(t, sizeof(t), "Press buttons or touch the screen");
    ui_text_center(SCR_BOT, &font_small, SCR_W / 2, 146, C_DIM, t);
    button_draw(60, FOOT_Y + 2, SCR_W - 120, FOOT_H - 5, "B", "Hold to leave", hold > 0);
    if (hold > 0)
        ui_bar(SCR_BOT, 60, FOOT_Y - 4, SCR_W - 120, 5, hold, C_ACC, C_PANEL2);
}

static void mic_draw(monitor *m)
{
    int peak, rms;
    if (!plat_mic_level(&peak, &rms))
        return;
    m->mic = DM_MAX(DM_MIN(peak * 100 / 12000, 100), m->mic - 4);
    ui_bar(SCR_TOP, 34, 169, SCR_W - 54, 8, m->mic, C_ACC, C_PANEL2);
}

void live_monitor(void)
{
    monitor m = { .second = UINT32_MAX, .start_us = dm_time_us(), .start_frames = plat_frames() };
    const bool mic = plat_mic_start();
    uint32_t held = UINT32_MAX;
    uint64_t held_since = 0;
    int hold = 0;
    bool touched = false;
    wait_release();
    while (hold < 100 && !plat_quit_requested())
    {
        const plat_input *in = plat_in();
        const uint32_t s = (uint32_t)((dm_time_us() - m.start_us) / 1000000);
        if (s != m.second)
        {
            m.per_second = m.second == UINT32_MAX ? 0 : plat_frames() - m.frames_before;
            m.frames_before = plat_frames();
            m.second = s;
            if (!A.hw.dsi_mode)
                plat_arm7(DM_CMD_TEMP, 0, &m.temp);
            top_draw(&m);
        }
        if (mic)
            mic_draw(&m);
        const int was = hold;
        hold = held_percent(&held_since, (in->held & K_B) || (in->touching && in->py >= FOOT_Y));
        if (in->held != held || in->touching || touched || hold / 5 != was / 5)
            bottom_draw(in, hold);
        held = in->held;
        touched = in->touching;
        if (s == 2 && m.per_second)
            plat_snapshot("live monitor");
        top_refresh();
        plat_frame();
    }
    if (mic)
        plat_mic_stop();
    wait_release();
}
