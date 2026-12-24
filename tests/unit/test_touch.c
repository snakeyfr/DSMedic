// DS Medic - unit tests: what the touch screen tests make of the taps and strokes.
// SPDX-License-Identifier: MIT
#include "touch.h"
#include "tt.h"

static void report_of(const dm_touch_results *r, const dm_user_settings *us, dm_section *s)
{
    sec_init(s, "touch", "Touch");
    dm_touch_report(r, us, s);
    sec_finish(s);
}

// Every target touched dx, dy beside its centre, but target `other` by ox, oy.
static dm_touch_results touched(int dx, int dy, int other, int ox, int oy)
{
    dm_touch_targets t;
    dm_touch_targets_init(&t);
    for (int i = 0; i < DM_TOUCH_TARGETS; i++)
    {
        dm_tpoint pts[10];
        for (int k = 0; k < 10; k++)
        {
            pts[k].x = (int16_t)(t.tx[i] + (i == other ? ox : dx));
            pts[k].y = (int16_t)(t.ty[i] + (i == other ? oy : dy));
        }
        dm_touch_targets_set(&t, i, pts, 10);
    }
    dm_touch_results r;
    memset(&r, 0, sizeof(r));
    r.have_acc = true;
    dm_touch_accuracy(&t, &r.acc);
    return r;
}

static void test_touch_accuracy(void)
{
    dm_touch_targets t;
    dm_touch_targets_init(&t);
    CHECK_EQ(t.tx[0], 24);
    CHECK_EQ(t.ty[8], 167);
    dm_touch_acc none;
    dm_touch_accuracy(&t, &none);
    CHECK_EQ(none.measured, 0);

    dm_touch_results r = touched(2, 0, 4, 2, 5);
    CHECK_EQ(r.acc.measured, 9);
    CHECK_EQ(r.acc.worst, 4);
    CHECK_EQ(r.acc.max_err10, 53); // sqrt(2^2 + 5^2) = 5.38
    dm_section s;
    report_of(&r, NULL, &s);
    CHECK_EQ(tt_find(&s, "All touches landed within 10 px"), ST_PASS);
    CHECK(tt_find(&s, "5.3 px (target 5)") >= 0);
    sec_free(&s);

    // one of them far beside its target
    r = touched(1, 1, 8, 12, 5);
    CHECK_EQ(r.acc.max_err10, 130);
    report_of(&r, NULL, &s);
    CHECK_EQ(tt_find(&s, "A touch landed 13 px away from its target"), ST_WARN);
    CHECK(tt_find(&s, "Recalibrate") >= 0);
    sec_free(&s);

    // every touch exactly on its target: there is no worst one ("target 0")
    r = touched(0, 0, -1, 0, 0);
    CHECK_EQ(r.acc.max_err10, 0);
    report_of(&r, NULL, &s);
    CHECK_EQ(tt_find(&s, "All touches landed within"), ST_PASS);
    CHECK(tt_find(&s, "0.0 px") >= 0);
    CHECK(tt_find(&s, "target 0") < 0);
    sec_free(&s);
}

static void test_touch_steady(void)
{
    // 1 pixel to each side of (100, 100): a deviation of 1.00
    dm_tpoint j[100];
    for (int i = 0; i < 100; i++)
    {
        j[i].x = (int16_t)(100 + ((i & 1) ? 1 : -1));
        j[i].y = 100;
    }
    dm_touch_results r;
    memset(&r, 0, sizeof(r));
    r.have_jitter = true;
    dm_touch_jitter_eval(j, 100, 0, &r.jit);
    CHECK_EQ(r.jit.sd_x100, 100);
    CHECK_EQ(r.jit.sd_y100, 0);
    CHECK_EQ(r.jit.range_x, 2);
    dm_section s;
    report_of(&r, NULL, &s);
    CHECK_EQ(tt_find(&s, "The position stays put while held"), ST_PASS);
    CHECK_EQ(s.n_warn, 0);
    sec_free(&s);
    // 5 pixels to each side, and lost once
    for (int i = 0; i < 100; i++)
        j[i].y = (int16_t)(100 + ((i & 1) ? 5 : -5));
    dm_touch_jitter_eval(j, 100, 1, &r.jit);
    report_of(&r, NULL, &s);
    CHECK_EQ(tt_find(&s, "The position wanders while held"), ST_WARN);
    CHECK_EQ(tt_find(&s, "The touch was lost 1 time while held"), ST_WARN);
    sec_free(&s);
}

// Paints the whole screen except for a rectangle of pixels.
static dm_touch_results painted(int x0, int y0, int x1, int y1)
{
    dm_touch_results r;
    memset(&r, 0, sizeof(r));
    r.have_grid = true;
    for (int y = 0; y < 192; y += 4)
        for (int x = 0; x < 256; x += 4)
            if (x < x0 || x >= x1 || y < y0 || y >= y1)
                dm_touch_grid_add(&r.grid, x, y);
    return r;
}

static void test_touch_squares(void)
{
    dm_section s;
    dm_touch_results r = painted(0, 0, 0, 0);
    CHECK_EQ(dm_touch_grid_count(&r.grid), DM_GRID_W * DM_GRID_H);
    report_of(&r, NULL, &s);
    CHECK_EQ(tt_find(&s, "Every square answers"), ST_PASS);
    sec_free(&s);

    r = painted(128, 96, 144, 112); // one square in the middle
    CHECK_EQ(dm_touch_grid_count(&r.grid), DM_GRID_W * DM_GRID_H - 1);
    CHECK_EQ(dm_touch_grid_dead(&r.grid), 1);
    report_of(&r, NULL, &s);
    CHECK_EQ(tt_find(&s, "1 square does not answer, but those around do"), ST_WARN);
    sec_free(&s);

    r = painted(96, 64, 160, 128); // a larger area
    CHECK_EQ(dm_touch_grid_dead(&r.grid), 16);
    r = painted(16, 16, 32, 32); // beside the edge, but closed
    CHECK_EQ(dm_touch_grid_dead(&r.grid), 1);

    // the edge, which some screens cannot reach, and a part that nobody painted: no fault
    r = painted(240, 0, 256, 192);
    CHECK_EQ(dm_touch_grid_dead(&r.grid), 0);
    report_of(&r, NULL, &s);
    CHECK_EQ(tt_find(&s, "12 squares were not painted"), ST_INFO);
    CHECK_EQ(s.n_warn, 0);
    sec_free(&s);
    r = painted(0, 0, 128, 192);
    CHECK_EQ(dm_touch_grid_dead(&r.grid), 0);
    // touches outside of the screen are left out
    int before = dm_touch_grid_count(&r.grid);
    dm_touch_grid_add(&r.grid, -1, 5);
    dm_touch_grid_add(&r.grid, 5, 192);
    dm_touch_grid_add(&r.grid, 256, 5);
    CHECK_EQ(dm_touch_grid_count(&r.grid), before);
}

// The stored calibration: GBATEK's formula has to reach the whole screen with 12-bit readings.
static void test_touch_calibration(void)
{
    static const struct
    {
        uint16_t x1, y1;
        uint8_t px1, py1;
        uint16_t x2, y2;
        uint8_t px2, py2;
        dm_status st;
        const char *line;
    } k[] = {
        { 0x02DF, 0x032C, 0x20, 0x20, 0x0D3B, 0x0CE7, 0xE0, 0xA0, ST_PASS, "The stored touch calibration can work" },
        { 0, 0, 0, 0, 0, 0, 0, 0, ST_FAIL, "Stored touch calibration: there is none" },
        { 0x02DF, 0x032C, 0x20, 0x20, 0x1D3B, 0x0CE7, 0xE0, 0xA0, ST_FAIL, "readings beyond 12 bits" },
        { 0x0D3B, 0x032C, 0x20, 0x20, 0x02DF, 0x0CE7, 0xE0, 0xA0, ST_FAIL, "the wrong way round" },
        { 0x02DF, 0x032C, 0x20, 0x20, 0x0FF0, 0x0CE7, 0x90, 0xA0, ST_WARN, "leaves part of the screen out of reach" },
    };
    for (size_t i = 0; i < DM_ARRAY_LEN(k); i++)
    {
        dm_user_settings us;
        memset(&us, 0, sizeof(us));
        us.cal_adc_x1 = k[i].x1, us.cal_adc_y1 = k[i].y1, us.cal_px1 = k[i].px1, us.cal_py1 = k[i].py1;
        us.cal_adc_x2 = k[i].x2, us.cal_adc_y2 = k[i].y2, us.cal_px2 = k[i].px2, us.cal_py2 = k[i].py2;
        dm_touch_results none;
        memset(&none, 0, sizeof(none));
        dm_section s;
        report_of(&none, &us, &s);
        if (tt_find(&s, k[i].line) != (int)k[i].st)
            tt_dump(&s);
        CHECK_EQ(tt_find(&s, k[i].line), k[i].st);
        CHECK_EQ(tt_find(&s, "The touch screen was not tested yet"), ST_INFO);
        sec_free(&s);
    }
}

const tt_case touch_tests[] = {
    TT_CASE(test_touch_accuracy),
    TT_CASE(test_touch_steady),
    TT_CASE(test_touch_squares),
    TT_CASE(test_touch_calibration),
    { NULL, NULL },
};
