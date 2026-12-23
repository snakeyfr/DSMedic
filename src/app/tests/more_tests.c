// DS Medic - More Tests: clock accuracy, speakers to microphone, stability
// (burn-in) and the hinge cable. What their results mean is in
// src/core/tests/extratests.c.
// SPDX-License-Identifier: MIT
#include "app.h"
#include "lang.h"

#include <stdlib.h>
#include <string.h>

// The More Tests section holds the latest result of each test.
static void extra_rebuild(void)
{
    dm_section *s = sec_begin(SEC_EXTRA);
    dm_clockacc_report(&A.clockacc, s);
    dm_audioloop_report(&A.aloop, s);
    dm_stability_report(&A.stab, s);
    dm_hinge_report(&A.hinge, s);
    sec_end(s);
}

static void test_screen(const char *title, const char *l1, const char *l2, const char *foot)
{
    top_header();
    top_identity(58);
    ui_text_center(SCR_TOP, &font_bold, SCR_W / 2, 100, C_ACC_L, title);
    ui_text_center(SCR_TOP, &font_small, SCR_W / 2, 120, C_TEXT, l1);
    ui_text_center(SCR_TOP, &font_small, SCR_W / 2, 134, C_DIM, l2);
    ui_clear(SCR_BOT, C_BG);
    bot_title("More Tests", "");
    bot_footer(foot);
    plat_snapshot(title);
}

// ---------------------------------------------------------------------------
// clock accuracy

// Waits for the RTC's seconds to change. 0: *t_edge is when (the middle of
// the two reads around it), 1: the clock did not tick, 2: no valid date.
static int rtc_edge(uint64_t *t_edge, int64_t *unix_after, uint32_t *unc)
{
    dm_rtc_sample a, b;
    dm_datetime d;
    if (!app_rtc_time(&a) || !a.ok || !dm_rtc_to_datetime(&a, &d))
        return 2;
    uint64_t start = a.t_us, prev = a.t_us;
    while (dm_time_us() - start < 1600000)
    {
        if (!app_rtc_time(&b) || !b.ok)
            return 2;
        if (memcmp(a.dt, b.dt, sizeof(a.dt)) != 0)
        {
            if (!dm_rtc_to_datetime(&b, &d))
                return 2;
            *t_edge = prev + (b.t_us - prev) / 2;
            *unc = (uint32_t)(b.t_us - prev);
            *unix_after = d.unix_time;
            return 0;
        }
        prev = b.t_us;
    }
    return 1;
}

static void clock_run(void)
{
    int c = ask_choice3("Clock Accuracy",
                        "Times the real-time clock against the console's main clock, to find out how many seconds "
                        "a day it gains or loses.\n\nKeep DS Medic open while it runs. B stops.",
                        "1 minute", "5 minutes (more exact)", "Cancel");
    if (c < 0)
        return;
    uint64_t want = (c == 0 ? 60u : 300u) * 1000000ull;
    dm_clockacc r;
    memset(&r, 0, sizeof(r));
    work_begin("Clock Accuracy", "Waiting for the clock's next second...");
    uint64_t t0 = 0, t1 = 0;
    int64_t u0 = 0, u1 = 0;
    uint32_t e0 = 0, e1 = 0;
    int rc = rtc_edge(&t0, &u0, &e0);
    bool cancelled = false;
    if (rc == 0)
    {
        for (;;)
        {
            uint64_t el = dm_time_us() - t0;
            if (el + 700000 >= want) // the edge after this comes 0.3 to 1.3 s before the end
                break;
            char b[48];
            phrase(b, sizeof(b), "Timing the clock: %lu s left", (unsigned long)((want - el) / 1000000));
            if (!work_tick((int)(el * 100 / want), b))
            {
                cancelled = true;
                break;
            }
        }
        if (!cancelled)
            rc = rtc_edge(&t1, &u1, &e1);
    }
    work_end();
    if (cancelled)
        return;
    if (rc == 2)
    {
        msg_box("Clock Accuracy",
                "The clock could not be read, or holds an impossible date. Run the Clock (RTC) check, and set the "
                "clock in Repair Mode first.");
        return;
    }
    r.ran = true;
    r.stopped = rc == 1;
    r.rtc_s = u1 - u0;
    r.elapsed_us = t1 - t0;
    r.edge_us = DM_MAX(e0, e1);
    if (r.stopped)
        app_error("clock accuracy: the clock did not tick");
    A.clockacc = r;
    extra_rebuild();
}

// ---------------------------------------------------------------------------
// speakers to microphone

// Plays freq (0 = silence) and averages the microphone level. false = B.
static bool loop_phase(int freq, int pan, const char *title, const char *l1, int *avg)
{
    test_screen(title, l1, "Keep the room quiet.", "B: stop");
    if (freq)
        plat_tone(freq, 110, pan);
    int64_t sum = 0;
    int n = 0;
    for (int f = 0; f < 72; f++)
    {
        plat_frame();
        int pk, rms;
        // the first quarter second is left out: the tone is still starting
        if (plat_mic_level(&pk, &rms) && f >= 15)
        {
            sum += rms;
            n++;
        }
        if (f % 6 == 0)
        {
            ui_rect(SCR_BOT, 20, 80, 216, 14, C_BG);
            ui_bar(SCR_BOT, 20, 80, 216, 14, f * 100 / 71, C_ACC, C_PANEL2);
        }
        if (plat_in()->down & K_B)
        {
            plat_tone(0, 0, 0);
            return false;
        }
    }
    plat_tone(0, 0, 0);
    *avg = n ? (int)(sum / n) : 0;
    return true;
}

static void loop_run(void)
{
    if (!ask_yes_no("Speaker & Mic Auto Test",
                    "Plays short beeps on the left, the right and both speakers, and listens with the microphone. "
                    "No questions to answer.\n\nTurn the volume all the way up, unplug headphones and keep the "
                    "room quiet.",
                    "Start", "Cancel"))
        return;
    dm_audioloop r;
    memset(&r, 0, sizeof(r));
    r.mic_ok = plat_mic_start();
    bool done = true;
    if (r.mic_ok)
    {
        done = loop_phase(0, 64, "Listening to the room", "Measuring the quiet level...", &r.quiet) &&
               loop_phase(1000, 0, "Left speaker", "Beeping on the LEFT speaker...", &r.left) &&
               loop_phase(1000, 127, "Right speaker", "Beeping on the RIGHT speaker...", &r.right) &&
               loop_phase(1000, 64, "Both speakers", "Beeping on BOTH speakers...", &r.both);
        plat_mic_stop();
    }
    if (!done)
        return;
    r.ran = true;
    A.aloop = r;
    extra_rebuild();
}

// ---------------------------------------------------------------------------
// stability (burn-in)

#define STAB_CHUNK_WORDS 16384u // 64 KB
#define STAB_MAX_CHUNKS 32

static int batt_percent(bool *charging)
{
    dm_battery b;
    dm_battery_decode(plat_battery_raw(), A.hw.dsi_mode, &b);
    *charging = b.valid && b.charging;
    return b.valid ? b.percent_approx : -1;
}

// Temperature in tenths of a degree (DS mode only), or INT32_MIN.
static int32_t temp10(void)
{
    dm_arm7_info a7;
    if (A.hw.dsi_mode || !plat_arm7(DM_CMD_TEMP, 0, &a7) || !a7.tsc_ok)
        return INT32_MIN;
    return (int32_t)((int64_t)a7.tsc_temp * 10 / 4096);
}

static void stab_draw(const dm_stability *r, uint32_t left_s, int pct)
{
    ui_rect(SCR_BOT, 0, 40, SCR_W, 120, C_BG);
    char b[64];
    phrase(b, sizeof(b), "%lu:%02lu left", (unsigned long)(left_s / 60), (unsigned long)(left_s % 60));
    ui_text_center(SCR_BOT, &font_bold, SCR_W / 2, 48, C_TEXT, b);
    ui_bar(SCR_BOT, 20, 70, 216, 14, pct, C_ACC, C_PANEL2);
    phrase(b, sizeof(b), "%lu rounds over %lu KB", (unsigned long)r->rounds, (unsigned long)r->kb);
    ui_text_center(SCR_BOT, &font_small, SCR_W / 2, 96, C_DIM, b);
    phrase(b, sizeof(b), "Errors: %lu", (unsigned long)r->errors);
    ui_text_center(SCR_BOT, &font_bold, SCR_W / 2, 116, r->errors ? C_FAIL : C_PASS, b);
}

static void stab_run(void)
{
    int c = ask_choice3("Stability Test",
                        "Keeps the processor and memory busy and checks every result, to find consoles that make "
                        "errors when warm or under load.\n\nIf the console freezes, restarts or switches off during "
                        "the test, it has a hardware fault.",
                        "1 minute", "5 minutes", "Cancel");
    if (c < 0)
        return;
    dm_stability r;
    memset(&r, 0, sizeof(r));
    r.planned = c == 0 ? 60 : 300;
    static const uint32_t k_kb[] = { 2048, 1024, 512, 256, 128 };
    uint32_t *buf = NULL;
    for (size_t i = 0; i < DM_ARRAY_LEN(k_kb) && !buf; i++)
    {
        buf = malloc((size_t)k_kb[i] * 1024);
        if (buf)
            r.kb = k_kb[i];
    }
    if (!buf)
    {
        msg_box("Stability Test", "There is not enough free memory for the test.");
        return;
    }
    uint32_t nch = DM_MIN(r.kb / 64, (uint32_t)STAB_MAX_CHUNKS);
    uint32_t last[STAB_MAX_CHUNKS];
    for (uint32_t i = 0; i < nch; i++)
        last[i] = DM_STAB_NONE;
    bool chg;
    r.batt0 = batt_percent(&chg);
    int32_t temp0 = temp10();
    test_screen("Stability Test", "Running: keep the console open.", "B stops the test.", "B: stop");
    uint64_t want = (uint64_t)r.planned * 1000000, t0 = dm_time_us();
    uint32_t frame = 0;
    for (;;)
    {
        uint64_t el = dm_time_us() - t0;
        if (el >= want)
            break;
        // about 30 ms of work, then one frame for the screen and the keys
        uint64_t f0 = dm_time_us();
        for (int k = 0; k < 6 && dm_time_us() - f0 < 30000; k++)
        {
            uint32_t ch = r.rounds % nch;
            uint32_t bad = dm_stability_chunk(buf + (size_t)ch * STAB_CHUNK_WORDS, STAB_CHUNK_WORDS, last[ch], r.rounds);
            last[ch] = r.rounds;
            if (bad && !r.errors)
                r.first_bad = r.rounds;
            r.errors += bad;
            r.rounds++;
        }
        if (frame++ % 20 == 0)
            stab_draw(&r, (uint32_t)((want - el + 999999) / 1000000), (int)(el * 100 / want));
        top_refresh();
        plat_frame();
        if (plat_in()->down & K_B)
        {
            r.cancelled = true;
            break;
        }
    }
    r.seconds = (uint32_t)((dm_time_us() - t0 + 500000) / 1000000);
    free(buf);
    r.batt1 = batt_percent(&r.charging);
    if (r.batt0 < 0 || r.batt1 < 0)
        r.batt0 = r.batt1 = -1;
    int32_t temp1 = temp10();
    if (temp0 != INT32_MIN && temp1 != INT32_MIN)
    {
        r.temp_ok = true;
        r.temp0 = temp0;
        r.temp1 = temp1;
    }
    r.ran = true;
    if (r.errors)
        app_error("stability: %lu errors", (unsigned long)r.errors);
    A.stab = r;
    extra_rebuild();
}

// ---------------------------------------------------------------------------
// hinge cable

static void hinge_draw(int scr, int phase)
{
    static const uint16_t k_bars[] = { 0x7FFF, 0x03FF, 0x7FE0, 0x03E0, 0x7C1F, 0x001F, 0x7C00, 0x0000 };
    int w = SCR_W / 8;
    for (int i = 0; i < 8; i++)
        ui_rect(scr, i * w, 0, w, 120, k_bars[i] | 0x8000);
    // a moving gradient: flicker and lost colours show against it
    for (int x = 0; x < SCR_W; x++)
    {
        int v = (x * 2 + phase * 4) & 63;
        int g = v < 32 ? v : 63 - v;
        ui_vline(scr, x, 120, 72, (uint16_t)(0x8000 | g | g << 5 | g << 10));
    }
}

static void hinge_run(void)
{
    if (!ask_yes_no("Hinge Cable Test",
                    "Both screens show colour bars. Slowly close the lid to about halfway and open it fully, a few "
                    "times, while you watch both screens.\n\nDo not close it all the way. Press A when done.",
                    "Start", "Cancel"))
        return;
    for (int f = 0; f < 60 * 60; f++)
    {
        if (f % 2 == 0)
        {
            hinge_draw(SCR_TOP, f / 2);
            hinge_draw(SCR_BOT, f / 2);
            ui_round_rect(SCR_BOT, 40, 150, SCR_W - 80, 30, C_PANEL);
            ui_text_center(SCR_BOT, &font_bold, SCR_W / 2, 160, C_TEXT, "Move the lid, then press A");
        }
        if (f == 0)
            plat_snapshot("Hinge Cable Test");
        plat_frame();
        uint32_t d = plat_in()->down;
        if (d & K_A)
            break;
        if (d & K_B)
            return;
    }
    int c = ask_choice3("Hinge Cable Test",
                        "While the lid moved, did either screen flicker, go white or black, show lines or lose "
                        "colours?",
                        "No, both stayed steady", "Yes, a screen flickered", "Not sure (no result)");
    if (c < 0)
        return;
    A.hinge.ran = true;
    A.hinge.answer = c;
    extra_rebuild();
}

// ---------------------------------------------------------------------------
// menu

void more_tests_menu(void)
{
    static int sel = 0;
    for (;;)
    {
        menu_item items[] = {
            { "Clock Accuracy",
              "Times the real-time clock for 1 or 5 minutes and tells you how many seconds a day it gains or "
              "loses.",
              -1, false, NULL },
            { "Speaker & Mic Auto Test",
              "Beeps on each speaker and listens with the microphone: checks both speakers and the mic with no "
              "questions to answer.",
              -1, false, NULL },
            { "Stability Test (burn-in)",
              "Keeps the processor and memory busy for 1 or 5 minutes and checks every result, to catch errors "
              "and crashes under load.",
              -1, false, NULL },
            { "Hinge Cable Test",
              "Colour bars on both screens while you move the lid: finds worn ribbon cables that make the screens "
              "flicker.",
              -1, false, NULL },
            { "Results", "The latest result of each test above, also in the Full Report.", SEC_EXTRA,
              !A.sec[SEC_EXTRA].ran, "Run one of the tests first." },
        };
        int c = menu_pick("More Tests", items, (int)DM_ARRAY_LEN(items), &sel, NULL);
        if (c < 0)
            return;
        uint32_t gen = A.result_gen;
        if (c == 0)
            clock_run();
        else if (c == 1)
            loop_run();
        else if (c == 2)
            stab_run();
        else if (c == 3)
            hinge_run();
        if ((c == 4 || A.result_gen != gen) && A.sec[SEC_EXTRA].ran)
            view_section(&A.sec[SEC_EXTRA], NULL);
    }
}
