// DS Medic - the Battery Test: one page with what the console says about its
// battery, and the test that measures how long a full one lasts
// (src/core/tests/battery_run.c).
// SPDX-License-Identifier: MIT
#include "app.h"
#include "lang.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

static const char k_title[] = "Battery Test";
#define STEP_S 120 // seconds between two lines of the log

static void log_path(char *out, size_t len)
{
    snprintf(out, len, "%sDSMedic/battery_log.csv", plat_root());
}

void battery_load_log(void)
{
    memset(&A.run, 0, sizeof(A.run));
    if (!plat_root()[0])
        return;
    char path[DM_PATH_MAX];
    log_path(path, sizeof(path));
    FILE *f = fopen(path, "rb");
    const size_t max = 48 * 1024;
    char *text = f ? malloc(max + 1) : NULL;
    if (text)
    {
        text[fread(text, 1, max, f)] = '\0';
        dm_run_read(text, &A.run);
        free(text);
    }
    if (f)
        fclose(f);
}

static dm_battery gauge(void)
{
    dm_battery b;
    dm_battery_decode(plat_battery_raw(), A.hw.dsi_mode, &b);
    return b;
}

// The battery as a picture, with the console's word for it.
static void gauge_draw(int y, const dm_battery *b)
{
    enum { X = 20, W = 74, H = 36, TEXT_X = 110 };
    const bool known = b->bars >= 0; // a DSi doesn't say it while it charges
    const uint16_t c = b->bars >= 2 ? C_PASS : C_FAIL;
    ui_round_edge(SCR_BOT, X, y, W, H, 7, C_DIM, C_PANEL);
    ui_round(SCR_BOT, X + W + 1, y + 11, 4, 14, 2, C_DIM);
    for (int i = 0; i < 4; i++)
        ui_round(SCR_BOT, X + 5 + i * 16, y + 5, 14, H - 10, 3, i < b->bars ? c : C_PANEL2);
    ui_text(SCR_BOT, &font_big, TEXT_X, y, C_TEXT, known ? dm_battery_words(b) : "not known");
    ui_icon(SCR_BOT, ICO_POWER, UI_SMALL, TEXT_X, y + 24, b->charging ? C_ACC_L : C_DIMMER);
    ui_text(SCR_BOT, &font_small, TEXT_X + 15, y + 23, C_DIM,
            !known ? "while charging" : b->charging ? "charger connected" : "charger not connected");
}

// ---------------------------------------------------------------------------
// the test

static bool log_add(const char *line, const char *how)
{
    char path[DM_PATH_MAX];
    log_path(path, sizeof(path));
    FILE *f = fopen(path, how);
    if (!f)
        return false;
    bool ok = fputs(line, f) >= 0;
    return fclose(f) == 0 && ok;
}

// "Hold B" is a button that only stops the test when it is held.
#define STOP_X 60
#define STOP_W (SCR_W - 2 * STOP_X)

static void run_draw(uint32_t s, const dm_battery *b, bool saved, int hold)
{
    char t[40];
    top_page(k_title);
    ui_card(SCR_TOP, 14, 50, SCR_W - 28, 92);
    snprintf(t, sizeof(t), "%lu:%02lu:%02lu", (unsigned long)(s / 3600), (unsigned long)(s / 60 % 60),
             (unsigned long)(s % 60));
    ui_text_center(SCR_TOP, &font_huge, SCR_W / 2, 66, C_TEXT, t);
    ui_text_center(SCR_TOP, &font_small, SCR_W / 2, 114, C_DIM, "hours, minutes and seconds on the battery");

    bot_page();
    ui_card(SCR_BOT, 5, 5, SCR_W - 10, FOOT_Y - 9);
    gauge_draw(16, b);
    ui_hline(SCR_BOT, 16, 62, SCR_W - 32, C_LINE);
    if (!saved)
        ui_text_box(SCR_BOT, 16, 70, SCR_W - 32, 84, C_FAIL,
                    "The card cannot be written to: this test will have no result.");
    else if (b->charging)
        ui_text_box(SCR_BOT, 16, 70, SCR_W - 32, 84, C_WARN, "Unplug the charger: with it, the test has no result.");
    else
        ui_text_box(SCR_BOT, 16, 70, SCR_W - 32, 84, C_TEXT,
                    "Leave the console open until it turns off by itself, and leave the brightness as it is. Then "
                    "charge it and start DS Medic again: this page shows the result.");
    button_draw(STOP_X, FOOT_Y + 2, STOP_W, FOOT_H - 5, "B", "Hold to stop", hold > 0);
    if (hold > 0)
        ui_bar(SCR_BOT, STOP_X, FOOT_Y - 4, STOP_W, 5, hold, C_ACC, C_PANEL2);
}

static void run(void)
{
    if (A.run.state >= DM_RUN_STOPPED &&
        !ask_yes_no(k_title, "The new test replaces the last result. Start it?", "Start", "Cancel"))
        return;
    char line[96], dir[DM_PATH_MAX];
    snprintf(dir, sizeof(dir), "%sDSMedic", plat_root());
    mkdir(dir, 0777);
    dm_battery b = gauge();
    dm_run_head(line, sizeof(line), A.con.short_name, plat_backlight_get(), A.hw.dsi_mode);
    bool saved = log_add(line, "wb");
    dm_run_line(line, sizeof(line), 0, b.raw, b.charging);
    if (!saved || !log_add(line, "ab"))
    {
        msg_box(k_title, "The test keeps a log on the card, but it could not be written.");
        return;
    }
    plat_sleep_allowed(false);
    wait_release();
    const uint64_t t0 = dm_time_us();
    uint32_t next = STEP_S, drawn = UINT32_MAX;
    bool charging = b.charging; // as it stands in the log
    uint64_t held_since = 0; // B; 0 = not held
    int hold = 0;
    while (hold < 100 && !plat_quit_requested())
    {
        plat_frame();
        uint32_t s = (uint32_t)((dm_time_us() - t0) / 1000000);
        if (s != drawn)
            b = gauge();
        if (s >= next || b.charging != charging)
        {
            next = s >= next ? next + STEP_S : next;
            charging = b.charging;
            dm_run_line(line, sizeof(line), s, b.raw, b.charging);
            saved = log_add(line, "ab") && saved;
        }
        const int was = hold;
        const bool stylus = plat_in()->touching && plat_in()->py >= FOOT_Y;
        hold = held_percent(&held_since, stylus || (plat_in()->held & K_B));
        if (s == drawn && hold / 5 == was / 5)
            continue;
        drawn = s;
        run_draw(s, &b, saved, hold);
        if (s == 0)
            plat_snapshot("runtime");
    }
    log_add(DM_RUN_END, "ab");
    plat_sleep_allowed(true);
    wait_release();
    battery_load_log();
    run_power(false);
}

// ---------------------------------------------------------------------------
// the page

static const page_button k_buttons[] = { BACK_BUTTON, { K_A, "Start", true } };

// The last test's time next to Nintendo's for a new battery, or what the test is.
static void result_text(char *t, size_t len)
{
    char hours[32];
    if (A.run.state < DM_RUN_STOPPED)
    {
        phrase(t, len,
               "A console cannot tell how worn its battery is. This test runs it from full until it turns off, which "
               "takes hours, and puts the time next to Nintendo's for a new battery.");
        return;
    }
    phrase(t, len,
           A.run.state == DM_RUN_EMPTY
               ? "Last test: %lu h %02lu min until the battery was low, %lu h %02lu min until the console was off."
               : "Last test: %lu h %02lu min until the battery was low, stopped after %lu h %02lu min.",
           (unsigned long)(A.run.low_min / 60), (unsigned long)(A.run.low_min % 60),
           (unsigned long)(A.run.end_min / 60), (unsigned long)(A.run.end_min % 60));
    if (!A.run.new_to)
        return;
    dm_run_new_hours(&A.run, hours, sizeof(hours));
    phrase_add(t, len, A.run.any_level ? "\nA new battery: %s, depending on the brightness, says Nintendo."
                                       : "\nA new battery: %s at this brightness, says Nintendo.",
               hours);
}

static void page_draw(const dm_battery *b, const char *how)
{
    char t[300];
    result_text(t, sizeof(t));
    top_describe(k_title, ICO_BATTERY, k_title, t, -1);
    bot_page();
    ui_card(SCR_BOT, 5, 5, SCR_W - 10, FOOT_Y - 9);
    gauge_draw(16, b);
    ui_hline(SCR_BOT, 16, 62, SCR_W - 32, C_LINE);
    ui_text_box(SCR_BOT, 16, 70, SCR_W - 32, 84, C_TEXT, how);
    buttons_draw(k_buttons, 2);
}

static const char *next_step(const dm_battery *b, bool *ready)
{
    *ready = false;
    if (!plat_root()[0])
        return "This test keeps a log on the card, but there is no card it can write to.";
    if (b->charging)
        return "Let it charge until the charge light goes out. Then unplug the charger and start.";
    if (b->bars < 4)
        return "First charge the console until the charge light goes out. Then unplug the charger and start.";
    *ready = true;
    return "Ready when the charge light went out before you unplugged the charger. Leave the console open, and leave the "
           "brightness as it is.";
}

void battery_test(void)
{
    dm_battery shown = { .bars = -2 }; // what the page was drawn for
    const char *how = "";
    bool ready = false;
    wait_release();
    while (!plat_quit_requested())
    {
        const dm_battery b = gauge();
        if (b.raw != shown.raw || b.bars != shown.bars || b.charging != shown.charging)
        {
            const bool first = shown.bars == -2;
            how = next_step(&b, &ready);
            page_draw(&b, how);
            shown = b;
            if (first)
                plat_snapshot("battery");
        }
        top_refresh();
        plat_frame();
        const uint32_t key = (plat_in()->down & K_START) ? K_A : buttons_input(k_buttons, 2);
        if (key == K_B)
            break;
        if (key != K_A)
            continue;
        if (ready)
            run();
        else
            msg_box(k_title, how);
        shown.bars = -2;
    }
    wait_release();
}
