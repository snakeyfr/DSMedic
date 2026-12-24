// DS Medic - unit tests: the battery's gauge, the power chip, and the log of the Battery Test.
// SPDX-License-Identifier: MIT
#include "battery_run.h"
#include "power.h"
#include "tt.h"

// The levels of a DSi and their bars: GBATEK, "DSi I2C Device 4Ah (BPTWL chip)".
static void test_gauge(void)
{
    static const struct
    {
        uint8_t raw;
        bool dsi_mode;
        int bars;
        const char *words;
        bool nand; // enough to write to the NAND
    } k[] = {
        { 0x0F, true, 4, "4 of 4 bars", true },
        { 0x0B, true, 3, "3 of 4 bars", true },
        { 0x07, true, 2, "2 of 4 bars", false },
        { 0x03, true, 1, "1 of 4 bars", false },
        { 0x01, true, 0, "nearly empty", false },
        { 0x00, true, 0, "nearly empty", false },
        // the charger moves the gauge, so the level is not known; but there is power
        { 0x8F, true, -1, "not known while charging", true },
        { 0x81, true, -1, "not known while charging", true },
        // DS mode: one bit
        { 0x0F, false, 4, "OK", true },
        { 0x03, false, 1, "low", false },
        { 0x83, false, 1, "low", true },
    };
    for (size_t i = 0; i < DM_ARRAY_LEN(k); i++)
    {
        dm_battery b;
        dm_battery_decode(k[i].raw, k[i].dsi_mode, &b);
        CHECK_EQ(b.level, k[i].raw & 15);
        CHECK_EQ(b.charging, k[i].raw >> 7);
        CHECK_EQ(b.ds_style, !k[i].dsi_mode);
        CHECK_EQ(b.bars, k[i].bars);
        CHECK_STR(dm_battery_words(&b), k[i].words);
        CHECK_EQ(dm_battery_ok_for_nand(&b), k[i].nand);
    }
}

static void power_of(uint8_t raw, bool dsi_mode, bool dsi_family, const dm_hwinfo *hw, dm_section *s)
{
    dm_battery b;
    dm_console c;
    memset(&c, 0, sizeof(c));
    c.dsi_family = dsi_family;
    c.has_bptwl = dsi_mode;
    dm_battery_decode(raw, dsi_mode, &b);
    sec_init(s, "power", "Battery & Power");
    dm_power_check(&b, hw, &c, s);
    sec_finish(s);
}

static void test_power_check(void)
{
    dm_hwinfo hw;
    dm_section s;
    memset(&hw, 0, sizeof(hw));
    power_of(0x0B, true, true, &hw, &s);
    CHECK_EQ(tt_find(&s, "Battery: 3 of 4 bars"), ST_PASS);
    CHECK(tt_find(&s, "Charger: not connected") >= 0);
    CHECK(tt_find(&s, "OK from low") < 0);
    sec_free(&s);
    power_of(0x03, true, true, &hw, &s);
    CHECK_EQ(tt_find(&s, "Battery: 1 of 4 bars"), ST_WARN);
    CHECK(tt_find(&s, "Charge the console") >= 0);
    sec_free(&s);
    power_of(0x8F, true, true, &hw, &s);
    CHECK_EQ(tt_find(&s, "Battery: not known while the charger is connected"), ST_INFO);
    CHECK(tt_find(&s, "Charger: connected") >= 0);
    CHECK_EQ(s.n_warn + s.n_fail, 0);
    sec_free(&s);
    power_of(0x0F, false, true, &hw, &s); // a DSi in DS mode
    CHECK_EQ(tt_find(&s, "Battery: OK"), ST_PASS);
    CHECK(tt_find(&s, "In DS mode, a DSi only tells OK from low") >= 0);
    sec_free(&s);

    // the power chip of a DS: bits 2 and 3 of register 0 are the two backlights
    hw.arm7_ok = true;
    hw.a7.pm_ok = true;
    hw.a7.pm[0] = 0x0D;
    power_of(0x03, false, false, &hw, &s);
    CHECK_EQ(tt_find(&s, "Battery: low"), ST_WARN);
    CHECK_EQ(s.n_warn, 1);
    sec_free(&s);
    hw.a7.pm[0] = 0x01;
    power_of(0x0F, false, false, &hw, &s);
    CHECK_EQ(tt_find(&s, "both backlights are off"), ST_WARN);
    sec_free(&s);
    power_of(0x0F, false, true, &hw, &s); // on a DSi in DS mode this register says nothing
    CHECK_EQ(s.n_warn, 0);
    sec_free(&s);
}

// ---------------------------------------------------------------------------
// the Battery Test

static char g_log[16384];

// A log as DS Medic writes it: a line every 2 minutes, the red light after low_at minutes, the last line after end minutes.
static void write_log(const char *console, int brightness, bool dsi_mode, uint32_t low_at, uint32_t end)
{
    size_t n = (size_t)dm_run_head(g_log, sizeof(g_log), console, brightness, dsi_mode);
    for (uint32_t m = 0; m <= end; m += 2)
    {
        uint8_t level = m >= low_at ? 3 : !dsi_mode ? 15 : m >= low_at * 2 / 3 ? 7 : m >= low_at / 3 ? 11 : 15;
        n += (size_t)dm_run_line(g_log + n, sizeof(g_log) - n, m * 60, level, false);
    }
}

static void add_log(const char *line)
{
    dm_strlcpy(g_log + strlen(g_log), line, sizeof(g_log) - strlen(g_log));
}

static dm_battery_run read_run(void)
{
    dm_battery_run r;
    dm_run_read(g_log, &r);
    return r;
}

static dm_section *run_report(void)
{
    static dm_section s;
    dm_battery_run r = read_run();
    sec_free(&s);
    sec_init(&s, "power", "Battery & Power");
    dm_run_report(&r, &s);
    sec_finish(&s);
    return &s;
}

static void test_run_compared(void)
{
    // a DSi at brightness 3 lasts 6 to 9 hours when new
    write_log("DSi", 3, true, 300, 400);
    dm_battery_run r = read_run();
    CHECK_EQ(r.state, DM_RUN_EMPTY);
    CHECK_EQ(r.low_min, 300);
    CHECK_EQ(r.end_min, 400);
    CHECK_EQ(r.new_from, 6 * 60);
    CHECK_EQ(r.new_to, 9 * 60);
    dm_section *s = run_report();
    CHECK_EQ(tt_find(s, "It lasts as long as Nintendo says for a new one"), ST_PASS);
    CHECK(tt_find(s, "Until the battery was low: 5 h 00 min") >= 0);
    CHECK(tt_find(s, "Until it was off: 6 h 40 min") >= 0);
    CHECK(tt_find(s, "6 to 9 hours") >= 0);

    write_log("DSi", 3, true, 180, 240);
    s = run_report();
    CHECK_EQ(tt_find(s, "It lasts shorter than Nintendo says for a new one"), ST_WARN);
    CHECK_EQ(s->n_warn, 1);

    // stopped by hand, with the red light on: at least that long
    write_log("DS Lite", 5, false, 280, 320);
    add_log(DM_RUN_END);
    r = read_run();
    CHECK_EQ(r.state, DM_RUN_STOPPED);
    CHECK_EQ(r.new_from, 5 * 60);
    s = run_report();
    CHECK(tt_find(s, "Stopped after: 5 h 20 min") >= 0);
    CHECK_EQ(tt_find(s, "It lasts as long as"), ST_PASS);
    write_log("DS Lite", 5, false, 200, 220);
    add_log(DM_RUN_END);
    s = run_report();
    CHECK_EQ(tt_find(s, "let the test run until the console is off"), ST_INFO);
    CHECK_EQ(s->n_warn + s->n_pass, 0);

    // where the brightness cannot be read, only a time below the shortest one says something
    write_log("DSi", 5, false, 250, 300);
    r = read_run();
    CHECK(r.any_level);
    CHECK_EQ(r.new_from, 3 * 60);
    CHECK_EQ(r.new_to, 17 * 60);
    CHECK_EQ(tt_find(run_report(), "depends on the brightness"), ST_INFO);
    write_log("New 3DS", 5, false, 200, 240);
    s = run_report();
    CHECK(tt_find(s, "6.5 to 10.5 hours") >= 0);
    CHECK_EQ(tt_find(s, "It lasts shorter"), ST_WARN);

    // a console that is not in Nintendo's table: only the times
    write_log("Console", 5, false, 200, 240);
    s = run_report();
    CHECK(tt_find(s, "Until it was off: 4 h 00 min") >= 0);
    CHECK_EQ(s->n_warn + s->n_pass, 0);
    CHECK(tt_find(s, "Nintendo says") < 0);
}

static void test_run_without_result(void)
{
    // switched off after 3 hours, long before the battery was low: that says nothing about the battery
    write_log("DS Lite", 5, false, 400, 180);
    dm_battery_run r = read_run();
    CHECK_EQ(r.state, DM_RUN_TOO_SHORT);
    dm_section *s = run_report();
    CHECK_EQ(tt_find(s, "No result: it ended before the battery was low"), ST_INFO);
    CHECK_EQ(s->n_warn + s->n_fail + s->n_pass, 0);
    add_log(DM_RUN_END);
    CHECK_EQ(read_run().state, DM_RUN_TOO_SHORT);

    // with the charger: no result before the red light, and after it the time until then
    write_log("DS Lite", 5, false, 400, 180);
    add_log("10920,15,1\n11040,15,0\n30000,3,0\n");
    r = read_run();
    CHECK_EQ(r.state, DM_RUN_CHARGED);
    CHECK_EQ(r.end_min, 180);
    CHECK_EQ(tt_find(run_report(), "No result: the charger was plugged in"), ST_INFO);
    write_log("DS Lite", 5, false, 300, 310);
    add_log("18720,15,1\n");
    r = read_run();
    CHECK_EQ(r.state, DM_RUN_STOPPED);
    CHECK_EQ(r.low_min, 300);

    // it did not start with a full battery
    dm_run_head(g_log, sizeof(g_log), "DSi", 3, true);
    add_log("0,11,0\n120,11,0\n9000,3,0\n");
    CHECK_EQ(read_run().state, DM_RUN_NOT_FULL);
    CHECK_EQ(tt_find(run_report(), "it did not start with a full battery"), ST_INFO);
    // the charger was unplugged after the start: the time counts from there
    dm_run_head(g_log, sizeof(g_log), "DSi", 3, true);
    add_log("0,15,1\n120,15,1\n240,15,0\n21840,3,0\n24240,1,0\n");
    r = read_run();
    CHECK_EQ(r.state, DM_RUN_EMPTY);
    CHECK_EQ(r.low_min, 360);
    CHECK_EQ(r.end_min, 400);

    // no log, and files that are none
    dm_run_read(NULL, &r);
    CHECK_EQ(r.state, DM_RUN_NONE);
    g_log[0] = '\0';
    CHECK_EQ(read_run().state, DM_RUN_NONE);
    CHECK_EQ(tt_find(run_report(), "Not done yet"), ST_INFO);
    add_log("0,15,0\n120,3,0\n"); // without its first line
    CHECK_EQ(read_run().state, DM_RUN_NONE);
    // lines that cannot be read are left out
    dm_run_head(g_log, sizeof(g_log), "DSi", 3, true);
    add_log("0,15,0\n\n120\n240,\n360,99,0\nabc\n-5,3,0\n21600,3,0\n24000,1");
    r = read_run();
    CHECK_EQ(r.state, DM_RUN_EMPTY);
    CHECK_EQ(r.low_min, 360);
    CHECK_EQ(r.end_min, 400);
}

const tt_case power_tests[] = {
    TT_CASE(test_gauge),
    TT_CASE(test_power_check),
    TT_CASE(test_run_compared),
    TT_CASE(test_run_without_result),
    { NULL, NULL },
};
