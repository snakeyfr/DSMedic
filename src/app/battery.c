// DS Medic - battery runtime test (battery health estimate), power LED test
// and the Battery & Power menu.
// SPDX-License-Identifier: MIT
#include "app.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

static void log_path(char *out, size_t len)
{
    snprintf(out, len, "%sDSMedic/battery_log.csv", plat_root());
}

void battery_load_log(void)
{
    A.blog_loaded = true;
    memset(&A.bh, 0, sizeof(A.bh));
    if (!plat_root()[0])
        return;
    char path[DM_PATH_MAX];
    log_path(path, sizeof(path));
    FILE *f = fopen(path, "rb");
    if (!f)
        return;
    const size_t max = 48 * 1024;
    char *buf = malloc(max + 1);
    if (!buf)
    {
        fclose(f);
        return;
    }
    size_t n = fread(buf, 1, max, f);
    fclose(f);
    buf[n] = '\0';
    if (!A.blog)
        A.blog = malloc(sizeof(dm_battlog));
    if (A.blog && dm_battlog_parse(buf, A.blog))
        dm_battlog_analyze(A.blog, &A.bh);
    free(buf);
}

// ---------------------------------------------------------------------------
// runtime test

#define CHART_N 200

static void draw_battery_icon(int scr, int x, int y, const dm_battery *b)
{
    ui_frame(scr, x, y, 40, 18, C_TEXT);
    ui_rect(scr, x + 40, y + 5, 3, 8, C_TEXT);
    int bars = b->bars;
    uint16_t c = bars >= 3 ? C_PASS : (bars == 2 ? C_WARN : C_FAIL);
    for (int i = 0; i < 4; i++)
        ui_rect(scr, x + 3 + i * 9, y + 3, 7, 12, i < bars ? c : C_PANEL2);
    if (b->charging)
        ui_text(scr, &font_bold, x + 48, y + 2, C_WARN, "+");
}

static void runtime_draw(uint32_t secs, const dm_battery *b, const uint8_t *chart, int nchart, int samples,
                         uint32_t nominal, uint32_t next_in, int hold)
{
    top_header();
    char t[32];
    snprintf(t, sizeof(t), "%lu:%02lu:%02lu", (unsigned long)(secs / 3600), (unsigned long)(secs / 60 % 60),
             (unsigned long)(secs % 60));
    ui_text_center(SCR_TOP, &font_big, SCR_W / 2, 60, C_WHITE, t);
    ui_text_center(SCR_TOP, &font_small, SCR_W / 2, 84, C_DIM, "running on battery");
    // level chart
    ui_round_rect(SCR_TOP, 12, 98, 232, 76, C_PANEL);
    for (int l = 0; l <= 15; l += 5)
        ui_hline(SCR_TOP, 16, 168 - l * 4, 224, C_PANEL2);
    for (int i = 1; i < nchart; i++)
    {
        int x0 = 16 + (i - 1) * 224 / CHART_N, x1 = 16 + i * 224 / CHART_N;
        ui_line(SCR_TOP, x0, 168 - chart[i - 1] * 4, x1, 168 - chart[i] * 4, C_PINK);
    }
    char e[64];
    snprintf(e, sizeof(e), "A new battery lasts about %lu h %02lu min here", (unsigned long)(nominal / 60),
             (unsigned long)(nominal % 60));
    ui_text_center(SCR_TOP, &font_small, SCR_W / 2, 178, C_DIM, e);

    ui_clear(SCR_BOT, C_BG);
    bot_title("Battery Runtime Test", "running");
    draw_battery_icon(SCR_BOT, 16, 26, b);
    ui_textf(SCR_BOT, &font_small, 80, 26, C_TEXT, "Level code %X (%d%% approx.)", b->level, b->percent_approx);
    ui_textf(SCR_BOT, &font_small, 80, 37, b->charging ? C_WARN : C_DIM, "%s",
             b->charging ? "Charger connected!" : "Charger not connected");
    ui_textf(SCR_BOT, &font_small, 16, 56, C_TEXT, "Samples saved: %d (next in %lu s)", samples, (unsigned long)next_in);
    ui_text(SCR_BOT, &font_small, 16, 72, C_DIM, "Leave the console open and running until");
    ui_text(SCR_BOT, &font_small, 16, 83, C_DIM, "it turns off by itself, then start");
    ui_text(SCR_BOT, &font_small, 16, 94, C_DIM, "DS Medic again to see the result.");
    if (b->charging)
        ui_text(SCR_BOT, &font_small, 16, 112, C_WARN, "Unplug the charger: time on the charger does not count.");
    else if (b->bars <= 1 && !b->ds_style)
        ui_text(SCR_BOT, &font_small, 16, 112, C_WARN, "Battery low: almost done.");
    bot_button(150, 136, 98, 30, "Hold B: stop", hold > 0);
    if (hold > 0)
        ui_bar(SCR_BOT, 150, 168, 98, 4, hold * 100 / 120, C_PINK, C_PANEL2);
    bot_footer("Hold B for 2 seconds to stop the test");
}

static bool append_line(const char *path, const char *line)
{
    FILE *f = fopen(path, "ab");
    if (!f)
        return false;
    bool ok = fputs(line, f) >= 0;
    if (fclose(f) != 0)
        ok = false;
    return ok;
}

void battery_runtime_test(void)
{
    if (!plat_root()[0])
    {
        msg_box("Battery Runtime Test", "This test saves its progress on the card, but no writable storage was found.");
        return;
    }
    dm_battery b;
    dm_battery_decode(plat_battery_raw(), A.hw.dsi_mode, &b);
    int bl = plat_backlight_get();
    if (bl < 1)
        bl = A.hw.dsi_mode ? 3 : 5;
    uint32_t nominal = dm_nominal_runtime_min(A.con.short_name, bl, A.hw.dsi_mode);
    char msg[420];
    snprintf(msg, sizeof(msg),
             "Measures how long a full battery lasts and compares it with a new one (about %lu h %02lu min at "
             "this brightness).\n\n1. Charge fully, then unplug.\n2. Start, keep the lid open.\n3. When the "
             "console turns off, start DS Medic again: the health estimate appears in Battery & Power.",
             (unsigned long)(nominal / 60), (unsigned long)(nominal % 60));
    if (!ask_yes_no("Battery Runtime Test", msg, "Continue", "Cancel"))
        return;
    dm_battery_decode(plat_battery_raw(), A.hw.dsi_mode, &b);
    if (b.charging)
    {
        if (!ask_yes_no("Battery Runtime Test", "The charger is connected. Unplug it now, then choose Start.", "Start",
                        "Cancel"))
            return;
        dm_battery_decode(plat_battery_raw(), A.hw.dsi_mode, &b);
    }
    bool full = b.ds_style ? b.level >= 8 : b.level >= 0xF;
    if (!full && !ask_yes_no("Battery Runtime Test",
                             "The battery is not full. The health estimate needs a test that starts on a full "
                             "battery.\n\nStart anyway (partial result)?",
                             "Start anyway", "Cancel"))
        return;
    char path[DM_PATH_MAX], dir[DM_PATH_MAX], line[96];
    snprintf(dir, sizeof(dir), "%sDSMedic", plat_root());
    mkdir(dir, 0777);
    log_path(path, sizeof(path));
    if (A.bh.have_result && !ask_yes_no("Battery Runtime Test",
                                        "The previous runtime result will be replaced by this test. Continue?",
                                        "Replace", "Cancel"))
        return;
    FILE *f = fopen(path, "wb");
    if (!f)
    {
        msg_box("Battery Runtime Test", "Could not create the log file on the card.");
        return;
    }
    dm_battlog_format_header(line, sizeof(line), A.con.short_name, bl, A.hw.dsi_mode);
    bool ok = fputs(line, f) >= 0;
    dm_battlog_format_sample(line, sizeof(line), 0, b.raw, b.charging);
    ok = ok && fputs(line, f) >= 0;
    if (fclose(f) != 0 || !ok)
    {
        msg_box("Battery Runtime Test", "Could not write the log file on the card.");
        return;
    }
    // A sample every minute (90 s for the long-running DS Lite at low
    // brightness, so the log never exceeds what the analysis keeps).
    uint32_t interval = nominal > 900 ? 90 : 60;
    plat_sleep_allowed(false);
    wait_release();
    uint64_t t0 = dm_time_us();
    uint32_t last_sample = 0, last_draw = 0xFFFFFFFFu;
    int samples = 1, hold = 0;
    static uint8_t chart[CHART_N];
    int nchart = 0;
    chart[nchart++] = b.level;
    bool write_error = false;
    for (;;)
    {
        plat_frame();
        uint32_t secs = (uint32_t)((dm_time_us() - t0) / 1000000);
        if (plat_in()->held & K_B)
            hold++;
        else
            hold = 0;
        if (hold >= 120 || plat_quit_requested())
            break;
        if (secs - last_sample >= interval)
        {
            last_sample = secs - (secs % interval);
            dm_battery_decode(plat_battery_raw(), A.hw.dsi_mode, &b);
            dm_battlog_format_sample(line, sizeof(line), secs, b.raw, b.charging);
            if (append_line(path, line))
                samples++;
            else
                write_error = true;
            if (nchart < CHART_N)
                chart[nchart++] = b.level;
            else
            {
                memmove(chart, chart + 1, CHART_N - 1);
                chart[CHART_N - 1] = b.level;
            }
        }
        if (secs != last_draw || (hold && hold % 6 == 0))
        {
            last_draw = secs;
            if (secs % 10 == 0)
                dm_battery_decode(plat_battery_raw(), A.hw.dsi_mode, &b);
            runtime_draw(secs, &b, chart, nchart, samples, nominal, interval - (secs - last_sample), hold);
            if (secs == 0)
                plat_snapshot("runtime");
            if (write_error)
                ui_text(SCR_BOT, &font_small, 16, 124, C_FAIL, "Card write error!");
        }
    }
    append_line(path, "# end\n");
    plat_sleep_allowed(true);
    wait_release();
    battery_load_log();
    if (A.bh.have_result)
    {
        char r[200];
        snprintf(r, sizeof(r), "Runtime %lu h %02lu min (%s).\nEstimated battery health: %d%%.",
                 (unsigned long)(A.bh.runtime_min / 60), (unsigned long)(A.bh.runtime_min % 60), A.bh.basis,
                 A.bh.health_pct);
        msg_box("Battery Runtime Test", r);
    }
    else
        msg_box("Battery Runtime Test",
                "Test stopped. There is not enough data for a health estimate yet: the full result needs the "
                "battery to run from full until the low-battery warning or until the console turns off.");
}

// ---------------------------------------------------------------------------
// power LED

static void led_test(void)
{
    if (!ask_yes_no("Power LED test",
                    "The power LED will blink fast, then slowly, then light steadily again. Watch the LED.", "Start",
                    "Cancel"))
        return;
    top_header();
    top_identity(58);
    ui_text_center(SCR_TOP, &font_bold, SCR_W / 2, 110, C_PINK_L, "Watch the power LED");
    const struct
    {
        int mode;
        const char *what;
    } steps[3] = { { 2, "Blinking fast..." }, { 1, "Blinking slowly..." }, { 0, "Steady on" } };
    for (int i = 0; i < 3; i++)
    {
        ui_clear(SCR_BOT, C_BG);
        bot_title("Power LED test", "");
        ui_text_center(SCR_BOT, &font_bold, SCR_W / 2, 90, C_TEXT, steps[i].what);
        plat_snapshot("led");
        plat_led(steps[i].mode);
        for (int f = 0; f < 180; f++)
            plat_frame();
    }
    plat_led(0);
    A.led_result = ask_yes_no("Power LED test", "Did the LED blink fast, then slowly, then stay on?", "Yes", "No") ? 1 : 2;
}

// ---------------------------------------------------------------------------
// menu

static void rerun_power(int idx)
{
    (void)idx;
    run_power();
}

void power_menu(void)
{
    static int sel = 0;
    for (;;)
    {
        char res[96];
        if (A.bh.have_result)
            snprintf(res, sizeof(res), "Last result: %lu h %02lu min, health about %d%%.",
                     (unsigned long)(A.bh.runtime_min / 60), (unsigned long)(A.bh.runtime_min % 60), A.bh.health_pct);
        else
            snprintf(res, sizeof(res), "No completed runtime test yet.");
        char desc[200];
        snprintf(desc, sizeof(desc),
                 "Runs the battery from full until the console turns off (several hours) and compares the "
                 "runtime with a new battery. %s",
                 res);
        menu_item items[] = {
            { "Check battery & power", "Battery level, charger, power management chip and temperature.", SEC_POWER,
              false, NULL },
            { "Battery runtime test", desc, -1, false, NULL },
            { "Power LED test", "Blinks the power LED so you can check it works.", -1, false, NULL },
        };
        int c = menu_pick("Battery & Power", items, (int)DM_ARRAY_LEN(items), &sel, NULL);
        if (c < 0)
            return;
        if (c == 0)
        {
            run_power();
            view_section(&A.sec[SEC_POWER], rerun_power);
        }
        else if (c == 1)
        {
            battery_runtime_test();
            run_power();
            view_section(&A.sec[SEC_POWER], rerun_power);
        }
        else
        {
            led_test();
            run_power();
            view_section(&A.sec[SEC_POWER], rerun_power);
        }
    }
}
