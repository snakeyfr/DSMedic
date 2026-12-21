// DS Medic - More Tests: clock accuracy, speakers to microphone, stability,
// hinge cable and macOS junk files.
// SPDX-License-Identifier: MIT
#include "tt.h"

#include "battest.h"
#include "extratests.h"

static dm_section g_s;

static dm_section *fresh(void)
{
    sec_free(&g_s);
    sec_init(&g_s, "extra", "More Tests", 4);
    return &g_s;
}

static dm_clockacc clk(int64_t rtc_s, uint64_t elapsed_us)
{
    dm_clockacc c;
    memset(&c, 0, sizeof(c));
    c.ran = true;
    c.rtc_s = rtc_s;
    c.elapsed_us = elapsed_us;
    c.edge_us = 300;
    return c;
}

static void test_clockacc(void)
{
    dm_clockacc c = clk(60, 60000000);
    CHECK_EQ(dm_clockacc_ppm(&c), 0);
    // the RTC counted 60 s while the CPU timed 59.94 s: about 1001 ppm fast
    c = clk(60, 59940000);
    CHECK_EQ(dm_clockacc_ppm(&c), 1001);
    // 61 RTC seconds in 60.9 s of CPU time: 1642 ppm fast; 59 in 59.1 s: 1692 ppm slow
    c = clk(61, 60900000);
    CHECK_EQ(dm_clockacc_ppm(&c), 1642);
    c = clk(59, 59100000);
    CHECK_EQ(dm_clockacc_ppm(&c), -1692);
    c.ran = false;
    CHECK_EQ(dm_clockacc_ppm(&c), 0);

    CHECK_EQ(dm_ppm_to_day10(1000), 864);  // 86.4 s a day
    CHECK_EQ(dm_ppm_to_day10(-150), -130); // 12.96 s
    CHECK_EQ(dm_ppm_to_day10(0), 0);
    CHECK_EQ(dm_ppm_to_day10(20), 17); // 1.728 s

    // 100 ppm: good; 400 ppm: drifts; 1000 ppm: far off; stopped: fail
    dm_section *s = fresh();
    c = clk(60, 59994000); // +100 ppm
    dm_clockacc_report(&c, s);
    sec_finish(s);
    CHECK_EQ(tt_find(s, "Clock keeps good time"), ST_PASS);
    CHECK(tt_find(s, "gains 8.6 s") >= 0);
    CHECK(tt_find(s, "within this test's precision") < 0);
    // a console whose clock reads took a frame (16.7 ms) each: +156 ppm in a minute is within the
    // test's precision (2 x 16.7 ms in 60 s = 556 ppm) and must not count against the clock
    s = fresh();
    c = clk(60, 59990640);
    c.edge_us = 16700;
    CHECK_EQ(dm_clockacc_ppm(&c), 156);
    dm_clockacc_report(&c, s);
    sec_finish(s);
    CHECK_EQ(tt_find(s, "Clock keeps good time"), ST_PASS);
    CHECK(tt_find(s, "within this test's precision") >= 0);
    CHECK(tt_find(s, "about +/- 606 ppm") >= 0);
    CHECK(s->status == ST_PASS);
    // ... but 901 ppm is still 344 ppm beyond it: drifts
    s = fresh();
    c = clk(60, 59946000);
    c.edge_us = 16700;
    dm_clockacc_report(&c, s);
    sec_finish(s);
    CHECK_EQ(tt_find(s, "Clock gains about 78 s a day"), ST_WARN);
    s = fresh();
    c = clk(300, 300120000); // -400 ppm
    dm_clockacc_report(&c, s);
    sec_finish(s);
    CHECK_EQ(tt_find(s, "Clock loses about 35 s a day"), ST_WARN);
    CHECK(tt_find(s, "loses about 17 min 17 s") >= 0); // 34.56 s x 30 days
    s = fresh();
    c = clk(60, 59940000);
    dm_clockacc_report(&c, s);
    sec_finish(s);
    CHECK_EQ(tt_find(s, "Clock gains 87 s a day: far off"), ST_FAIL); // 86.5 s shown
    s = fresh();
    memset(&c, 0, sizeof(c));
    c.ran = true;
    c.stopped = true;
    dm_clockacc_report(&c, s);
    sec_finish(s);
    CHECK_EQ(tt_find(s, "The clock stopped"), ST_FAIL);
    CHECK(s->status == ST_FAIL);
    // not run: nothing reported
    s = fresh();
    c.ran = false;
    dm_clockacc_report(&c, s);
    CHECK_EQ(s->nlines, 0);
    sec_free(&g_s);
}

static dm_audioloop loop(int q, int l, int r, int b)
{
    dm_audioloop a;
    memset(&a, 0, sizeof(a));
    a.ran = true;
    a.mic_ok = true;
    a.quiet = q;
    a.left = l;
    a.right = r;
    a.both = b;
    return a;
}

static void test_audioloop(void)
{
    CHECK(dm_audioloop_heard(60, 960));
    CHECK(!dm_audioloop_heard(60, 110));  // not 100 above quiet
    CHECK(!dm_audioloop_heard(500, 900)); // not twice the quiet level
    CHECK(dm_audioloop_heard(0, 100));
    CHECK(!dm_audioloop_heard(-5, 99));

    dm_section *s = fresh();
    dm_audioloop a = loop(60, 960, 900, 1800);
    dm_audioloop_report(&a, s);
    sec_finish(s);
    CHECK_EQ(tt_find(s, "Both speakers and the microphone work"), ST_PASS);
    CHECK(tt_find(s, "level 960 (+900)") >= 0);

    s = fresh();
    a = loop(60, 200, 960, 1100); // left heard, but far weaker
    dm_audioloop_report(&a, s);
    sec_finish(s);
    CHECK_EQ(tt_find(s, "The left speaker is much quieter than the right"), ST_WARN);

    s = fresh();
    a = loop(60, 80, 960, 1000);
    dm_audioloop_report(&a, s);
    sec_finish(s);
    CHECK_EQ(tt_find(s, "Only the right speaker reached the microphone"), ST_WARN);
    CHECK(tt_find(s, "level 80 (not heard)") >= 0);

    s = fresh();
    a = loop(6, 7, 8, 9);
    dm_audioloop_report(&a, s);
    sec_finish(s);
    CHECK_EQ(tt_find(s, "The microphone picked up no sound at all"), ST_WARN);

    s = fresh();
    a = loop(80, 90, 100, 120);
    dm_audioloop_report(&a, s);
    sec_finish(s);
    CHECK_EQ(tt_find(s, "No test tone reached the microphone"), ST_WARN);

    s = fresh();
    a = loop(60, 100, 120, 400);
    dm_audioloop_report(&a, s);
    sec_finish(s);
    CHECK_EQ(tt_find(s, "only from both speakers"), ST_WARN);

    s = fresh();
    a = loop(0, 0, 0, 0);
    a.mic_ok = false;
    dm_audioloop_report(&a, s);
    sec_finish(s);
    CHECK_EQ(tt_find(s, "Microphone capture could not start"), ST_FAIL);
    sec_free(&g_s);
}

static void test_stability(void)
{
    // the pattern changes with the round and the word, and is never constant
    CHECK(dm_stability_word(0, 0) != dm_stability_word(1, 0));
    CHECK(dm_stability_word(0, 0) != dm_stability_word(0, 1));
    CHECK(dm_stability_word(7, 99) == dm_stability_word(7, 99));
    uint32_t ones = 0;
    for (uint32_t i = 0; i < 1024; i++)
        ones += (uint32_t)__builtin_popcount(dm_stability_word(3, i));
    CHECK(ones > 1024 * 14 && ones < 1024 * 18); // about half the bits set

    static uint32_t buf[1024];
    CHECK_EQ(dm_stability_chunk(buf, 1024, DM_STAB_NONE, 0), 0);
    CHECK_EQ(buf[5], dm_stability_word(0, 5));
    CHECK_EQ(dm_stability_chunk(buf, 1024, 0, 1), 0); // round 0 still there, now round 1
    // memory that loses bits between rounds is caught
    buf[100] ^= 0x10;
    buf[900] ^= 0x80000000u;
    CHECK_EQ(dm_stability_chunk(buf, 1024, 1, 2), 2);
    // the wrong old round is caught too (every word differs)
    CHECK_EQ(dm_stability_chunk(buf, 64, 7, 3), 64);

    dm_stability r;
    memset(&r, 0, sizeof(r));
    r.ran = true;
    r.planned = r.seconds = 60;
    r.rounds = 1234;
    r.kb = 2048;
    r.batt0 = 100;
    r.batt1 = 87;
    r.temp_ok = true;
    r.temp0 = 315;
    r.temp1 = -5;
    dm_section *s = fresh();
    dm_stability_report(&r, s);
    sec_finish(s);
    CHECK_EQ(tt_find(s, "No errors under full load"), ST_PASS);
    CHECK(tt_find(s, "1234 rounds over 2048 KB") >= 0);
    CHECK(tt_find(s, "100% at the start, 87% at the end") >= 0);
    CHECK(tt_find(s, "31.5 C at the start, -0.5 C at the end") >= 0);
    CHECK(tt_find(s, "1 min 00 s") >= 0);

    r.errors = 3;
    r.first_bad = 17;
    s = fresh();
    dm_stability_report(&r, s);
    sec_finish(s);
    CHECK_EQ(tt_find(s, "3 error(s) under load (first in round 17)"), ST_FAIL);

    r.errors = 0;
    r.cancelled = true;
    r.seconds = 12;
    s = fresh();
    dm_stability_report(&r, s);
    sec_finish(s);
    CHECK_EQ(tt_find(s, "too short to tell"), ST_SKIP);
    r.seconds = 45;
    s = fresh();
    dm_stability_report(&r, s);
    sec_finish(s);
    CHECK(tt_find(s, "(stopped early)") >= 0);
    CHECK_EQ(tt_find(s, "No errors under full load"), ST_PASS);
    sec_free(&g_s);
}

static void test_hinge(void)
{
    dm_hinge h = { true, 0 };
    dm_section *s = fresh();
    dm_hinge_report(&h, s);
    sec_finish(s);
    CHECK_EQ(tt_find(s, "Both screens stayed steady"), ST_PASS);
    h.answer = 1;
    s = fresh();
    dm_hinge_report(&h, s);
    sec_finish(s);
    CHECK_EQ(tt_find(s, "A screen flickered while the lid moved"), ST_FAIL);
    sec_free(&g_s);
}

static void test_junk(void)
{
    static const uint8_t ad[8] = { 0x00, 0x05, 0x16, 0x07, 0x00, 0x02, 0x00, 0x00 };
    static const uint8_t ds[8] = { 0, 0, 0, 1, 'B', 'u', 'd', '1' };
    static const uint8_t nds[8] = { 'H', 'O', 'M', 'E', 'B', 'R', 'E', 'W' };
    CHECK_EQ(dm_junk_kind("._Homebrew.nds", false, false, ad, 8), DM_JUNK_APPLEDOUBLE);
    CHECK_EQ(dm_junk_kind("._Homebrew.nds", false, true, ad, 4), DM_JUNK_APPLEDOUBLE);
    CHECK_EQ(dm_junk_kind("._Homebrew.nds", false, false, nds, 8), DM_JUNK_NONE); // not a resource fork
    CHECK_EQ(dm_junk_kind("._Homebrew.nds", false, false, ad, 3), DM_JUNK_NONE);  // too short to tell
    CHECK_EQ(dm_junk_kind("._", false, false, ad, 8), DM_JUNK_NONE);
    CHECK_EQ(dm_junk_kind(".DS_Store", false, false, ds, 8), DM_JUNK_DSSTORE);
    CHECK_EQ(dm_junk_kind(".DS_Store", false, false, nds, 8), DM_JUNK_NONE);
    CHECK_EQ(dm_junk_kind(".ds_store", false, false, ds, 8), DM_JUNK_NONE);
    CHECK_EQ(dm_junk_kind(".Trashes", true, true, NULL, 0), DM_JUNK_MACDIR);
    CHECK_EQ(dm_junk_kind(".Spotlight-V100", true, true, NULL, 0), DM_JUNK_MACDIR);
    CHECK_EQ(dm_junk_kind(".fseventsd", true, true, NULL, 0), DM_JUNK_MACDIR);
    CHECK_EQ(dm_junk_kind(".Trashes", true, false, NULL, 0), DM_JUNK_NONE); // only at the root
    CHECK_EQ(dm_junk_kind(".Trashes", false, true, ad, 8), DM_JUNK_NONE);   // a file of that name
    CHECK_EQ(dm_junk_kind("_nds", true, true, NULL, 0), DM_JUNK_NONE);
    CHECK_EQ(dm_junk_kind("game.nds", false, true, ad, 8), DM_JUNK_NONE);
    CHECK_EQ(dm_junk_kind("", false, true, ad, 8), DM_JUNK_NONE);
    CHECK_EQ(dm_junk_kind(NULL, false, true, ad, 8), DM_JUNK_NONE);

    dm_junkscan j;
    memset(&j, 0, sizeof(j));
    j.ran = true;
    dm_section *s = fresh();
    dm_junk_report(&j, 32768, s);
    sec_finish(s);
    CHECK_EQ(tt_find(s, "No macOS junk files"), ST_PASS);
    j.files = 3;
    j.dirs = 1;
    j.clusters = 3;
    j.scanned = 4000;
    j.truncated = true;
    s = fresh();
    dm_junk_report(&j, 32768, s);
    sec_finish(s);
    CHECK_EQ(tt_find(s, "macOS junk files: 3 file(s), 1 folder(s)"), ST_WARN);
    CHECK(tt_find(s, "96.0 KB in all") >= 0);
    CHECK(tt_find(s, "first 4000 files") >= 0);
    CHECK(s->score >= 95); // a small problem
    j.dirs = 0;
    j.truncated = false;
    s = fresh();
    dm_junk_report(&j, 32768, s);
    sec_finish(s);
    CHECK_EQ(tt_find(s, "macOS junk files: 3 file(s)"), ST_WARN);
    sec_free(&g_s);
}

static dm_battest bt(bool ds, int rest, int load, int after, dm_chg_result chg)
{
    dm_battest t;
    memset(&t, 0, sizeof(t));
    t.ran = true;
    t.ds_style = ds;
    t.rest_bars = rest;
    t.load_bars = load;
    t.after_bars = after;
    t.load_s = 60;
    t.charger = chg;
    return t;
}

static void test_battest(void)
{
    dm_batt_health none, good, worn;
    memset(&none, 0, sizeof(none));
    memset(&good, 0, sizeof(good));
    good.have_result = true;
    good.health_pct = 92;
    worn = good;
    worn.health_pct = 30;

    dm_battest t = bt(false, 4, 4, 4, DM_CHG_SEEN);
    CHECK_EQ(dm_battest_sag(&t), 0);
    CHECK_EQ(dm_battery_verdict(&t, &none), DM_BV_GOOD);
    CHECK_EQ(dm_battery_verdict(&t, &good), DM_BV_GOOD);
    CHECK_EQ(dm_battery_verdict(&t, &worn), DM_BV_REPLACE); // the runtime test outweighs a good load test
    t = bt(false, 4, 3, 4, DM_CHG_SEEN);                    // one bar down under load, back at rest
    CHECK_EQ(dm_battest_sag(&t), 1);
    CHECK_EQ(dm_battery_verdict(&t, &good), DM_BV_FAIR);
    t = bt(false, 4, 2, 4, DM_CHG_SEEN);
    CHECK_EQ(dm_battest_sag(&t), 2);
    CHECK_EQ(dm_battery_verdict(&t, &none), DM_BV_WORN);
    t = bt(false, 4, 3, 3, DM_CHG_SEEN); // used charge, not a voltage drop
    CHECK_EQ(dm_battest_sag(&t), 0);
    CHECK_EQ(dm_battery_verdict(&t, &none), DM_BV_GOOD);
    t = bt(false, 4, 2, 3, DM_CHG_SEEN); // partly back: counts what came back
    CHECK_EQ(dm_battest_sag(&t), 1);
    t = bt(true, 4, 1, 4, DM_CHG_SEEN); // DS mode: HIGH, LOW under load, HIGH again
    CHECK_EQ(dm_battest_sag(&t), 3);
    CHECK_EQ(dm_battery_verdict(&t, &none), DM_BV_WORN);
    t = bt(true, 1, 1, 1, DM_CHG_SEEN); // DS mode, LOW at rest: no verdict from the load test
    CHECK_EQ(dm_battery_verdict(&t, &none), DM_BV_UNKNOWN);
    t = bt(false, 1, 0, 1, DM_CHG_SEEN); // DSi, one bar: too low to judge
    CHECK_EQ(dm_battest_sag(&t), 0);
    CHECK_EQ(dm_battery_verdict(&t, &none), DM_BV_UNKNOWN);
    CHECK_EQ(dm_battery_verdict(&t, &good), DM_BV_GOOD);
    t = bt(false, 4, 1, 4, DM_CHG_SEEN);
    t.on_charger = true; // the charger props the voltage up
    CHECK_EQ(dm_battest_sag(&t), 0);
    CHECK_EQ(dm_battery_verdict(&t, &none), DM_BV_UNKNOWN);
    CHECK_STR(dm_bverdict_name(DM_BV_REPLACE), "Replace soon");
    CHECK_STR(dm_bverdict_name(DM_BV_UNKNOWN), "Unknown");

    dm_section *s = fresh();
    t = bt(false, 4, 2, 4, DM_CHG_NOT_SEEN);
    dm_battest_report(&t, &none, s);
    sec_finish(s);
    CHECK_EQ(tt_find(s, "Drops 2 bars under load, back at rest"), ST_WARN);
    CHECK_EQ(tt_find(s, "The console did not see the charger"), ST_FAIL);
    CHECK_EQ(tt_find(s, "Battery health: Worn (load test only)"), ST_WARN);
    CHECK(tt_find(s, "Battery runtime test") >= 0);
    CHECK_EQ(s->score, 100 - 25 - 15);

    // the runtime result already costs points in the power check: not counted twice
    s = fresh();
    t = bt(false, 4, 4, 4, DM_CHG_SEEN);
    dm_battest_report(&t, &worn, s);
    sec_finish(s);
    CHECK_EQ(tt_find(s, "Battery health: Replace soon (load and runtime tests)"), ST_FAIL);
    CHECK_EQ(tt_find(s, "The console sees the charger (charge port works)"), ST_PASS);
    CHECK(tt_find(s, "about 30% of a new battery") >= 0);
    CHECK_EQ(s->status, ST_FAIL); // capped like any failed section, no extra points off

    s = fresh();
    t = bt(false, 4, 4, 4, DM_CHG_SKIPPED);
    t.ran = false;
    dm_battest_report(&t, &good, s);
    CHECK_EQ(s->nlines, 0);
    sec_free(&g_s);
}

const tt_case extra_tests[] = {
    TT_CASE(test_battest),
    TT_CASE(test_clockacc), TT_CASE(test_audioloop), TT_CASE(test_stability),
    TT_CASE(test_hinge),    TT_CASE(test_junk),      { NULL, NULL },
};
