// DS Medic - unit tests: what the touch screen tests make of the strokes and taps.
// SPDX-License-Identifier: MIT
#include "touch.h"
#include "tt.h"

static void test_touch(void)
{
    dm_touch_targets t;
    dm_touch_targets_init(&t);
    CHECK_EQ(t.tx[0], 24);
    CHECK_EQ(t.ty[8], 167);
    dm_tpoint pts[10];
    for (int i = 0; i < 9; i++)
    {
        for (int k = 0; k < 10; k++)
        {
            // +2 px x error everywhere, +5 px y error on target 4 only
            pts[k].x = (int16_t)(t.tx[i] + 2);
            pts[k].y = (int16_t)(t.ty[i] + (i == 4 ? 5 : 0));
            pts[k].rawx = (uint16_t)(0x2DF + (t.tx[i] + 2 - 32) * 2652 / 192);
            pts[k].rawy = (uint16_t)(0x32C + (t.ty[i] - 32) * 2491 / 128);
        }
        dm_touch_targets_set(&t, i, pts, 10);
    }
    dm_user_settings us;
    memset(&us, 0, sizeof(us));
    us.cal_adc_x1 = 0x02DF, us.cal_adc_y1 = 0x032C, us.cal_px1 = 0x20, us.cal_py1 = 0x20;
    us.cal_adc_x2 = 0x0D3B, us.cal_adc_y2 = 0x0CE7, us.cal_px2 = 0xE0, us.cal_py2 = 0xA0;
    dm_touch_acc a;
    dm_touch_accuracy(&t, &us, &a);
    CHECK_EQ(a.measured, 9);
    CHECK_EQ(a.worst, 4);
    CHECK_EQ(a.max_err10, 53); // sqrt(2^2 + 5^2) = 5.38
    CHECK(a.fit_ok);
    CHECK(a.scale_x1000 > 13000 && a.scale_x1000 < 14500);
    CHECK(a.cal_err10 <= 60);

    // jitter: points alternate +-1 px around (100,100) -> sd 1.00
    dm_tpoint j[100];
    for (int i = 0; i < 100; i++)
    {
        j[i].x = (int16_t)(100 + ((i & 1) ? 1 : -1));
        j[i].y = 100;
    }
    dm_touch_jitter jit;
    dm_touch_jitter_eval(j, 100, 0, &jit);
    CHECK_EQ(jit.sd_x100, 100);
    CHECK_EQ(jit.sd_y100, 0);
    CHECK_EQ(jit.range_x, 2);

    // horizontal line y = 96 with one spike of 10 px and a gap of 60 px
    dm_tpoint l[200];
    int n = 0;
    for (int x = 10; x < 246; x += 2)
    {
        if (x > 120 && x < 180)
            continue;
        l[n].x = (int16_t)x;
        l[n].y = (int16_t)(96 + (x == 60 ? 10 : 0));
        n++;
    }
    dm_touch_line line;
    dm_touch_line_eval(l, n, true, &line);
    CHECK(line.max_dev >= 9 && line.max_dev <= 10);
    CHECK(line.max_gap >= 58);
    CHECK(line.length >= 230);

    dm_touch_grid g;
    memset(&g, 0, sizeof(g));
    for (int y = 0; y < 192; y += 4)
        for (int x = 0; x < 256; x += 4)
            if (!(x >= 128 && x < 144 && y >= 96 && y < 112))
                dm_touch_grid_add(&g, x, y);
    CHECK_EQ(dm_touch_grid_count(&g), DM_GRID_W * DM_GRID_H - 1);
    CHECK_EQ(dm_touch_grid_dead(&g), 1);

    dm_touch_results res;
    memset(&res, 0, sizeof(res));
    res.have_acc = true;
    res.acc = a;
    res.have_jitter = true;
    res.jit = jit;
    res.have_hline = true;
    res.hline = line;
    res.have_grid = true;
    res.grid = g;
    dm_section s;
    sec_init(&s, "touch", "Touch", 10);
    dm_touch_report(&res, &us, &s);
    sec_finish(&s);
    CHECK_EQ(tt_find(&s, "Touch is a little off"), -1);
    CHECK_EQ(tt_find(&s, "Touch accuracy is good"), ST_PASS);
    CHECK_EQ(tt_find(&s, "never registered"), ST_WARN);
    CHECK_EQ(tt_find(&s, "px gap"), ST_WARN);
    CHECK(tt_find(&s, "5.3 px (target 5)") >= 0);
    sec_free(&s);

    // every touch exactly on its target: there is no worst one ("target 0")
    dm_touch_targets_init(&t);
    for (int i = 0; i < 9; i++)
    {
        for (int k = 0; k < 10; k++)
        {
            pts[k].x = (int16_t)t.tx[i];
            pts[k].y = (int16_t)t.ty[i];
            pts[k].rawx = (uint16_t)(0x2DF + (t.tx[i] - 32) * 2652 / 192);
            pts[k].rawy = (uint16_t)(0x32C + (t.ty[i] - 32) * 2491 / 128);
        }
        dm_touch_targets_set(&t, i, pts, 10);
    }
    dm_touch_results exact;
    memset(&exact, 0, sizeof(exact));
    exact.have_acc = true;
    dm_touch_accuracy(&t, &us, &exact.acc);
    CHECK_EQ(exact.acc.max_err10, 0);
    sec_init(&s, "touch", "Touch", 10);
    dm_touch_report(&exact, &us, &s);
    sec_finish(&s);
    CHECK_EQ(tt_find(&s, "Touch accuracy is excellent"), ST_PASS);
    CHECK(tt_find(&s, "0.0 px") >= 0);
    CHECK(tt_find(&s, "target 0") < 0);
    sec_free(&s);

    dm_touch_pressure p;
    for (int i = 0; i < 10; i++)
    {
        pts[i].z1 = (uint16_t)(100 + i * 20);
        pts[i].z2 = (uint16_t)(900 - i * 30);
    }
    dm_touch_pressure_eval(pts, 10, &p);
    CHECK(p.responsive);
    CHECK_EQ(p.z1_min, 100);
    CHECK_EQ(p.z2_min, 630);
}

const tt_case touch_tests[] = {
    TT_CASE(test_touch), { NULL, NULL },
};
