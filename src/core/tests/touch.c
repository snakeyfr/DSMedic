// DS Medic - touch screen (digitizer) analysis.
// SPDX-License-Identifier: MIT
#include "touch.h"

#include <stdio.h>

static uint32_t isqrt64(uint64_t v)
{
    uint64_t r = 0, bit = 1ull << 62;
    while (bit > v)
        bit >>= 2;
    while (bit)
    {
        if (v >= r + bit)
        {
            v -= r + bit;
            r = (r >> 1) + bit;
        }
        else
            r >>= 1;
        bit >>= 2;
    }
    return (uint32_t)r;
}

void dm_touch_targets_init(dm_touch_targets *t)
{
    memset(t, 0, sizeof(*t));
    // 3x3 grid, 24 px from the edges: corners, edge midpoints, centre
    static const int16_t xs[3] = { 24, 128, 231 }, ys[3] = { 24, 96, 167 };
    t->n = DM_TOUCH_TARGETS;
    for (int i = 0; i < 9; i++)
    {
        t->tx[i] = xs[i % 3];
        t->ty[i] = ys[i / 3];
    }
}

void dm_touch_targets_set(dm_touch_targets *t, int i, const dm_tpoint *pts, int n)
{
    if (i < 0 || i >= t->n || n <= 0)
        return;
    int64_t sx = 0, sy = 0, rx = 0, ry = 0;
    for (int k = 0; k < n; k++)
    {
        sx += pts[k].x;
        sy += pts[k].y;
        rx += pts[k].rawx;
        ry += pts[k].rawy;
    }
    t->mx[i] = (int32_t)(sx * 16 / n);
    t->my[i] = (int32_t)(sy * 16 / n);
    t->rawx[i] = (uint32_t)(rx / n);
    t->rawy[i] = (uint32_t)(ry / n);
    t->done[i] = true;
}

static bool fit(const int64_t *px, const int64_t *raw, int n, int32_t *scale1000, int32_t *off)
{
    // least squares raw = a*px + b
    int64_t sx = 0, sy = 0, sxx = 0, sxy = 0;
    for (int i = 0; i < n; i++)
    {
        sx += px[i];
        sy += raw[i];
        sxx += px[i] * px[i];
        sxy += px[i] * raw[i];
    }
    int64_t den = (int64_t)n * sxx - sx * sx;
    if (n < 2 || den == 0)
        return false;
    int64_t a1000 = ((int64_t)n * sxy - sx * sy) * 1000 / den;
    *scale1000 = (int32_t)a1000;
    *off = (int32_t)((sy * 1000 - a1000 * sx) / ((int64_t)n * 1000));
    return true;
}

void dm_touch_accuracy(const dm_touch_targets *t, const dm_user_settings *us, dm_touch_acc *a)
{
    memset(a, 0, sizeof(*a));
    a->worst = -1;
    int64_t sum = 0;
    int64_t px[DM_TOUCH_TARGETS], py[DM_TOUCH_TARGETS], rx[DM_TOUCH_TARGETS], ry[DM_TOUCH_TARGETS];
    int m = 0;
    for (int i = 0; i < t->n; i++)
    {
        if (!t->done[i])
            continue;
        int64_t dx = t->mx[i] - t->tx[i] * 16, dy = t->my[i] - t->ty[i] * 16;
        int e10 = (int)(isqrt64((uint64_t)(dx * dx + dy * dy)) * 10 / 16);
        sum += e10;
        if (e10 > a->max_err10)
        {
            a->max_err10 = e10;
            a->worst = i;
        }
        px[m] = t->tx[i];
        py[m] = t->ty[i];
        rx[m] = t->rawx[i];
        ry[m] = t->rawy[i];
        m++;
    }
    a->measured = m;
    if (!m)
        return;
    a->mean_err10 = (int)(sum / m);
    a->fit_ok = fit(px, rx, m, &a->scale_x1000, &a->off_x) && fit(py, ry, m, &a->scale_y1000, &a->off_y);
    // Compare the firmware calibration with the fitted raw->pixel mapping:
    // how far (in pixels) does the stored calibration place the targets?
    if (a->fit_ok && us)
    {
        int dpx = (int)us->cal_px2 - us->cal_px1, dpy = (int)us->cal_py2 - us->cal_py1;
        int dax = (int)us->cal_adc_x2 - us->cal_adc_x1, day = (int)us->cal_adc_y2 - us->cal_adc_y1;
        if (dpx > 0 && dpy > 0 && dax > 0 && day > 0)
        {
            int64_t worst = 0;
            for (int i = 0; i < m; i++)
            {
                int64_t cx = us->cal_px1 + (int64_t)((int)rx[i] - us->cal_adc_x1) * dpx / dax;
                int64_t cy = us->cal_py1 + (int64_t)((int)ry[i] - us->cal_adc_y1) * dpy / day;
                int64_t ex = (cx - px[i]) * 10, ey = (cy - py[i]) * 10;
                int64_t e = isqrt64((uint64_t)(ex * ex + ey * ey));
                if (e > worst)
                    worst = e;
            }
            a->cal_err10 = (int)worst;
        }
    }
}

void dm_touch_jitter_eval(const dm_tpoint *pts, int n, int dropouts, dm_touch_jitter *j)
{
    memset(j, 0, sizeof(*j));
    j->n = n;
    j->dropouts = dropouts;
    if (n < 2)
        return;
    int64_t sx = 0, sy = 0;
    int minx = 9999, maxx = -9999, miny = 9999, maxy = -9999;
    for (int i = 0; i < n; i++)
    {
        sx += pts[i].x;
        sy += pts[i].y;
        minx = DM_MIN(minx, pts[i].x);
        maxx = DM_MAX(maxx, pts[i].x);
        miny = DM_MIN(miny, pts[i].y);
        maxy = DM_MAX(maxy, pts[i].y);
    }
    int64_t vx = 0, vy = 0;
    for (int i = 0; i < n; i++)
    {
        int64_t dx = (int64_t)pts[i].x * n - sx, dy = (int64_t)pts[i].y * n - sy;
        vx += dx * dx;
        vy += dy * dy;
    }
    // variance = vx / n^3 ; sd*100 = sqrt(vx*10000/n^3)
    uint64_t n3 = (uint64_t)n * n * n;
    j->sd_x100 = (int)isqrt64((uint64_t)vx * 10000 / n3);
    j->sd_y100 = (int)isqrt64((uint64_t)vy * 10000 / n3);
    j->range_x = maxx - minx;
    j->range_y = maxy - miny;
}

void dm_touch_line_eval(const dm_tpoint *pts, int n, bool horizontal, dm_touch_line *l)
{
    memset(l, 0, sizeof(*l));
    l->n = n;
    l->horizontal = horizontal;
    if (n < 3)
        return;
    // Fit the minor axis as a function of the major axis: v = a*u + b
    int64_t su = 0, sv = 0, suu = 0, suv = 0;
    int umin = 9999, umax = -9999;
    for (int i = 0; i < n; i++)
    {
        int64_t u = horizontal ? pts[i].x : pts[i].y, v = horizontal ? pts[i].y : pts[i].x;
        su += u;
        sv += v;
        suu += u * u;
        suv += u * v;
        umin = DM_MIN(umin, (int)u);
        umax = DM_MAX(umax, (int)u);
        if (i > 0)
        {
            int dx = pts[i].x - pts[i - 1].x, dy = pts[i].y - pts[i - 1].y;
            int gap = (int)isqrt64((uint64_t)(dx * dx + dy * dy));
            l->max_gap = DM_MAX(l->max_gap, gap);
        }
    }
    l->length = umax - umin;
    int64_t den = (int64_t)n * suu - su * su;
    int64_t a1000 = den ? ((int64_t)n * suv - su * sv) * 1000 / den : 0;
    int64_t b1000 = (sv * 1000 - a1000 * su) / n;
    // distance from line v = a u + b  ->  |v - a u - b| / sqrt(1 + a^2)
    uint64_t norm1000 = isqrt64((uint64_t)(1000000 + a1000 * a1000));
    uint64_t sq = 0;
    int maxd = 0;
    for (int i = 0; i < n; i++)
    {
        int64_t u = horizontal ? pts[i].x : pts[i].y, v = horizontal ? pts[i].y : pts[i].x;
        int64_t r1000 = v * 1000 - a1000 * u - b1000;
        int64_t d100 = (r1000 < 0 ? -r1000 : r1000) * 100 / (int64_t)norm1000;
        sq += (uint64_t)(d100 * d100);
        maxd = DM_MAX(maxd, (int)(d100 / 100));
    }
    l->rms_dev100 = (int)isqrt64(sq / (uint64_t)n);
    l->max_dev = maxd;
}

void dm_touch_grid_add(dm_touch_grid *g, int x, int y)
{
    if (x < 0 || y < 0 || x > 255 || y > 191)
        return;
    g->hit[y * DM_GRID_H / 192][x * DM_GRID_W / 256] = 1;
}

int dm_touch_grid_count(const dm_touch_grid *g)
{
    int c = 0;
    for (int y = 0; y < DM_GRID_H; y++)
        for (int x = 0; x < DM_GRID_W; x++)
            c += g->hit[y][x] ? 1 : 0;
    return c;
}

int dm_touch_grid_dead(const dm_touch_grid *g)
{
    int dead = 0;
    for (int y = 0; y < DM_GRID_H; y++)
        for (int x = 0; x < DM_GRID_W; x++)
        {
            if (g->hit[y][x])
                continue;
            int around = 0, n = 0;
            for (int dy = -1; dy <= 1; dy++)
                for (int dx = -1; dx <= 1; dx++)
                {
                    int yy = y + dy, xx = x + dx;
                    if ((dx || dy) && yy >= 0 && yy < DM_GRID_H && xx >= 0 && xx < DM_GRID_W)
                    {
                        n++;
                        around += g->hit[yy][xx] ? 1 : 0;
                    }
                }
            if (n && around * 4 >= n * 3)
                dead++;
        }
    return dead;
}

void dm_touch_pressure_eval(const dm_tpoint *pts, int n, dm_touch_pressure *p)
{
    memset(p, 0, sizeof(*p));
    p->n = n;
    p->z1_min = p->z2_min = 0xFFFF;
    for (int i = 0; i < n; i++)
    {
        p->z1_min = DM_MIN(p->z1_min, pts[i].z1);
        p->z1_max = DM_MAX(p->z1_max, pts[i].z1);
        p->z2_min = DM_MIN(p->z2_min, pts[i].z2);
        p->z2_max = DM_MAX(p->z2_max, pts[i].z2);
    }
    p->responsive = n > 0 && (p->z1_max - p->z1_min > 40 || p->z2_max - p->z2_min > 40);
}

void dm_touch_report(const dm_touch_results *t, const dm_user_settings *us, dm_section *s)
{
    bool any = false;
    if (us)
    {
        char why[64];
        int q = dm_fw_calibration_quality(us, why, sizeof(why));
        if (q == 0)
            sec_pass(s, "Stored calibration data is sane");
        else if (q == 1)
            sec_warn(s, 5, "Stored calibration unusual: %s", why);
        else
            sec_fail(s, 15, "Stored calibration broken: %s", why);
    }
    if (t->have_acc && t->acc.measured)
    {
        any = true;
        const dm_touch_acc *a = &t->acc;
        sec_head(s, "Accuracy (%d targets)", a->measured);
        sec_kv(s, ST_NONE, "Average error", "%d.%d px", a->mean_err10 / 10, a->mean_err10 % 10);
        if (a->worst >= 0)
            sec_kv(s, ST_NONE, "Worst error", "%d.%d px (target %d)", a->max_err10 / 10, a->max_err10 % 10,
                   a->worst + 1);
        else // every touch was exact: there is no worst target
            sec_kv(s, ST_NONE, "Worst error", "%d.%d px", a->max_err10 / 10, a->max_err10 % 10);
        if (a->max_err10 <= 50)
            sec_pass(s, "Touch accuracy is excellent");
        else if (a->max_err10 <= 100)
            sec_pass(s, "Touch accuracy is good");
        else if (a->max_err10 <= 180)
        {
            sec_warn(s, 10, "Touch is a little off (up to %d px)", a->max_err10 / 10);
            sec_note(s, "Recalibrate in System Settings > Touch Screen.");
        }
        else
        {
            sec_fail(s, 25, "Touch is inaccurate (up to %d px)", a->max_err10 / 10);
            sec_note(s, "Recalibrate; if it stays off, the digitizer or its ribbon cable may be damaged.");
        }
        if (a->fit_ok)
        {
            sec_kv(s, ST_NONE, "Raw mapping", "x %ld.%03ld ADC/px, y %ld.%03ld ADC/px", (long)(a->scale_x1000 / 1000),
                   (long)(a->scale_x1000 % 1000 < 0 ? -(a->scale_x1000 % 1000) : a->scale_x1000 % 1000),
                   (long)(a->scale_y1000 / 1000),
                   (long)(a->scale_y1000 % 1000 < 0 ? -(a->scale_y1000 % 1000) : a->scale_y1000 % 1000));
            if (a->scale_x1000 <= 0 || a->scale_y1000 <= 0)
                sec_fail(s, 20, "Raw readings run backwards (wiring fault?)");
        }
        if (a->cal_err10)
            sec_kv(s, ST_NONE, "Cal. drift", "%d.%d px vs stored calibration", a->cal_err10 / 10, a->cal_err10 % 10);
    }
    if (t->have_jitter && t->jit.n)
    {
        any = true;
        const dm_touch_jitter *j = &t->jit;
        sec_head(s, "Stability (%d samples)", j->n);
        sec_kv(s, ST_NONE, "Std deviation", "x %d.%02d px, y %d.%02d px", j->sd_x100 / 100, j->sd_x100 % 100,
               j->sd_y100 / 100, j->sd_y100 % 100);
        sec_kv(s, ST_NONE, "Spread", "%d x %d px", j->range_x, j->range_y);
        int sd = DM_MAX(j->sd_x100, j->sd_y100);
        if (sd <= 100)
            sec_pass(s, "Readings are steady");
        else if (sd <= 250)
            sec_warn(s, 8, "Readings jitter (%d.%02d px)", sd / 100, sd % 100);
        else
            sec_fail(s, 20, "Readings jump around (%d.%02d px)", sd / 100, sd % 100);
        if (j->dropouts > j->n / 10)
            sec_warn(s, 10, "Touch dropped out %d times while held", j->dropouts);
        else if (j->dropouts)
            sec_info(s, "%d brief {1?dropout|dropouts} while held", j->dropouts);
    }
    const dm_touch_line *lines[2] = { t->have_hline ? &t->hline : NULL, t->have_vline ? &t->vline : NULL };
    for (int k = 0; k < 2; k++)
    {
        const dm_touch_line *l = lines[k];
        if (!l || l->n < 3)
            continue;
        any = true;
        sec_head(s, "%s line (%d samples)", l->horizontal ? "Horizontal" : "Vertical", l->n);
        sec_kv(s, ST_NONE, "Straightness", "RMS %d.%02d px, max %d px", l->rms_dev100 / 100, l->rms_dev100 % 100,
               l->max_dev);
        sec_kv(s, ST_NONE, "Length", "%d px, biggest jump %d px", l->length, l->max_gap);
        if (l->rms_dev100 > 400 || l->max_dev > 14)
            sec_warn(s, 10, "Line is wavy - uneven digitizer");
        else
            sec_pass(s, "Line is straight");
        if (l->max_gap > 40)
            sec_warn(s, 10, "Line has a %d px gap (dead strip?)", l->max_gap);
    }
    if (t->have_grid)
    {
        any = true;
        int c = dm_touch_grid_count(&t->grid), dead = dm_touch_grid_dead(&t->grid);
        int total = DM_GRID_W * DM_GRID_H;
        sec_head(s, "Coverage (paint test)");
        sec_bar(s, ST_NONE, c * 100 / total, "%d of %d cells", c, total);
        if (dead)
            sec_warn(s, 12, "%d {1?cell|cells} never registered (dead zone?)", dead);
        else if (c == total)
            sec_pass(s, "Every area of the screen responds");
        else
            sec_info(s, "%d {1?cell|cells} not painted", total - c);
    }
    if (t->have_pressure && t->pres.n)
    {
        any = true;
        sec_kv(s, ST_NONE, "Pressure Z1", "%d..%d", t->pres.z1_min, t->pres.z1_max);
        sec_kv(s, ST_NONE, "Pressure Z2", "%d..%d", t->pres.z2_min, t->pres.z2_max);
        if (t->pres.responsive)
            sec_pass(s, "Pressure readings respond");
        else
            sec_info(s, "Pressure readings barely change");
    }
    if (t->edge_hits)
        sec_kv(s, ST_NONE, "Edges reached", "%d of 4", t->edge_hits);
    if (!any)
    {
        sec_info(s, "Interactive touch tests not run yet");
        sec_note(s, "Open Touch Screen Tests to measure accuracy.");
    }
}
