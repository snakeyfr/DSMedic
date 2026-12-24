// DS Medic - unit tests: the clock: reading it, what can be wrong with it, dates, and the bytes that set it.
// SPDX-License-Identifier: MIT
#include "clock.h"
#include "tt.h"

static void test_clock(void)
{
    CHECK_EQ(dm_unix_from_civil(1970, 1, 1, 0, 0, 0), 0);
    CHECK_EQ(dm_unix_from_civil(2000, 1, 1, 0, 0, 0), 946684800LL);
    CHECK_EQ(dm_unix_from_civil(2026, 12, 20, 14, 30, 5), 1797777005LL);
    CHECK_EQ(dm_weekday_from_civil(2026, 12, 20), 0); // Sunday
    CHECK_EQ(dm_weekday_from_civil(2000, 1, 1), 6);   // Saturday

    dm_rtc_sample a = { .ok = true, .stat1 = 0x02, .dt = { 0x26, 0x12, 0x20, 0x00, 0x14, 0x30, 0x05 }, .t_us = 1000000 };
    dm_rtc_sample b = a;
    b.dt[6] = 0x07;
    b.t_us = 3050000;
    dm_section s;
    sec_init(&s, "rtc", "Clock");
    dm_rtc_check(&a, &b, 0, 2026, &s);
    sec_finish(&s);
    CHECK_EQ(s.n_warn + s.n_fail, 0);
    CHECK_EQ(tt_find(&s, "The clock runs (2 s in 2050 ms)"), ST_PASS);
    sec_free(&s);

    // a clock that stands still, after it had no power
    b = a;
    b.t_us = 3000000;
    a.stat1 |= 0x80;
    sec_init(&s, "rtc", "Clock");
    dm_rtc_check(&a, &b, 0, 2026, &s);
    sec_finish(&s);
    CHECK_EQ(tt_find(&s, "The clock stands still"), ST_FAIL);
    CHECK_EQ(tt_find(&s, "The clock chip had no power and was reset (POC flag)"), ST_WARN);
    sec_free(&s);
    a.stat1 = 0x42;
    b.dt[6] = 0x09; // 4 seconds in 2
    sec_init(&s, "rtc", "Clock");
    dm_rtc_check(&a, &b, 0, 2027, &s);
    sec_finish(&s);
    CHECK_EQ(tt_find(&s, "The clock chip's power was too low for a while (BLD flag)"), ST_WARN);
    CHECK_EQ(tt_find(&s, "The clock runs at the wrong speed (4 s in 2000 ms)"), ST_WARN);
    CHECK_EQ(tt_find(&s, "The clock is set to 2026, before this DS Medic was made"), ST_WARN);
    sec_free(&s);

    // invalid BCD, reset date, internet comparison
    dm_rtc_sample bad = { .ok = true, .stat1 = 2, .dt = { 0x26, 0x13, 0x45, 0, 0x25, 0x61, 0 } };
    sec_init(&s, "rtc", "Clock");
    dm_rtc_check(&bad, NULL, 0, 2026, &s);
    sec_finish(&s);
    CHECK_EQ(tt_find(&s, "The clock holds an impossible date or time"), ST_FAIL);
    sec_free(&s);
    dm_rtc_sample reset = { .ok = true, .stat1 = 2, .dt = { 0x00, 0x01, 0x01, 6, 0x00, 0x01, 0 } };
    sec_init(&s, "rtc", "Clock");
    dm_rtc_check(&reset, NULL, 0, 2026, &s);
    sec_finish(&s);
    CHECK_EQ(tt_find(&s, "The clock was reset (it shows 2000-01-01)"), ST_WARN);
    sec_free(&s);
    a.stat1 = 2;
    sec_init(&s, "rtc", "Clock");
    dm_rtc_check(&a, NULL, 1797777005LL + 3600 * 5, 2026, &s); // console 5h behind UTC
    sec_finish(&s);
    CHECK_EQ(tt_find(&s, "Differs from UTC by 5h00 (time zone)"), ST_INFO);
    CHECK_EQ(tt_find(&s, "Set the date"), -1);
    sec_free(&s);
    // every difference that a time zone has, and what is no time zone (seconds the console is ahead of UTC)
    static const struct
    {
        int32_t ahead;
        const char *line;
        bool zone;
    } offs[] = {
        { 100, "Within 100s of internet time", true },
        { 3600 + 30, "Differs from UTC by 1h00 (time zone)", true },
        { 3600 - 30, "Differs from UTC by 1h00 (time zone)", true }, // not "0h59"
        { -5 * 3600 + 5, "Differs from UTC by 5h00 (time zone)", true },
        { 5 * 3600 + 1800, "Differs from UTC by 5h30 (time zone)", true },
        { 5 * 3600 + 2700, "Differs from UTC by 5h45 (time zone)", true },   // Nepal
        { 12 * 3600 + 2700, "Differs from UTC by 12h45 (time zone)", true }, // Chatham Islands
        { 14 * 3600, "Differs from UTC by 14h00 (time zone)", true },
        { -12 * 3600, "Differs from UTC by 12h00 (time zone)", true },
        { -(2 * 3600 + 1800), "Differs from UTC by 2h30 (time zone)", true },
        { 3600 + 600, "Clock is at least 10 min off", false },
        { 3600 + 180, "Clock is at least 3 min off", false },
        { 5 * 3600 + 2700 + 180, "Clock is at least 3 min off", false },
        { -(5 * 3600 + 2700), "Clock is at least 15 min off", false }, // nobody is 5:45 behind
        { 15 * 3600, "Clock is at least 60 min off", false },
        { -13 * 3600, "Clock is at least 60 min off", false },
        { 20 * 3600, "Date is about 1 day off", false },
        { 77 * 3600, "Date is about 3 days off", false }, // was: "77h00 (time zone)"
        { -400 * 86400, "Date is about 400 days off", false },
        { -26 * 365 * 86400, "Date is about 26 years off", false },
    };
    for (size_t i = 0; i < DM_ARRAY_LEN(offs); i++)
    {
        sec_init(&s, "rtc", "Clock");
        dm_rtc_check(&a, NULL, 1797777005LL - offs[i].ahead, 2026, &s);
        sec_finish(&s);
        if (tt_find(&s, offs[i].line) < 0)
            tt_dump(&s);
        CHECK(tt_find(&s, offs[i].line) >= 0);
        CHECK_EQ(tt_find(&s, "Set the date and time in System Settings.") >= 0, !offs[i].zone);
        CHECK_EQ(s.n_warn + s.n_fail, 0);
        sec_free(&s);
    }
    // 12-hour mode with PM flag
    dm_rtc_sample pm = { .ok = true, .stat1 = 0, .dt = { 0x26, 0x12, 0x20, 0, 0x40 | 0x02, 0x00, 0 } };
    dm_datetime d;
    CHECK(dm_rtc_to_datetime(&pm, &d));
    CHECK_EQ(d.hour, 14);
    dm_rtc_sample feb = { .ok = true, .stat1 = 2, .dt = { 0x25, 0x02, 0x29, 0, 0, 0, 0 } };
    CHECK(!dm_rtc_to_datetime(&feb, &d));
    dm_rtc_sample off = { .ok = false };
    sec_init(&s, "rtc", "Clock");
    dm_rtc_check(&off, NULL, 0, 2026, &s);
    sec_finish(&s);
    CHECK_EQ(s.status, ST_FAIL);
    sec_free(&s);
}

static void test_clock_helpers(void)
{
    CHECK_EQ(dm_days_in_month(2000, 2), 29);
    CHECK_EQ(dm_days_in_month(2024, 2), 29);
    CHECK_EQ(dm_days_in_month(2026, 2), 28);
    CHECK_EQ(dm_days_in_month(2100, 2), 28);
    CHECK_EQ(dm_days_in_month(2026, 4), 30);
    CHECK_EQ(dm_days_in_month(2026, 12), 31);

    bool round = true;
    for (int64_t t = 946684800; t < 4102444800LL; t += 86400LL * 37 + 3601)
    {
        int y, m, d, hh, mm, ss;
        dm_civil_from_unix(t, &y, &m, &d, &hh, &mm, &ss);
        round &= dm_unix_from_civil(y, m, d, hh, mm, ss) == t;
    }
    CHECK(round);
    int y, m, d, hh, mm, ss;
    dm_civil_from_unix(1798454400, &y, &m, &d, &hh, &mm, &ss); // 2026-12-28 10:40:00 UTC
    CHECK(y == 2026 && m == 12 && d == 28 && hh == 10 && mm == 40 && ss == 0);

    uint8_t dt[7];
    CHECK(dm_rtc_encode(2026, 12, 20, 21, 5, 9, dt));
    static const uint8_t want[7] = { 0x26, 0x12, 0x20, 0x00, 0x21, 0x05, 0x09 }; // a Sunday
    CHECK(memcmp(dt, want, 7) == 0);
    dm_rtc_sample s;
    memset(&s, 0, sizeof(s));
    s.ok = true;
    s.stat1 = 0x02; // 24-hour mode
    memcpy(s.dt, dt, 7);
    dm_datetime dd;
    CHECK(dm_rtc_to_datetime(&s, &dd));
    CHECK(dd.year == 2026 && dd.mon == 12 && dd.day == 20 && dd.hour == 21 && dd.min == 5 && dd.sec == 9);
    CHECK_EQ(dd.unix_time, dm_unix_from_civil(2026, 12, 20, 21, 5, 9));
    CHECK(!dm_rtc_encode(1999, 12, 31, 0, 0, 0, dt));
    CHECK(!dm_rtc_encode(2100, 1, 1, 0, 0, 0, dt));
    CHECK(!dm_rtc_encode(2026, 2, 29, 0, 0, 0, dt));
    CHECK(!dm_rtc_encode(2026, 13, 1, 0, 0, 0, dt));
    CHECK(!dm_rtc_encode(2026, 1, 1, 24, 0, 0, dt));
    CHECK(dm_rtc_encode(2028, 2, 29, 23, 59, 59, dt));
}

const tt_case clock_tests[] = {
    TT_CASE(test_clock), TT_CASE(test_clock_helpers), { NULL, NULL },
};
