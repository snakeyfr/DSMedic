// DS Medic - the Battery Health Test: a guided check at rest, under load and
// with the charger, with a verdict at the end (src/core/tests/battest.c).
// SPDX-License-Identifier: MIT
#include "app.h"
#include "lang.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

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
