// DS Medic - tests for the interactive hardware test evaluators: buttons and
// lid sensor (presses, double contacts, stuck keys, opposite sides of the
// D-pad), microphone and cameras.
// SPDX-License-Identifier: MIT
#include <stdlib.h>

#include "iotests.h"
#include "tt.h"

#define BIT(b) (1u << (b))
#define MS 1000u

static void report_of(const dm_btn_test *t, bool pressed_missing, bool lid_tested, dm_section *s)
{
    sec_init(s, "input", "Buttons & Hinge");
    dm_btn_report(t, pressed_missing, lid_tested, s);
    sec_finish(s);
}

// press button 'b' at t0 for 'hold' us
static void tap_btn(dm_btn_test *t, int b, uint32_t t0, uint32_t hold)
{
    dm_btn_feed(t, t->state | BIT(b), 0x3FFF, t0);
    dm_btn_feed(t, t->state & ~BIT(b), 0x3FFF, t0 + hold);
}

static void test_buttons_clean(void)
{
    dm_btn_test t;
    dm_btn_init(&t, 0, 1);
    // every button once, 120 ms each, 300 ms apart
    for (int i = 0; i < DM_BTN_COUNT; i++)
        tap_btn(&t, i, 100 * MS + (uint32_t)i * 300 * MS, 120 * MS);
    // A again much later: a second, genuine press
    tap_btn(&t, DM_BTN_A, 9000 * MS, 80 * MS);
    CHECK_EQ(dm_btn_tested(&t), DM_BTN_COUNT);
    CHECK_EQ(t.b[DM_BTN_A].presses, 2);
    CHECK_EQ(t.b[DM_BTN_A].chatter, 0);
    CHECK_EQ(t.b[DM_BTN_B].presses, 1);
    CHECK_EQ(t.b[DM_BTN_B].longest_hold_ms, 120);
    CHECK_EQ(t.opposite_lr, 0);
    CHECK_EQ(t.opposite_ud, 0);
    dm_section s;
    report_of(&t, false, false, &s);
    CHECK_EQ(tt_find(&s, "B: 1 press"), ST_PASS);
    CHECK_EQ(tt_find(&s, "A: 2 presses"), ST_PASS);
    CHECK_EQ(tt_find(&s, "Opposite sides were never on together"), ST_PASS);
    CHECK_EQ(tt_find(&s, "Lid sensor not tested"), ST_SKIP);
    CHECK_EQ(s.n_warn + s.n_fail, 0);
    CHECK_EQ(s.status, ST_PASS);
    sec_free(&s);
}

static void test_buttons_bounce(void)
{
    dm_btn_test t;
    dm_btn_init(&t, 0, 1);
    // A: press, release, on again 10 ms later: longer than a switch may bounce, faster than a finger
    dm_btn_feed(&t, BIT(DM_BTN_A), 0x3FF, 100 * MS);
    dm_btn_feed(&t, 0, 0x3FF, 150 * MS);
    dm_btn_feed(&t, BIT(DM_BTN_A), 0x3FF, 160 * MS);
    dm_btn_feed(&t, 0, 0x3FF, 250 * MS);
    CHECK_EQ(t.b[DM_BTN_A].presses, 1);
    CHECK_EQ(t.b[DM_BTN_A].chatter, 1);
    // B: 9.9 ms is within what the data sheets of new switches allow
    dm_btn_feed(&t, BIT(DM_BTN_B), 0x3FF, 400 * MS);
    dm_btn_feed(&t, 0, 0x3FF, 480 * MS);
    dm_btn_feed(&t, BIT(DM_BTN_B), 0x3FF, 489 * MS + 900);
    dm_btn_feed(&t, 0, 0x3FF, 560 * MS);
    CHECK_EQ(t.b[DM_BTN_B].presses, 1);
    CHECK_EQ(t.b[DM_BTN_B].chatter, 0);
    // R: exactly at the 25 ms limit counts as a new press
    dm_btn_feed(&t, BIT(DM_BTN_R), 0x3FF, 700 * MS);
    dm_btn_feed(&t, 0, 0x3FF, 760 * MS);
    dm_btn_feed(&t, BIT(DM_BTN_R), 0x3FF, 760 * MS + DM_CHATTER_US);
    dm_btn_feed(&t, 0, 0x3FF, 900 * MS);
    CHECK_EQ(t.b[DM_BTN_R].presses, 2);
    CHECK_EQ(t.b[DM_BTN_R].chatter, 0);
    // L: a second contact on every press
    uint32_t now = 1000 * MS;
    for (int i = 0; i < 4; i++)
    {
        dm_btn_feed(&t, BIT(DM_BTN_L), 0x3FF, now);
        dm_btn_feed(&t, 0, 0x3FF, now + 40 * MS);
        dm_btn_feed(&t, BIT(DM_BTN_L), 0x3FF, now + 55 * MS);
        dm_btn_feed(&t, 0, 0x3FF, now + 90 * MS);
        now += 400 * MS;
    }
    CHECK_EQ(t.b[DM_BTN_L].presses, 4);
    CHECK_EQ(t.b[DM_BTN_L].chatter, 4);

    dm_section s;
    report_of(&t, false, false, &s);
    CHECK_EQ(tt_find(&s, "A: 1 press, 1 double contact"), ST_WARN);
    CHECK_EQ(tt_find(&s, "B: 1 press"), ST_PASS);
    CHECK_EQ(tt_find(&s, "L: 4 presses, 4 double contacts"), ST_WARN);
    CHECK_EQ(tt_find(&s, "Not pressed during the test"), ST_NONE);
    CHECK(tt_find(&s, "Double contact: the button went off and on again within 25 ms") >= 0);
    CHECK_EQ(s.status, ST_WARN);
    CHECK_EQ(s.n_warn, 2);
    sec_free(&s);
}

static void test_buttons_partial_samples(void)
{
    // Fast ARM9 samples only see bits 0-9: they must not touch X/Y/lid.
    dm_btn_test t;
    dm_btn_init(&t, 0, 1);
    dm_btn_feed(&t, BIT(DM_BTN_X), 0x3FFF, 10 * MS); // X down (frame sample)
    dm_btn_feed(&t, 0, 0x3FF, 11 * MS);              // fast sample: X invisible
    CHECK(t.b[DM_BTN_X].down);
    CHECK_EQ(t.b[DM_BTN_X].presses, 1);
    dm_btn_feed(&t, 0, 0x3FFF, 200 * MS);
    CHECK(!t.b[DM_BTN_X].down);
    CHECK(t.b[DM_BTN_X].released);
    CHECK_EQ(t.samples, 3);
}

static void test_buttons_dpad_and_lid(void)
{
    dm_btn_test t;
    dm_btn_init(&t, 0, 1);
    // left+right together for several samples: one onset
    dm_btn_feed(&t, BIT(DM_BTN_LEFT), 0x3FFF, 100 * MS);
    dm_btn_feed(&t, BIT(DM_BTN_LEFT) | BIT(DM_BTN_RIGHT), 0x3FFF, 110 * MS);
    dm_btn_feed(&t, BIT(DM_BTN_LEFT) | BIT(DM_BTN_RIGHT), 0x3FFF, 120 * MS);
    dm_btn_feed(&t, 0, 0x3FFF, 200 * MS);
    CHECK_EQ(t.opposite_lr, 1);
    CHECK_EQ(t.opposite_ud, 0);
    // lid closed and opened twice
    for (int i = 0; i < 2; i++)
    {
        dm_btn_feed(&t, BIT(DM_BTN_LID_BIT), 0x3FFF, (300 + i * 200) * MS);
        dm_btn_feed(&t, 0, 0x3FFF, (400 + i * 200) * MS);
    }
    CHECK_EQ(t.lid_closes, 2);
    dm_section s;
    report_of(&t, false, true, &s);
    CHECK_EQ(tt_find(&s, "Opposite sides were on together (1 left+right, 0 up+down)"), ST_WARN);
    CHECK_EQ(tt_find(&s, "Lid close detected and released (2 times)"), ST_PASS);
    sec_free(&s);

    // lid closed and never opened again
    dm_btn_init(&t, 0, 1);
    dm_btn_feed(&t, BIT(DM_BTN_LID_BIT), 0x3FFF, 100 * MS);
    report_of(&t, false, true, &s);
    CHECK_EQ(tt_find(&s, "The lid sensor still reads closed"), ST_WARN);
    sec_free(&s);

    // the user closed the lid but nothing registered
    dm_btn_init(&t, 0, 1);
    tap_btn(&t, DM_BTN_A, 100 * MS, 100 * MS);
    report_of(&t, false, true, &s);
    CHECK_EQ(tt_find(&s, "Closing the lid was not detected"), ST_FAIL);
    sec_free(&s);

    // lid closed when the test began
    dm_btn_init(&t, BIT(DM_BTN_LID_BIT), 1);
    CHECK(t.lid_closed_at_start);
    dm_btn_feed(&t, 0, 0x3FFF, 100 * MS);
    CHECK_EQ(t.lid_closes, 1);
    report_of(&t, false, true, &s);
    CHECK(tt_find(&s, "The lid read as closed when the test started") >= 0);
    sec_free(&s);
}

static void test_buttons_stuck_and_missing(void)
{
    dm_btn_test t;
    // START held from the beginning and never released for 16 s
    dm_btn_init(&t, BIT(DM_BTN_START), 1);
    CHECK(t.b[DM_BTN_START].held_at_start);
    tap_btn(&t, DM_BTN_A, 100 * MS, 100 * MS);
    dm_btn_feed(&t, BIT(DM_BTN_START), 0x3FFF, 16000 * MS);
    dm_section s;
    report_of(&t, false, false, &s);
    CHECK_EQ(tt_find(&s, "START: on for 15 s and never let go"), ST_FAIL);
    CHECK_EQ(tt_find(&s, "not tested"), ST_SKIP);
    CHECK(tt_find(&s, "Not pressed during the test: B") >= 0);
    CHECK_EQ(s.status, ST_FAIL);
    sec_free(&s);

    // the user says the missing buttons were pressed: they are dead
    dm_btn_init(&t, 0, 1);
    for (int i = 0; i < DM_BTN_COUNT; i++)
        if (i != DM_BTN_Y)
            tap_btn(&t, i, 100 * MS + (uint32_t)i * 300 * MS, 100 * MS);
    report_of(&t, true, false, &s);
    CHECK_EQ(tt_find(&s, "no response when pressed"), ST_FAIL);
    CHECK_EQ(s.n_fail, 1);
    CHECK(tt_find(&s, "its rubber pad or the board may need a repair") >= 0);
    CHECK_STR(dm_btn_name(DM_BTN_Y), "Y");
    CHECK_STR(dm_btn_name(DM_BTN_COUNT), "?");
    sec_free(&s);
}

static void test_mic(void)
{
    CHECK_EQ(dm_db20_10(10, 1), 200);
    CHECK_EQ(dm_db20_10(100, 1), 400);
    CHECK_EQ(dm_db20_10(2, 1), 60);
    CHECK_EQ(dm_db20_10(1, 2), -60);
    CHECK_EQ(dm_db20_10(1000, 1000), 0);
    CHECK_EQ(dm_db20_10(0, 0), 0);
    CHECK_EQ(dm_db20_10(32767, 3), 808); // 80.8 dB

    dm_section s;
    dm_mic_result m = { .started = true, .quiet_rms = 60, .quiet_peak = 280, .loud_rms = 6000, .loud_peak = 24000 };
    sec_init(&s, "audio", "Audio");
    dm_mic_report(&m, &s);
    sec_finish(&s);
    CHECK_EQ(tt_find(&s, "The microphone responds to sound"), ST_PASS);
    CHECK(tt_find(&s, "+40.0 dB above the quiet level") >= 0);
    CHECK_EQ(s.n_warn + s.n_fail, 0);
    sec_free(&s);

    // dead microphone: only electrical noise
    dm_mic_result dead = { .started = true, .quiet_rms = 6, .quiet_peak = 52, .loud_rms = 9, .loud_peak = 52 };
    sec_init(&s, "audio", "Audio");
    dm_mic_report(&dead, &s);
    sec_finish(&s);
    CHECK_EQ(tt_find(&s, "The microphone hardly responded to sound (+3.5 dB)"), ST_WARN);
    sec_free(&s);

    // twice as loud as the quiet before it: enough
    dm_mic_result twice = { .started = true, .quiet_rms = 900, .quiet_peak = 4000, .loud_rms = 1800, .loud_peak = 6000 };
    sec_init(&s, "audio", "Audio");
    dm_mic_report(&twice, &s);
    sec_finish(&s);
    CHECK_EQ(tt_find(&s, "The microphone responds to sound"), ST_PASS);
    sec_free(&s);

    // a little quieter than the background: the sign must stay ("-0.4", not "0.4")
    dm_mic_result less = { .started = true, .quiet_rms = 1000, .quiet_peak = 4000, .loud_rms = 955, .loud_peak = 4000 };
    CHECK_EQ(dm_db20_10(955, 1000), -4);
    sec_init(&s, "audio", "Audio");
    dm_mic_report(&less, &s);
    sec_finish(&s);
    CHECK(tt_find(&s, "-0.4 dB above the quiet level") >= 0);
    CHECK_EQ(tt_find(&s, "The microphone hardly responded to sound (-0.4 dB)"), ST_WARN);
    sec_free(&s);

    // numbers with one decimal
    static const struct
    {
        int32_t v;
        bool plus;
        const char *want;
    } tenths[] = {
        { 0, false, "0.0" },     { 0, true, "+0.0" },    { 5, false, "0.5" },   { 3, true, "+0.3" },
        { -5, false, "-0.5" },   { -5, true, "-0.5" },   { -15, false, "-1.5" }, { 123, false, "12.3" },
        { -400, true, "-40.0" }, { 400, true, "+40.0" }, { INT32_MIN, false, "-214748364.8" },
    };
    for (size_t i = 0; i < DM_ARRAY_LEN(tenths); i++)
    {
        char t[24];
        dm_fmt_tenths(t, sizeof(t), tenths[i].v, tenths[i].plus);
        CHECK_STR(t, tenths[i].want);
    }

    dm_mic_result off = { 0 };
    sec_init(&s, "audio", "Audio");
    dm_mic_report(&off, &s);
    sec_finish(&s);
    CHECK_EQ(tt_find(&s, "Microphone capture could not start"), ST_FAIL);
    sec_free(&s);
}

static void test_camera(void)
{
    enum { W = 64, H = 48 };
    static uint16_t px[W * H];
    dm_cam_result r;

    // all black
    memset(px, 0, sizeof(px));
    memset(&r, 0, sizeof(r));
    dm_cam_frame_stats(px, W, H, &r);
    CHECK_EQ(r.mean_luma, 0);
    CHECK_EQ(r.sd_luma, 0);
    CHECK_EQ(r.max_luma, 0);

    // all white
    for (int i = 0; i < W * H; i++)
        px[i] = 0x7FFF;
    dm_cam_frame_stats(px, W, H, &r);
    CHECK(r.mean_luma >= 253 && r.mean_luma <= 255);
    CHECK_EQ(r.sd_luma, 0);
    CHECK_EQ(r.min_luma, r.max_luma);

    // a grey ramp, black at its left side
    for (int y = 0; y < H; y++)
        for (int x = 0; x < W; x++)
        {
            int v = x * 31 / W;
            px[y * W + x] = (uint16_t)(v | v << 5 | v << 10);
        }
    dm_cam_frame_stats(px, W, H, &r);
    CHECK(r.sd_luma > 20);
    CHECK_EQ(r.min_luma, 0);

    dm_section s;
    dm_cam_result good = { .tested = true, .present = true, .frames = 90, .ms = 6000, .mean_luma = 110,
                           .sd_luma = 40, .min_luma = 5, .max_luma = 250, .user_ok = 1 };
    dm_cam_result black = { .tested = true, .present = true, .frames = 90, .ms = 6000, .user_ok = -1 };
    sec_init(&s, "camera", "Cameras");
    dm_cam_report(&good, &black, &s);
    sec_finish(&s);
    CHECK(tt_find(&s, "15.0 fps (90 pictures)") >= 0);
    CHECK_EQ(tt_find(&s, "You said the picture looks right"), ST_PASS);
    CHECK_EQ(tt_find(&s, "The picture is completely black"), ST_WARN);
    CHECK_EQ(s.status, ST_WARN);
    sec_free(&s);

    dm_cam_result none = { .tested = true, .present = true, .frames = 0 };
    dm_cam_result absent = { .tested = true, .present = false };
    sec_init(&s, "camera", "Cameras");
    dm_cam_report(&none, &absent, &s);
    sec_finish(&s);
    CHECK_EQ(tt_find(&s, "No picture received from the Inner camera"), ST_FAIL);
    CHECK_EQ(tt_find(&s, "Outer camera did not respond"), ST_FAIL);
    CHECK_EQ(s.n_fail, 2);
    sec_free(&s);

    dm_cam_result grey = good;
    grey.min_luma = grey.max_luma = 90;
    grey.user_ok = 0;
    dm_cam_result untested = { 0 };
    sec_init(&s, "camera", "Cameras");
    dm_cam_report(&grey, &untested, &s);
    sec_finish(&s);
    CHECK_EQ(tt_find(&s, "The picture is all one colour"), ST_WARN);
    CHECK_EQ(tt_find(&s, "You said the picture looks wrong"), ST_FAIL);
    CHECK_EQ(tt_find(&s, "Not tested"), ST_SKIP);
    sec_free(&s);
}

const tt_case iotest_tests[] = {
    TT_CASE(test_buttons_clean),          TT_CASE(test_buttons_bounce),
    TT_CASE(test_buttons_partial_samples), TT_CASE(test_buttons_dpad_and_lid),
    TT_CASE(test_buttons_stuck_and_missing), TT_CASE(test_mic),
    TT_CASE(test_camera),                 { NULL, NULL },
};
