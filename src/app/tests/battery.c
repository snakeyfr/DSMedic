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

#define TITLE "Battery Test"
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

static void draw_gauge(int y, const dm_battery *b)
{
    const int x = 20, w = 70, h = 34;
    ui_round_rect(SCR_BOT, x, y, w, h, C_TEXT);
    ui_round_rect(SCR_BOT, x + 2, y + 2, w - 4, h - 4, C_BG);
    ui_rect(SCR_BOT, x + w, y + 10, 4, 14, C_TEXT);
    uint16_t c = b->bars >= 2 ? C_PASS : C_FAIL;
    for (int i = 0; i < 4; i++)
        ui_rect(SCR_BOT, x + 6 + i * 15, y + 6, 12, h - 12, i < b->bars ? c : C_PANEL2);
    ui_text(SCR_BOT, &font_bold, 106, y + 3, C_TEXT, dm_battery_words(b));
    ui_text(SCR_BOT, &font_small, 106, y + 19, C_DIM, b->charging ? "charger connected" : "charger not connected");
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

static void run_draw(uint32_t s, const dm_battery *b, bool saved, int hold)
{
    top_header();
    char t[40];
    snprintf(t, sizeof(t), "%lu:%02lu:%02lu", (unsigned long)(s / 3600), (unsigned long)(s / 60 % 60),
             (unsigned long)(s % 60));
    ui_text_center(SCR_TOP, &font_big, SCR_W / 2, 90, C_WHITE, t);
    ui_text_center(SCR_TOP, &font_small, SCR_W / 2, 114, C_DIM, "hours, minutes and seconds on the battery");

    ui_clear(SCR_BOT, C_BG);
    bot_title(TITLE, "running");
    draw_gauge(28, b);
    if (!saved)
        draw_wrapped(SCR_BOT, 16, 76, 38, 4, C_FAIL, "The card cannot be written to: this test will have no result.");
    else if (b->charging)
        draw_wrapped(SCR_BOT, 16, 76, 38, 4, C_WARN, "Unplug the charger: with it, the test has no result.");
    else
        draw_wrapped(SCR_BOT, 16, 76, 38, 5, C_DIM,
                     "Leave the console open until it turns off by itself, and leave the brightness as it is. Then "
                     "charge it and start DS Medic again: this page shows the result.");
    bot_button(150, 136, 98, 30, "Hold B: stop", hold > 0);
    if (hold > 0)
        ui_bar(SCR_BOT, 150, 168, 98, 4, hold, C_ACC, C_PANEL2);
    bot_footer("Hold B for 2 seconds to stop the test");
}

static void run(void)
{
    if (A.run.state >= DM_RUN_STOPPED &&
        !ask_yes_no(TITLE, "The new test replaces the last result. Start it?", "Start", "Cancel"))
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
        msg_box(TITLE, "The test keeps a log on the card, but it could not be written.");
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
        int was = hold;
        hold = held_percent(&held_since, (plat_in()->held & K_B) != 0);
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
    run_power();
}

// ---------------------------------------------------------------------------
// the page

static void page_draw(const dm_battery *b, const char *how)
{
    char t[300], hours[32];
    if (A.run.state >= DM_RUN_STOPPED)
    {
        phrase(t, sizeof(t),
               A.run.state == DM_RUN_EMPTY
                   ? "Last test: %lu h %02lu min until the battery was low, %lu h %02lu min until the console was off."
                   : "Last test: %lu h %02lu min until the battery was low, stopped after %lu h %02lu min.",
               (unsigned long)(A.run.low_min / 60), (unsigned long)(A.run.low_min % 60),
               (unsigned long)(A.run.end_min / 60), (unsigned long)(A.run.end_min % 60));
        if (A.run.new_to)
        {
            dm_run_new_hours(&A.run, hours, sizeof(hours));
            phrase_add(t, sizeof(t), A.run.any_level ? "\nA new battery: %s, depending on the brightness, says Nintendo."
                                                     : "\nA new battery: %s at this brightness, says Nintendo.",
                       hours);
        }
    }
    else
        phrase(t, sizeof(t),
               "A console cannot tell how worn its battery is. This test runs it from full until it turns off, which "
               "takes hours, and puts the time next to Nintendo's for a new battery.");
    top_describe(TITLE, t, -1);

    ui_clear(SCR_BOT, C_BG);
    bot_title(TITLE, "");
    draw_gauge(28, b);
    draw_wrapped(SCR_BOT, 16, 76, 38, 5, C_TEXT, how);
    bot_button(20, 136, 104, 30, "A: start", false);
    bot_button(132, 136, 104, 30, "B: back", false);
}

void battery_test(void)
{
    bool shot = false;
    wait_release();
    while (!plat_quit_requested())
    {
        dm_battery b = gauge();
        bool ready = !b.charging && b.bars == 4;
        const char *how =
            !plat_root()[0] ? "This test keeps a log on the card, but there is no card it can write to."
            : ready         ? "Ready when the charge light went out before you unplugged the charger. Leave the console "
                              "open, and leave the brightness as it is."
            : b.charging    ? "Let it charge until the charge light goes out. Then unplug the charger and start."
                            : "First charge the console until the charge light goes out. Then unplug the charger and "
                              "start.";
        page_draw(&b, how);
        if (!shot)
            plat_snapshot("battery");
        shot = true;
        for (int f = 0; f < 30; f++)
        {
            plat_frame();
            const plat_input *in = plat_in();
            if ((in->down & K_B) || hit(132, 136, 104, 30))
            {
                wait_release();
                return;
            }
            if (!(in->down & (K_A | K_START)) && !hit(20, 136, 104, 30))
                continue;
            if (ready && plat_root()[0])
            {
                run();
                shot = false;
            }
            else
                msg_box(TITLE, how);
            break;
        }
    }
}
