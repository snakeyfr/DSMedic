// DS Medic - unit tests: battery, charger and power chip.
// SPDX-License-Identifier: MIT
#include <stdlib.h>

#include "power.h"
#include "tt.h"

static void test_battery(void)
{
    dm_battery b;
    // on the charger the gauge of a DSi says nothing about the battery
    dm_battery_decode(0x8F, true, &b);
    CHECK_EQ(b.level, 15);
    CHECK(b.charging);
    CHECK_EQ(b.bars, -1);
    CHECK_EQ(b.percent_approx, -1);
    CHECK(dm_battery_ok_for_nand(&b));
    dm_battery_decode(0x81, true, &b);
    CHECK_EQ(b.bars, -1);
    CHECK(dm_battery_ok_for_nand(&b));
    // 70% or more: 3 or 4 bars
    static const struct
    {
        uint8_t raw;
        int bars;
        bool ok;
    } k_gauge[] = { { 0x0F, 4, true }, { 0x0B, 3, true }, { 0x07, 2, false }, { 0x03, 1, false }, { 0x01, 0, false }, { 0x00, 0, false } };
    for (size_t i = 0; i < DM_ARRAY_LEN(k_gauge); i++)
    {
        dm_battery_decode(k_gauge[i].raw, true, &b);
        CHECK_EQ(b.bars, k_gauge[i].bars);
        CHECK(!b.charging);
        CHECK(dm_battery_ok_for_nand(&b) == k_gauge[i].ok);
    }
    dm_battery_decode(0x07, true, &b);
    CHECK_EQ(b.bars, 2);
    dm_battery_decode(0x01, true, &b);
    CHECK_EQ(b.bars, 0);
    dm_battery_decode(0x03, false, &b);
    CHECK(b.ds_style);
    CHECK_EQ(b.bars, 1);

    char text[8192], line[64];
    size_t pos = 0;
    dm_battlog_format_header(text, sizeof(text), "DSi", 3, true);
    pos = strlen(text);
    // 5h40 from full to low (level 3): nominal DSi level 3 = 450 min -> 85% = 382
    for (uint32_t t = 0; t <= 400 * 60; t += 60)
    {
        uint8_t lv = t < 120 * 60 ? 15 : t < 240 * 60 ? 11 : t < 340 * 60 ? 7 : 3;
        dm_battlog_format_sample(line, sizeof(line), t, lv, false);
        pos += (size_t)snprintf(text + pos, sizeof(text) - pos, "%s", line);
        if (lv == 3)
            break;
    }
    dm_battlog *log = (dm_battlog *)malloc(sizeof(dm_battlog));
    CHECK(dm_battlog_parse(text, log));
    CHECK_STR(log->model, "DSi");
    CHECK_EQ(log->backlight, 3);
    CHECK(log->dsi_mode);
    dm_batt_health h;
    dm_battlog_analyze(log, &h);
    CHECK(h.have_result);
    CHECK(h.complete);
    CHECK_EQ(h.runtime_min, 340);
    CHECK_EQ(h.nominal_min, 450);
    CHECK_EQ(h.health_pct, 89);

    // power loss after 3h on a DS Lite at brightness level 5 (390 min nominal)
    dm_battlog_format_header(text, sizeof(text), "DS Lite", 5, false);
    pos = strlen(text);
    for (uint32_t t = 0; t <= 180 * 60; t += 60)
    {
        dm_battlog_format_sample(line, sizeof(line), t, 15, false);
        pos += (size_t)snprintf(text + pos, sizeof(text) - pos, "%s", line);
    }
    CHECK(dm_battlog_parse(text, log));
    dm_battlog_analyze(log, &h);
    CHECK(h.have_result);
    CHECK_EQ(h.runtime_min, 180);
    CHECK_EQ(h.health_pct, 46);
    dm_section s;
    dm_hwinfo hw;
    memset(&hw, 0, sizeof(hw));
    dm_console c;
    memset(&c, 0, sizeof(c));
    c.model = DM_MODEL_DS_LITE;
    dm_battery_decode(0x0F, false, &b);
    sec_init(&s, "pw", "Battery", 10);
    dm_power_check(&b, &h, &hw, &c, &s);
    sec_finish(&s);
    CHECK_EQ(tt_find(&s, "Battery is worn out (~46% of new)"), ST_FAIL);
    sec_free(&s);
    // the charger was plugged in during the test -> no result, and the report says why
    char *plugged = (char *)malloc(sizeof(text));
    snprintf(plugged, sizeof(text), "%s", text);
    dm_battlog_format_sample(line, sizeof(line), 181 * 60, 15, true);
    strcat(plugged, line);
    CHECK(dm_battlog_parse(plugged, log));
    dm_battlog_analyze(log, &h);
    CHECK(!h.have_result);
    CHECK(!h.complete);
    CHECK_STR(h.basis, "the charger was plugged in");
    sec_init(&s, "pw", "Battery", 10);
    dm_power_check(&b, &h, &hw, &c, &s);
    sec_finish(&s);
    CHECK_EQ(tt_find(&s, "No runtime result yet"), ST_INFO);
    CHECK(tt_find(&s, "Last test: the charger was plugged in.") >= 0);
    CHECK(tt_find(&s, "No runtime test yet") < 0);
    sec_free(&s);
    free(plugged);
    // never tested
    dm_batt_health none;
    memset(&none, 0, sizeof(none));
    sec_init(&s, "pw", "Battery", 10);
    dm_power_check(&b, &none, &hw, &c, &s);
    sec_finish(&s);
    CHECK_EQ(tt_find(&s, "No runtime test yet"), ST_INFO);
    CHECK(tt_find(&s, "Last test") < 0);
    sec_free(&s);
    // user stopped the test early -> no result
    strcat(text, "# end\n");
    CHECK(dm_battlog_parse(text, log));
    dm_battlog_analyze(log, &h);
    CHECK(!h.have_result);
    sec_init(&s, "pw", "Battery", 10);
    dm_power_check(&b, &h, &hw, &c, &s);
    sec_finish(&s);
    CHECK_EQ(tt_find(&s, "No runtime result yet"), ST_INFO);
    CHECK(tt_find(&s, "Last test: stopped early (partial result).") >= 0);
    CHECK_EQ(s.score, 100);
    sec_free(&s);
    free(log);
}

const tt_case power_tests[] = {
    TT_CASE(test_battery), { NULL, NULL },
};
