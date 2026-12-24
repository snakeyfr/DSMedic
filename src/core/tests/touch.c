// DS Medic - what the touch screen tests measured, and what it means.
// SPDX-License-Identifier: MIT
#include "touch.h"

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
    // 3 x 3 targets, 24 pixels from the edges: corners, middle of the sides, centre
    static const int16_t xs[3] = { 24, 128, 231 }, ys[3] = { 24, 96, 167 };
    memset(t, 0, sizeof(*t));
    t->n = DM_TOUCH_TARGETS;
    for (int i = 0; i < DM_TOUCH_TARGETS; i++)
    {
        t->tx[i] = xs[i % 3];
        t->ty[i] = ys[i / 3];
    }
}

void dm_touch_targets_set(dm_touch_targets *t, int i, const dm_tpoint *pts, int n)
{
    if (i < 0 || i >= t->n || n <= 0)
        return;
    int64_t sx = 0, sy = 0;
    for (int k = 0; k < n; k++)
    {
        sx += pts[k].x;
        sy += pts[k].y;
    }
    t->mx[i] = (int32_t)(sx * 16 / n);
    t->my[i] = (int32_t)(sy * 16 / n);
    t->done[i] = true;
}

void dm_touch_accuracy(const dm_touch_targets *t, dm_touch_acc *a)
{
    memset(a, 0, sizeof(*a));
    a->worst = -1;
    int64_t sum = 0;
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
        a->measured++;
    }
    if (a->measured)
        a->mean_err10 = (int)(sum / a->measured);
}

void dm_touch_jitter_eval(const dm_tpoint *pts, int n, int dropouts, dm_touch_jitter *j)
{
    memset(j, 0, sizeof(*j));
    j->n = n;
    j->dropouts = dropouts;
    if (n < 2)
        return;
    int64_t sx = 0, sy = 0;
    int minx = pts[0].x, maxx = pts[0].x, miny = pts[0].y, maxy = pts[0].y;
    for (int i = 0; i < n; i++)
    {
        sx += pts[i].x;
        sy += pts[i].y;
        minx = DM_MIN(minx, pts[i].x);
        maxx = DM_MAX(maxx, pts[i].x);
        miny = DM_MIN(miny, pts[i].y);
        maxy = DM_MAX(maxy, pts[i].y);
    }
    // with every distance taken times n, so that whole numbers do:
    // variance = v / n^3, and 100 * deviation = sqrt(10000 * v / n^3)
    int64_t vx = 0, vy = 0;
    for (int i = 0; i < n; i++)
    {
        int64_t dx = (int64_t)pts[i].x * n - sx, dy = (int64_t)pts[i].y * n - sy;
        vx += dx * dx;
        vy += dy * dy;
    }
    uint64_t n3 = (uint64_t)n * n * n;
    j->sd_x100 = (int)isqrt64((uint64_t)vx * 10000 / n3);
    j->sd_y100 = (int)isqrt64((uint64_t)vy * 10000 / n3);
    j->range_x = maxx - minx;
    j->range_y = maxy - miny;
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
    // Spreads from the empty squares at the edge over the empty ones beside them. What it does not reach has painted
    // squares all around.
    bool edge[DM_GRID_H][DM_GRID_W] = { { false } };
    bool more = true;
    while (more)
    {
        more = false;
        for (int y = 0; y < DM_GRID_H; y++)
            for (int x = 0; x < DM_GRID_W; x++)
            {
                if (g->hit[y][x] || edge[y][x])
                    continue;
                bool at_edge = x == 0 || y == 0 || x == DM_GRID_W - 1 || y == DM_GRID_H - 1;
                if (at_edge || edge[y - 1][x] || edge[y + 1][x] || edge[y][x - 1] || edge[y][x + 1])
                    edge[y][x] = more = true;
            }
    }
    int dead = 0;
    for (int y = 0; y < DM_GRID_H; y++)
        for (int x = 0; x < DM_GRID_W; x++)
            dead += !g->hit[y][x] && !edge[y][x];
    return dead;
}

static void accuracy_report(const dm_touch_acc *a, dm_section *s)
{
    sec_head(s, "Accuracy (%d targets)", a->measured);
    sec_kv(s, ST_NONE, "Average error", "%d.%d px", a->mean_err10 / 10, a->mean_err10 % 10);
    if (a->worst >= 0)
        sec_kv(s, ST_NONE, "Largest error", "%d.%d px (target %d)", a->max_err10 / 10, a->max_err10 % 10, a->worst + 1);
    if (a->max_err10 <= DM_TOUCH_OFF_PX * 10)
        sec_pass(s, "All touches landed within %d px", DM_TOUCH_OFF_PX);
    else
    {
        sec_warn(s, "A touch landed %d px away from its target", a->max_err10 / 10);
        sec_note(s, "Recalibrate in System Settings > Touch Screen, then run this test again.");
    }
}

static void jitter_report(const dm_touch_jitter *j, dm_section *s)
{
    sec_head(s, "Steady hold (%d readings)", j->n);
    sec_kv(s, ST_NONE, "Std deviation", "x %d.%02d px, y %d.%02d px", j->sd_x100 / 100, j->sd_x100 % 100,
           j->sd_y100 / 100, j->sd_y100 % 100);
    sec_kv(s, ST_NONE, "Spread", "%d x %d px", j->range_x, j->range_y);
    if (DM_MAX(j->sd_x100, j->sd_y100) <= DM_TOUCH_WANDER)
        sec_pass(s, "The position stays put while held");
    else
    {
        sec_warn(s, "The position wanders while held");
        sec_note(s, "An unsteady hand does this too: rest it on the console and try again.");
    }
    if (j->dropouts)
        sec_warn(s, "The touch was lost %d {1?time|times} while held", j->dropouts);
}

static void grid_report(const dm_touch_grid *g, dm_section *s)
{
    int c = dm_touch_grid_count(g), dead = dm_touch_grid_dead(g), total = DM_GRID_W * DM_GRID_H;
    sec_head(s, "Whole screen");
    sec_bar(s, ST_NONE, c * 100 / total, "%d of %d squares", c, total);
    if (dead)
    {
        sec_warn(s, "%d {1?square does|squares do} not answer, but those around do", dead);
        sec_note(s, "Paint there once more to be sure that none was left out.");
    }
    else if (c == total)
        sec_pass(s, "Every square answers");
    else
        sec_info(s, "%d {1?square was|squares were} not painted", total - c);
    if (!dead && c < total)
        sec_note(s, "Right at the edge that is normal: some screens cannot be pressed there. Anywhere else, paint there "
                    "once more: a square that stays empty does not answer.");
}

void dm_touch_report(const dm_touch_results *t, const dm_user_settings *us, dm_section *s)
{
    if (us)
    {
        char why[64];
        int q = dm_fw_calibration_quality(us, why, sizeof(why));
        if (q == 0)
            sec_pass(s, "The stored touch calibration can work");
        else
            sec_add(s, q == 1 ? ST_WARN : ST_FAIL, LN_TEXT, "Stored touch calibration: %s", why);
    }
    if (t->have_acc && t->acc.measured)
        accuracy_report(&t->acc, s);
    if (t->have_jitter && t->jit.n)
        jitter_report(&t->jit, s);
    if (t->have_grid)
        grid_report(&t->grid, s);
    if (!t->have_acc && !t->have_jitter && !t->have_grid)
    {
        sec_info(s, "The touch screen was not tested yet");
        sec_note(s, "All Tests > Touch measures how exact it is.");
    }
}
