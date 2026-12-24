// DS Medic - unit tests: More Tests (clock accuracy, speakers to microphone,
// hinge cable) and the files that a Mac leaves on a card.
// SPDX-License-Identifier: MIT
#include "tt.h"

#include "extratests.h"

static dm_section g_s;

static dm_section *fresh(void)
{
    sec_free(&g_s);
    sec_init(&g_s, "extra", "More Tests");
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

    // up to 150 ppm the clock keeps time
    dm_section *s = fresh();
    c = clk(60, 59994000); // +100 ppm
    dm_clockacc_report(&c, s);
    sec_finish(s);
    CHECK_EQ(tt_find(s, "The clock keeps time"), ST_PASS);
    CHECK(tt_find(s, "gains 8.6 s") >= 0);
    CHECK(tt_find(s, "+/- 10 ppm") >= 0);
    // when each look at the clock takes a frame (16.7 ms), a minute is only known to within 556 ppm:
    // +156 ppm must not count against the clock then
    s = fresh();
    c = clk(60, 59990640);
    c.edge_us = 16700;
    CHECK_EQ(dm_clockacc_ppm(&c), 156);
    dm_clockacc_report(&c, s);
    sec_finish(s);
    CHECK_EQ(tt_find(s, "The clock keeps time"), ST_PASS);
    CHECK(tt_find(s, "+/- 556 ppm") >= 0);
    CHECK(s->status == ST_PASS);
    // ... but 901 ppm is still 345 ppm beyond it
    s = fresh();
    c = clk(60, 59946000);
    c.edge_us = 16700;
    dm_clockacc_report(&c, s);
    sec_finish(s);
    CHECK_EQ(tt_find(s, "The clock gains about 78 s a day"), ST_WARN);
    s = fresh();
    c = clk(300, 300120000); // -400 ppm
    dm_clockacc_report(&c, s);
    sec_finish(s);
    CHECK_EQ(tt_find(s, "The clock loses about 35 s a day"), ST_WARN); // 34.56 s
    s = fresh();
    c = clk(60, 59940000);
    dm_clockacc_report(&c, s);
    sec_finish(s);
    CHECK_EQ(tt_find(s, "The clock gains about 87 s a day"), ST_WARN); // 86.5 s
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
    a = loop(60, 200, 960, 1100); // how loud each one is depends on where the microphone sits
    dm_audioloop_report(&a, s);
    sec_finish(s);
    CHECK_EQ(tt_find(s, "Both speakers and the microphone work"), ST_PASS);

    s = fresh();
    a = loop(60, 80, 960, 1000);
    dm_audioloop_report(&a, s);
    sec_finish(s);
    CHECK_EQ(tt_find(s, "Only the right speaker reached the microphone"), ST_WARN);
    CHECK(tt_find(s, "level 80 (not heard)") >= 0);

    s = fresh();
    a = loop(80, 90, 100, 120);
    dm_audioloop_report(&a, s);
    sec_finish(s);
    CHECK_EQ(tt_find(s, "No tone reached the microphone"), ST_WARN);

    s = fresh();
    a = loop(60, 100, 120, 400);
    dm_audioloop_report(&a, s);
    sec_finish(s);
    CHECK_EQ(tt_find(s, "The tones only reached the microphone from both speakers"), ST_WARN);

    s = fresh();
    a = loop(0, 0, 0, 0);
    a.mic_ok = false;
    dm_audioloop_report(&a, s);
    sec_finish(s);
    CHECK_EQ(tt_find(s, "Microphone capture could not start"), ST_FAIL);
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
    CHECK_EQ(tt_find(s, "No ._ or .DS_Store files"), ST_PASS);
    j.files = 3;
    j.dirs = 1;
    j.clusters = 3;
    j.scanned = 4000;
    j.truncated = true;
    s = fresh();
    dm_junk_report(&j, 32768, s);
    sec_finish(s);
    CHECK_EQ(tt_find(s, "A Mac left 3 files and 1 folder (96.0 KB)"), ST_INFO);
    CHECK(tt_find(s, "Only the first 4000 files") >= 0);
    CHECK_EQ(s->n_warn, 0); // they do no harm
    j.dirs = 0;
    j.truncated = false;
    s = fresh();
    dm_junk_report(&j, 32768, s);
    sec_finish(s);
    CHECK_EQ(tt_find(s, "A Mac left 3 files (96.0 KB)"), ST_INFO);
    sec_free(&g_s);
}

const tt_case extra_tests[] = {
    TT_CASE(test_clockacc),
    TT_CASE(test_audioloop),
    TT_CASE(test_hinge),
    TT_CASE(test_junk),
    { NULL, NULL },
};
