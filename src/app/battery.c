// DS Medic - battery runtime test (battery health estimate), power LED test
// and the Battery & Power menu.
// SPDX-License-Identifier: MIT
#include "app.h"
#include "lang.h"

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
        ui_line(SCR_TOP, x0, 168 - chart[i - 1] * 4, x1, 168 - chart[i] * 4, C_ACC);
    }
    char e[64];
    phrase(e, sizeof(e), "A new battery lasts about %lu h %02lu min here", (unsigned long)(nominal / 60),
           (unsigned long)(nominal % 60));
    ui_text_center(SCR_TOP, &font_small, SCR_W / 2, 178, C_DIM, e);

    ui_clear(SCR_BOT, C_BG);
    bot_title("Battery Runtime Test", "running");
    draw_battery_icon(SCR_BOT, 16, 26, b);
    if (b->bars < 0)
        ui_text(SCR_BOT, &font_small, 80, 26, C_TEXT, "Level: not known");
    else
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
        ui_bar(SCR_BOT, 150, 168, 98, 4, hold * 100 / 120, C_ACC, C_PANEL2);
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
    phrase(msg, sizeof(msg),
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
        phrase(r, sizeof(r), "Runtime %lu h %02lu min (%s).\nEstimated battery health: %d%%.",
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

// A DS or DS Lite can blink its power LED, and a DSi can choose the colour,
// but only in DSi mode. A 3DS can do neither.
static bool led_can(void)
{
    return !A.con.dsi_family || (A.hw.dsi_mode && A.con.model == DM_MODEL_DSI);
}

static void led_test(void)
{
    const bool dsi = A.con.dsi_family;
    if (!ask_yes_no("Power LED test",
                    dsi ? "The power LED will turn red, then blue, and then go back to normal. Watch the LED."
                        : "The power LED will blink fast, then slowly, then light steadily again. Watch the LED.",
                    "Start", "Cancel"))
        return;
    top_header();
    top_identity(58);
    ui_text_center(SCR_TOP, &font_bold, SCR_W / 2, 110, C_ACC_L, "Watch the power LED");
    const struct
    {
        int mode;
        const char *what;
    } steps[3] = { { dsi ? 1 : 2, dsi ? "Red..." : "Blinking fast..." },
                   { dsi ? 2 : 1, dsi ? "Blue..." : "Blinking slowly..." },
                   { 0, dsi ? "Back to normal" : "Steady on" } };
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
    A.led_result = ask_yes_no("Power LED test",
                              dsi ? "Did the LED turn red, then blue, and then go back to normal?"
                                  : "Did the LED blink fast, then slowly, then stay on?",
                              "Yes", "No")
                       ? 1
                       : 2;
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
            phrase(res, sizeof(res), "Last result: %lu h %02lu min, health about %d%%.",
                   (unsigned long)(A.bh.runtime_min / 60), (unsigned long)(A.bh.runtime_min % 60), A.bh.health_pct);
        else
            phrase(res, sizeof(res), "No completed runtime test yet.");
        char desc[200];
        phrase(desc, sizeof(desc),
               "Runs the battery from full until the console turns off (several hours) and compares the "
               "runtime with a new battery. %s",
               res);
        menu_item items[] = {
            { "Check battery & power", "Battery level, charger, power management chip and temperature.", SEC_POWER,
              false, NULL },
            { "Battery runtime test", desc, -1, false, NULL },
            { "Battery Health Test", "The guided check with a verdict, as on the start screen.", -1, false,
              NULL },
            { "Power LED test",
              A.con.dsi_family ? "Shows the power LED's colours so you can check that it works."
                               : "Blinks the power LED so you can check that it works.",
              -1, false, NULL },
        };
        int c = menu_pick("Battery & Power", items, (int)DM_ARRAY_LEN(items) - !led_can(), &sel, NULL);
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
        else if (c == 2)
            battery_health_test();
        else
        {
            led_test();
            run_power();
            view_section(&A.sec[SEC_POWER], rerun_power);
        }
    }
}

// ---------------------------------------------------------------------------
// Battery Health Test: a guided check with a verdict

static int bh_bars(bool *charging)
{
    dm_battery b;
    dm_battery_decode(plat_battery_raw(), A.hw.dsi_mode, &b);
    if (charging)
        *charging = b.valid && b.charging;
    return b.valid ? b.bars : -1;
}

static void big_battery(int scr, int cx, int y, int bars, uint16_t c)
{
    int w = 112, h = 48, x = cx - w / 2 - 4;
    ui_round_rect(scr, x, y, w, h, C_TEXT);
    ui_round_rect(scr, x + 3, y + 3, w - 6, h - 6, C_BG);
    ui_rect(scr, x + w, y + 14, 7, 20, C_TEXT);
    for (int i = 0; i < 4; i++)
        ui_rect(scr, x + 8 + i * 25, y + 8, 21, h - 16, i < bars ? c : C_PANEL2);
}

static uint16_t bars_color(int bars)
{
    return bars >= 3 ? C_PASS : (bars == 2 ? C_WARN : C_FAIL);
}

static void bh_draw(const char *step, const char *what, const char *hint, int bars, uint32_t left_s, int pct)
{
    top_header();
    top_identity(58);
    ui_text_center(SCR_TOP, &font_bold, SCR_W / 2, 100, C_ACC_L, "Battery Health Test");
    ui_text_center(SCR_TOP, &font_small, SCR_W / 2, 120, C_TEXT, what);
    ui_text_center(SCR_TOP, &font_small, SCR_W / 2, 134, C_DIM, hint);
    ui_clear(SCR_BOT, C_BG);
    bot_title("Battery Health Test", step);
    big_battery(SCR_BOT, SCR_W / 2, 40, bars < 0 ? 0 : bars, bars_color(bars));
    char b[40];
    if (bars < 0)
        phrase(b, sizeof(b), "On the charger: level not known");
    else if (A.hw.dsi_mode)
        phrase(b, sizeof(b), "Charge: %d/4 bars", bars);
    else
        phrase(b, sizeof(b), "Charge: %s", bars >= 4 ? "HIGH" : "LOW");
    ui_text_center(SCR_BOT, &font_bold, SCR_W / 2, 100, C_TEXT, b);
    ui_bar(SCR_BOT, 20, 122, 216, 12, pct, C_ACC, C_PANEL2);
    phrase(b, sizeof(b), "%lu s left", (unsigned long)left_s);
    ui_text_center(SCR_BOT, &font_small, SCR_W / 2, 140, C_DIM, b);
    bot_footer("B: stop");
}

// One phase: the backlight at bl (0: left as it is), the processor busy
// when load. The lowest and highest bars seen in the last window_s seconds.
static bool bh_phase(const char *step, const char *what, const char *hint, int bl, bool load, int secs, int window_s,
                     int *min_bars, int *max_bars)
{
    if (bl > 0)
        plat_backlight(bl);
    uint32_t *buf = load ? malloc(64 * 1024) : NULL;
    uint32_t last = DM_STAB_NONE, round = 0;
    uint64_t want = (uint64_t)secs * 1000000, t0 = dm_time_us();
    int mn = 99, mx = -1;
    bool shot = false;
    for (uint32_t frame = 0;; frame++)
    {
        uint64_t el = dm_time_us() - t0;
        if (el >= want)
            break;
        if (buf)
        {
            uint64_t f0 = dm_time_us();
            for (int k = 0; k < 4 && dm_time_us() - f0 < 12000; k++)
            {
                dm_stability_chunk(buf, 16384, last, round);
                last = round++;
            }
        }
        if (frame % 30 == 0)
        {
            int b = bh_bars(NULL);
            if (b >= 0 && el + (uint64_t)window_s * 1000000 >= want)
            {
                mn = DM_MIN(mn, b);
                mx = DM_MAX(mx, b);
            }
            bh_draw(step, what, hint, b, (uint32_t)((want - el + 999999) / 1000000), (int)(el * 100 / want));
            if (!shot)
                plat_snapshot(step);
            shot = true;
        }
        plat_frame();
        if (plat_in()->down & K_B)
        {
            free(buf);
            return false;
        }
    }
    free(buf);
    int b = bh_bars(NULL);
    if (b >= 0)
    {
        mn = DM_MIN(mn, b);
        mx = DM_MAX(mx, b);
    }
    *min_bars = mn == 99 ? -1 : mn;
    *max_bars = mx;
    return true;
}

// Waits up to secs for the charger to be (dis)connected. 1 = it was, 0 = it
// was not, -1 = stopped with B.
static int bh_wait_charger(bool want_on, int secs, const char *what)
{
    for (int f = 0; f < secs * 60; f++)
    {
        bool chg;
        int b = bh_bars(&chg);
        if (chg == want_on)
            return 1;
        if (f % 30 == 0)
        {
            bh_draw("4/4", what, want_on ? "The charge light should come on." : "", b, (uint32_t)(secs - f / 60),
                    f * 100 / (secs * 60));
            if (f == 0)
                plat_snapshot(want_on ? "Waiting for the charger" : "Waiting for unplugging");
        }
        plat_frame();
        if (plat_in()->down & K_B)
            return -1;
    }
    return 0;
}

static void bh_verdict_screen(const dm_battest *t)
{
    dm_bverdict v = dm_battery_verdict(t, &A.bh);
    uint16_t c = v == DM_BV_GOOD ? C_PASS : (v == DM_BV_FAIR || v == DM_BV_WORN ? C_WARN : (v == DM_BV_REPLACE ? C_FAIL : C_INFO));
    int bars = v == DM_BV_GOOD ? 4 : v == DM_BV_FAIR ? 3 : v == DM_BV_WORN ? 2 : v == DM_BV_REPLACE ? 1 : 0;
    top_header();
    ui_text_center(SCR_TOP, &font_small, SCR_W / 2, 62, C_DIM, "Battery health");
    big_battery(SCR_TOP, SCR_W / 2, 78, bars, c);
    ui_text_center(SCR_TOP, &font_bold, SCR_W / 2, 136, c, dm_bverdict_name(v));
    if (A.bh.have_result)
    {
        char b[48];
        phrase(b, sizeof(b), "Capacity about %d%% of new", A.bh.health_pct);
        ui_text_center(SCR_TOP, &font_small, SCR_W / 2, 154, C_TEXT, b);
    }
    ui_text_center(SCR_TOP, &font_small, SCR_W / 2, 170, C_DIMMER,
                   A.bh.have_result ? "From the load and runtime tests" : "From the load test");

    char txt[480] = "";
    int sag = dm_battest_sag(t);
    if (t->on_charger)
        phrase_add(txt, sizeof(txt), "The charger stayed in, so the load test could not judge the battery.\n\n");
    else if (v == DM_BV_UNKNOWN || (t->ds_style ? t->rest_bars < 4 : t->rest_bars < 2))
        phrase_add(txt, sizeof(txt),
                   "The battery was too low for the load test. Charge it and run the test again.\n\n");
    else if (sag == 0)
        phrase_add(txt, sizeof(txt), "The charge held steady under load: no sign of a worn battery.\n\n");
    else
        phrase_add(txt, sizeof(txt),
                   "The charge dropped under load and came back at rest: the sign of a worn battery.\n\n");
    if (t->charger == DM_CHG_SEEN)
        phrase_add(txt, sizeof(txt), "The console sees the charger.\n");
    else if (t->charger == DM_CHG_NOT_SEEN)
        phrase_add(txt, sizeof(txt),
                   "The console did NOT see the charger: try another one; the charge port may be worn.\n");
    if (!A.bh.have_result)
        phrase_add(txt, sizeof(txt),
                   "\nFor a measured capacity, run the battery runtime test (Battery & Power).");
    plat_snapshot("battery verdict");
    msg_box("Battery health", txt);
}

void battery_health_test(void)
{
    if (!ask_yes_no("Battery Health Test",
                    "A guided battery check, about 2 minutes:\n\n1. The charge at rest\n2. Under load: full "
                    "backlight, busy processor\n3. After a short rest\n4. Does the console see the charger?\n\nThen "
                    "a verdict on the battery's health.",
                    "Start", "Cancel"))
        return;
    dm_battest t;
    memset(&t, 0, sizeof(t));
    t.rest_bars = t.load_bars = t.after_bars = -1;
    t.ds_style = !A.hw.dsi_mode;
    bool chg;
    bh_bars(&chg);
    if (chg)
    {
        if (ask_yes_no("Battery Health Test",
                       "Unplug the charger first: with it in, the load test cannot see how the battery holds up on "
                       "its own.",
                       "Unplugged", "Keep it in") &&
            bh_wait_charger(false, 10, "Waiting for the charger to be unplugged...") < 0)
            return;
        bh_bars(&chg);
        t.on_charger = chg;
    }
    int orig = plat_backlight_get();
    bool levels = A.hw.dsi_mode || (orig >= 2 && orig <= 5 && A.con.model != DM_MODEL_DS);
    int lo = A.hw.dsi_mode ? 1 : (levels ? 2 : 0), hi = levels ? 5 : 0;
    int mn, mx;
    bool ok = bh_phase("1/4", "Step 1: the charge at rest", "Low backlight, nothing running.", lo, false, 20, 8, &mn,
                       &mx);
    if (ok)
    {
        t.rest_bars = mx;
        ok = bh_phase("2/4", "Step 2: under load", "Full backlight, busy processor.", hi, true, 60, 40, &mn, &mx);
    }
    if (ok)
    {
        t.load_bars = mn;
        t.load_s = 60;
        ok = bh_phase("3/4", "Step 3: after a rest", "Low backlight, nothing running.", lo, false, 20, 8, &mn, &mx);
    }
    if (levels)
        plat_backlight(orig > 0 ? orig : 5);
    if (!ok)
        return;
    t.after_bars = mx;
    bh_bars(&chg);
    if (chg)
        t.charger = DM_CHG_SEEN;
    else if (ask_yes_no("Charger test", "Step 4: plug in the charger now. DS Medic checks that the console sees it.",
                        "Plugged in", "Skip"))
    {
        int w = bh_wait_charger(true, 15, "Step 4: looking for the charger...");
        if (w > 0)
            t.charger = DM_CHG_SEEN;
        else if (w == 0 &&
                 ask_yes_no("Charger test",
                            "The console does not see the charger.\n\nIs it plugged in firmly, with the charger in a "
                            "working socket?",
                            "Yes", "No, skip"))
            t.charger = DM_CHG_NOT_SEEN;
        else
            t.charger = DM_CHG_SKIPPED;
    }
    else
        t.charger = DM_CHG_SKIPPED;
    t.ran = true;
    if (t.charger == DM_CHG_NOT_SEEN)
        app_error("battery test: charger not seen");
    A.btest = t;
    run_power();
    bh_verdict_screen(&t);
    view_section(&A.sec[SEC_POWER], NULL);
}
